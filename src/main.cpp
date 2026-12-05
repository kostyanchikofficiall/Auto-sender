#include "Config.hpp"
#include "History.hpp"
#include "NotifierPopup.hpp"
#include "Notify.hpp"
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
#include <thread>

using namespace geode::prelude;

namespace {
    // Caption for a completed level; the screenshot is taken once the end screen is shown.
    std::optional<std::string> s_pendingComplete;
    int s_completeToken = 0; // identifies the latest completion (for the fallback timer)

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

        if (config.runMode) {
            if (shownEnd - shownStart < config.minRun) return skip("shorter than the minimum run length");
        }
        else {
            size_t row = std::min(startPos.activeRow, config.rowOn.size() - 1);
            if (!config.rowOn[row]) return skip("this start position is switched off");
            if (shownEnd < config.rowMin[row]) return skip("below the minimum end % of this start position");
            if (fromZero && !completed && cfg::setting<bool>("only-best")
                && std::floor(rawEnd) <= previousBest) {
                return skip("not better than your best run");
            }
        }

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

        std::string templ;
        if (completed && isProg) templ = cfg::setting<std::string>("text-prog");
        else if (completed && fromZero) templ = cfg::setting<std::string>("text-beat");
        else if (fromZero) templ = cfg::setting<std::string>("text-death");
        else templ = cfg::setting<std::string>("text-run");

        bool showSession = cfg::setting<bool>("show-count-session");
        bool showTotal = cfg::setting<bool>("show-count-total");
        std::string countsText;
        if (showSession && showTotal) countsText = fmt::format(" x{} (total x{})", counts.session, counts.total);
        else if (showSession) countsText = fmt::format(" x{}", counts.session);
        else if (showTotal) countsText = fmt::format(" (total x{})", counts.total);

        int attempts = m_level->m_attempts.value();
        auto snap = stats::snapshot(key, attempts);

        // old-style placeholder, now includes the manual bonus
        std::string attemptsText = cfg::setting<bool>("show-attempts")
            ? fmt::format(" Attempts: {}", snap.attemptsTotal) : std::string();
        // "Attempts: 9182 (+391 today), playtime: 29h 05m (+3h 39m today)"
        std::string statsLine = stats::line(snap);
        std::string statsText = statsLine.empty() ? std::string() : "\n" + statsLine;

        // one hashtag, exactly as typed by the user; goes last on its own line
        auto tags = cfg::setting<std::string>("hashtag");
        while (!tags.empty() && std::isspace(static_cast<unsigned char>(tags.back()))) tags.pop_back();
        size_t tagStart = 0;
        while (tagStart < tags.size() && std::isspace(static_cast<unsigned char>(tags[tagStart]))) tagStart++;
        tags.erase(0, tagStart);

        // "25%+ x3": runs from 0% of this session that reached the configured percents
        std::string thresholdsText;
        if (startInt == 0) {
            auto thresholds = today::parseThresholds(cfg::setting<std::string>("thresholds"));
            thresholdsText = today::thresholdLine(history::sessionRuns(key), thresholds, endInt);
        }
        bool thresholdsInTemplate = templ.find("{thresholds}") != std::string::npos;

        auto caption = cfg::fillTemplate(templ, {
            { "thresholds", thresholdsText },
            { "player", cfg::playerName() },
            { "level", std::string(m_level->m_levelName) },
            { "percent", endText },
            { "start", startText },
            { "end", endText },
            { "count", std::to_string(counts.session) },
            { "total", std::to_string(counts.total) },
            { "attempts", std::to_string(snap.attemptsTotal) },
            { "attemptsReal", std::to_string(snap.attemptsReal) },
            { "attemptsToday", std::to_string(snap.attemptsToday) },
            { "attemptsText", attemptsText },
            { "playtime", stats::duration(snap.playtime) },
            { "playtimeToday", stats::duration(snap.playtimeToday) },
            { "sessionTime", stats::duration(snap.session) },
            { "stats", statsLine },
            { "statsText", statsText },
            { "counts", countsText },
            { "runs", runsText },
            { "progcount", std::to_string(progCount) },
        });

        if (!thresholdsText.empty() && !thresholdsInTemplate) caption += "\n" + thresholdsText;

        // hashtags go last; the text is shortened first so they are never cut off
        if (!tags.empty()) {
            constexpr size_t LIMIT = 1000; // Telegram caption limit is 1024
            if (caption.size() + tags.size() + 1 > LIMIT && tags.size() + 1 < LIMIT) {
                size_t cut = LIMIT - tags.size() - 1;
                while (cut > 0 && (static_cast<unsigned char>(caption[cut]) & 0xC0) == 0x80) cut--;
                caption.resize(cut);
            }
            caption += "\n" + tags;
        }

        if (completed) {
            log::info("Notifier: completion message ready ({}), waiting for the end screen", isProg ? "prog" : "normal");
            s_pendingComplete = std::move(caption);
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
                    notify::sendScreenshot(std::move(text));
                });
            }).detach();
        }
        else {
            notify::sendScreenshot(std::move(caption));
        }
    }
};

class $modify(NotifierEndLevelLayer, EndLevelLayer) {
    void customSetup() {
        EndLevelLayer::customSetup();
        if (!s_pendingComplete) return;

        auto caption = std::move(*s_pendingComplete);
        s_pendingComplete.reset();

        // wait for the drop-down animation to finish
        this->runAction(CCSequence::create(
            CCDelayTime::create(1.f),
            CallFuncExt::create([caption = std::move(caption)]() mutable {
                notify::sendScreenshot(caption);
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
            sprite->setScale(.85f);
        }

        auto button = CCMenuItemExt::createSpriteExtra(sprite, [](auto) {
            if (auto layer = PlayLayer::get()) {
                if (auto popup = NotifierPopup::create(layer)) popup->show();
            }
        });
        button->setID("telegram-button"_spr);

        // "right-button-menu" exists when the Node IDs mod is installed
        if (auto menu = this->getChildByID("right-button-menu")) {
            menu->addChild(button);
            menu->updateLayout();
            return;
        }

        auto winSize = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("telegram-menu"_spr);
        menu->setPosition({ winSize.width - 30.f, winSize.height / 2.f });
        menu->addChild(button);
        this->addChild(menu);
    }
};
