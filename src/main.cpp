#include "Config.hpp"
#include "History.hpp"
#include "NotifierPopup.hpp"
#include "Notify.hpp"
#include "Message.hpp"
#include "Report.hpp"
#include "Quiet.hpp"
#include "Routes.hpp"
#include "Stats.hpp"
#include "Today.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <map>
#include <thread>

using namespace geode::prelude;

namespace {
    // Caption for a completed level; the screenshot is taken once the end screen is shown.
    std::optional<std::string> s_pendingComplete;
    std::optional<notify::Followup> s_pendingFollowup; // summary text sent after the completion photo
    std::optional<std::vector<notify::Target>> s_pendingTargets; // routed destinations of that message
    int s_completeToken = 0; // identifies the latest completion (for the fallback timer)

    // Auto-send of this session's runs every N minutes (only when something new happened).
    void autoSend(std::string const& key, std::string const& levelName) {
        quiet::tick();
        using Clock = std::chrono::steady_clock;
        static Clock::time_point lastCheck = Clock::now();
        static Clock::time_point lastSend = Clock::now();
        static bool armed = false;
        static std::map<std::string, int> sentCount; // runs of each level at the last auto-send

        auto now = Clock::now();
        if (now - lastCheck < std::chrono::seconds(1)) return;
        lastCheck = now;

        auto minutes = cfg::setting<int64_t>("auto-send-minutes");
        if (minutes <= 0) {
            armed = false;
            return;
        }
        if (!armed) {
            armed = true;
            lastSend = now;
            return;
        }
        if (now - lastSend < std::chrono::minutes(minutes)) return;
        lastSend = now;

        int total = 0;
        for (auto const& run : history::sessionRuns(key)) total += run.count;
        if (total <= sentCount[key]) return;

        auto minLength = static_cast<int>(cfg::setting<int64_t>("today-min-length"));
        bool sent = report::sendToday(key, levelName, minLength, [](bool ok, std::string error) {
            if (!ok) log::warn("Notifier: auto-send failed: {}", error);
        });
        if (sent) sentCount[key] = total;
    }

    // The pause menu is a child of the scene (or of the PlayLayer itself).
    bool pauseVisible(PlayLayer* layer) {
        if (layer->getChildByType<PauseLayer>(0)) return true;
        auto scene = CCDirector::get()->getRunningScene();
        return scene && scene->getChildByType<PauseLayer>(0);
    }
}

class $modify(NotifierPlayLayer, PlayLayer) {
    struct Fields {
        float runStart = 0.f;          // percent where the current run started
        bool deathHandled = false;     // one report per attempt (dual mode calls destroyPlayer twice)
        bool inCollision = false;      // noclip: currently inside a hazard
        unsigned int lastHitFrame = 0;
        bool statsEntered = false;     // playtime / attempts tracking started for this level
        std::string statsKey;
    };

    static void onModify(auto& self) {
        // Run before noclip mods: they skip the original destroyPlayer,
        // so hooks with a later priority would never see the collision.
        if (self.setHookPriority("PlayLayer::destroyPlayer", Priority::First).isErr()) {
            log::warn("Failed to set destroyPlayer hook priority");
        }
    }

    void resetLevel() {
        auto fields = m_fields.self();
        // first attempt in this level: start tracking before the attempt counter changes
        if (!fields->statsEntered && m_level) {
            fields->statsEntered = true;
            fields->statsKey = cfg::levelKey(m_level);
            stats::enter(fields->statsKey, m_level->m_attempts.value());
        }

        PlayLayer::resetLevel();
        // In practice mode this is the checkpoint position after a respawn.
        fields->runStart = this->getCurrentPercent();
        fields->deathHandled = false;
        fields->inCollision = false;
        s_pendingComplete.reset();
        s_pendingFollowup.reset();
        s_pendingTargets.reset();
        s_pendingTargets.reset();
    }

    // NOTE: PlayLayer has no update() of its own in the bindings, an override of it would never be
    // called. postUpdate() runs every frame.
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto fields = m_fields.self();
        if (!fields->statsEntered) return;
        // playtime counts only while you are actually playing: not in the pause menu,
        // not on the end screen
        bool counting = !m_hasCompletedLevel && !pauseVisible(this);
        stats::tick(fields->statsKey, counting);
        autoSend(fields->statsKey, m_level ? std::string(m_level->m_levelName) : std::string());
    }

    void onQuit() {
        stats::flush();
        PlayLayer::onQuit();
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        auto fields = m_fields.self();
        bool track = player && object != m_anticheatSpike && m_level && !m_isPlatformer
            && !m_hasCompletedLevel && !fields->deathHandled && !player->m_isDead;

        float percent = track ? this->getCurrentPercent() : 0.f;
        int best = track ? m_level->m_normalPercent.value() : 0;

        PlayLayer::destroyPlayer(player, object);

        if (!track) return;

        if (player->m_isDead) {
            fields->deathHandled = true;
            this->reportRun(fields->runStart, percent, best, false);
            return;
        }

        // The player survived: a noclip mod is active. Each new collision ends a run.
        // Consecutive frames inside the same hazard count as one collision.
        auto frame = CCDirector::get()->getTotalFrames();
        bool newCollision = !fields->inCollision || frame - fields->lastHitFrame > 2;
        fields->inCollision = true;
        fields->lastHitFrame = frame;

        if (newCollision && cfg::setting<bool>("send-noclip")) {
            this->reportRun(fields->runStart, percent, best, false);
        }
        fields->runStart = percent;
    }

    void levelComplete() {
        auto fields = m_fields.self();
        bool track = m_level && !m_hasCompletedLevel;
        float start = fields->runStart;
        int best = track ? m_level->m_normalPercent.value() : 0;

        PlayLayer::levelComplete();

        if (track) this->reportRun(start, 100.f, best, true);
    }

    void reportRun(float rawStart, float rawEnd, int previousBest, bool completed) {
        auto key = cfg::levelKey(m_level);
        auto startPos = collectStartPositions(this);

        bool practice = m_isPracticeMode;
        // Reaching 100% in practice mode or from a start position is not a win: it is reported
        // like any other run (it is still saved in the history, so it can be used in progs).
        bool realWin = completed && !practice && startPos.activeRow == 0;
        bool fakeWin = completed && !realWin;
        if (fakeWin) completed = false;
        double start = rawStart;
        // playing from a start position: the run starts there even if the
        // position wasn't known yet when the attempt began
        if (!practice && startPos.activeRow > 0) {
            start = std::max(start, startPos.percents[startPos.activeRow - 1]);
        }

        // Every run is remembered (even for disabled levels), so counters and progs are complete.
        int startInt = static_cast<int>(std::floor(std::clamp<double>(start, 0.0, 100.0)));
        int endInt = completed ? 100 : static_cast<int>(std::floor(std::clamp<double>(rawEnd, 0.0, 100.0)));
        auto counts = history::record(key, startInt, endInt);

        auto config = cfg::load(key, startPos.percents.size() + 1);
        auto skip = [&](char const* reason) {
            log::info("Notifier: run {}-{}{} not sent: {}", startInt, endInt, completed ? " (completed)" : "", reason);
        };
        if (!config.enabled) return skip("notifications are off for this level");

        double shownStart = cfg::displayedPercent(start);
        double shownEnd = completed ? 100.0 : cfg::displayedPercent(rawEnd);
        bool fromZero = !practice && shownStart <= 0.0;

        // The base filters (Settings tab) decide what goes to the main chats. With routing on they
        // only matter when "also send by the Settings rules" is switched on.
        bool routing = routes::enabled(key);
        bool baseOn = !routing || cfg::setting<bool>("routing-base");
        char const* baseReason = nullptr;
        if (config.runMode) {
            if (shownEnd - shownStart < config.minRun) baseReason = "shorter than the minimum run length";
        }
        else {
            size_t row = std::min(startPos.activeRow, config.rowOn.size() - 1);
            if (!config.rowOn[row]) baseReason = "this start position is switched off";
            else if (shownEnd < config.rowMin[row]) baseReason = "below the minimum end % of this start position";
            else if (fromZero && !completed && cfg::setting<bool>("only-best") && std::floor(rawEnd) <= previousBest) {
                baseReason = "not better than your best run";
            }
        }
        if (!routing && baseReason) return skip(baseReason);

        auto startText = cfg::formatPercent(shownStart);
        auto endText = completed ? std::string("100") : cfg::formatPercent(shownEnd);

        // A prog: the level was beaten by combining several runs, e.g. 0-34, 25-76, 50-100.
        // The completing run is the last one; the earlier ones come from the run history.
        std::string runsText = fmt::format("{}-{}", startInt, endInt);
        int progCount = 1;
        bool isProg = false;
        if (completed && startInt > 0 && cfg::setting<bool>("show-progs")) {
            auto minLength = static_cast<int>(cfg::setting<int64_t>("history-min-length"));
            if (auto cover = history::cover(key, minLength, startInt)) {
                progCount = static_cast<int>(cover->size()) + 1;
                auto minRuns = static_cast<int>(cfg::setting<int64_t>("prog-min-runs"));
                auto maxRuns = static_cast<int>(cfg::setting<int64_t>("prog-max-runs"));
                if (progCount >= minRuns && progCount <= maxRuns) {
                    cover->push_back({ startInt, endInt });
                    runsText = chain::describe(*cover);
                    isProg = true;
                }
            }
        }

        std::vector<notify::Target> targetList;
        bool newBest = cfg::setting<bool>("show-record") && fromZero && !completed
            && previousBest >= 0 && endInt > previousBest;
        bool plainRun = !completed && !newBest;
        if (routing) {
            routes::Run run;
            run.kind = completed ? (isProg ? routes::Prog : routes::Beat)
                : (newBest ? routes::Record : routes::Death);
            run.fromZero = fromZero;
            run.end = endInt;
            run.length = endInt - startInt;
            targetList = routes::resolve(key, run, !baseOn);
        }
        if (!routing || (baseOn && !baseReason)) {
            // the main chats / channels of the Services tab (once)
            for (auto service : { cfg::Service::Telegram, cfg::Service::Discord }) {
                if (!cfg::serviceReady(service)) continue;
                for (auto const& chat : cfg::chatIDs(service)) {
                    bool have = std::any_of(targetList.begin(), targetList.end(), [&](notify::Target const& t) {
                        return t.service == service && t.chat == chat;
                    });
                    if (!have) targetList.push_back({ service, chat });
                }
            }
        }
        if (targetList.empty()) return skip(routing ? "no routing rule matches this run" : "no service is set up");

        // quiet hours: skip, save for later or send without a sound
        {
            std::vector<notify::Target> kept;
            for (auto target : targetList) {
                switch (quiet::decide(target.quiet, plainRun)) {
                    case quiet::Action::Skip: break;
                    case quiet::Action::Save: quiet::save(target, startInt, endInt); break;
                    case quiet::Action::Silent: target.silent = true; kept.push_back(std::move(target)); break;
                    case quiet::Action::Send: kept.push_back(std::move(target)); break;
                }
            }
            targetList = std::move(kept);
        }
        if (targetList.empty()) return skip("quiet hours");
        std::optional<std::vector<notify::Target>> targets = std::move(targetList);

        message::Info info;
        info.key = key;
        info.level = std::string(m_level->m_levelName);
        info.startInt = startInt;
        info.endInt = endInt;
        info.startText = startText;
        info.endText = endText;
        info.completed = completed;
        info.fromZero = fromZero;
        info.isProg = isProg;
        info.runsText = runsText;
        info.progCount = progCount;
        info.countSession = counts.session;
        info.countTotal = counts.total;
        info.attemptsReal = m_level->m_attempts.value();
        info.previousBest = previousBest;
        auto caption = message::build(info);

        if (completed) {
            log::info("Notifier: completion message ready ({}), waiting for the end screen", isProg ? "prog" : "normal");
            s_pendingComplete = std::move(caption);
            s_pendingFollowup.reset();
            s_pendingTargets = std::move(targets);
            if (cfg::setting<bool>("summary-enabled")) {
                auto levelName = std::string(m_level->m_levelName);
                int attempts = m_level->m_attempts.value();
                s_pendingFollowup = notify::Followup{
                    report::summary(key, levelName, attempts, previousBest, true),
                    report::summary(key, levelName, attempts, previousBest, false),
                };
            }
            // The end screen sends it. If that screen never appears (practice / test modes of some
            // levels), send it anyway a few seconds later.
            int token = ++s_completeToken;
            std::thread([token]() {
                std::this_thread::sleep_for(std::chrono::seconds(4));
                geode::queueInMainThread([token]() {
                    if (token != s_completeToken || !s_pendingComplete) return;
                    log::info("Notifier: no end screen appeared, sending the completion message now");
                    auto text = std::move(*s_pendingComplete);
                    s_pendingComplete.reset();
                    auto followup = std::move(s_pendingFollowup);
                    s_pendingFollowup.reset();
                    auto routed = std::move(s_pendingTargets);
                    s_pendingTargets.reset();
                    notify::sendScreenshot(std::move(text), std::move(followup), std::move(routed));
                });
            }).detach();
        }
        else {
            notify::sendScreenshot(std::move(caption), std::nullopt, std::move(targets));
        }
    }
};

class $modify(NotifierEndLevelLayer, EndLevelLayer) {
    void customSetup() {
        EndLevelLayer::customSetup();
        if (!s_pendingComplete) return;

        auto caption = std::move(*s_pendingComplete);
        s_pendingComplete.reset();
        auto followup = std::move(s_pendingFollowup);
        s_pendingFollowup.reset();
        auto routed = std::move(s_pendingTargets);
        s_pendingTargets.reset();

        // wait for the drop-down animation to finish
        this->runAction(CCSequence::create(
            CCDelayTime::create(1.f),
            CallFuncExt::create([caption = std::move(caption), followup = std::move(followup), routed = std::move(routed)]() mutable {
                notify::sendScreenshot(caption, followup, routed);
            }),
            nullptr
        ));
    }
};

class $modify(NotifierPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        CCNode* sprite = CCSprite::create("tg-button.png"_spr);
        if (!sprite || sprite->getContentSize().width <= 0.f) {
            sprite = ButtonSprite::create("TG", "bigFont.fnt", "GJ_button_01.png", .6f);
        }
        else {
            sprite->setScale(.7f);
        }

        auto button = CCMenuItemExt::createSpriteExtra(sprite, [](auto) {
            if (auto layer = PlayLayer::get()) {
                if (auto popup = NotifierPopup::create(layer)) popup->show();
            }
        });
        button->setID("telegram-button"_spr);

        // "left-button-menu" (the column of buttons on the left) exists when the Node IDs mod is installed
        if (auto menu = this->getChildByID("left-button-menu")) {
            menu->addChild(button);
            menu->updateLayout();
            return;
        }

        auto winSize = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("telegram-menu"_spr);
        menu->setPosition({ 30.f, winSize.height / 2.f });
        menu->addChild(button);
        this->addChild(menu);
    }
};
