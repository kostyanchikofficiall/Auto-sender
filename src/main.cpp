#include "Config.hpp"
#include "History.hpp"
#include "NotifierPopup.hpp"
#include "Notify.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>

using namespace geode::prelude;

namespace {
    std::optional<std::string> s_pendingComplete;

    double steadyNow() {
        return std::chrono::duration<double>(
            std::chrono::steady_clock::now().time_since_epoch()
        ).count();
    }
}

class $modify(NotifierPlayLayer, PlayLayer) {
    struct Fields {
        float runStart = 0.f;
        bool deathHandled = false;
        bool inCollision = false;
        unsigned int lastHitFrame = 0;
        std::string levelKey;   // cached, avoids fmt::format every frame
        double lastTick = 0.0;  // for playtime accumulation
    };

    static void onModify(auto& self) {
        if (self.setHookPriority("PlayLayer::destroyPlayer", Priority::First).isErr()) {
            log::warn("Failed to set destroyPlayer hook priority");
        }
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        auto fields = m_fields.self();
        fields->runStart = this->getCurrentPercent();
        fields->deathHandled = false;
        fields->inCollision = false;
        s_pendingComplete.reset();

        if (m_level) {
            fields->levelKey = cfg::levelKey(m_level);
            cfg::resetTodayIfNewDay();
        }
        fields->lastTick = steadyNow();
    }

    void update(float dt) {
        PlayLayer::update(dt);
        auto fields = m_fields.self();

        // ---- Playtime ----
        double now = steadyNow();
        if (fields->lastTick > 0.0) {
            double delta = now - fields->lastTick;
            // Ignore huge spikes (alt-tab, hang) - cap per frame at 0.5s
            if (delta > 0.0 && delta < 0.5) {
                cfg::addPlaytime(delta);
            }
        }
        fields->lastTick = now;

        // ---- Attempts: keep in sync with the saved max for this level key ----
        if (m_level) {
            if (fields->levelKey.empty()) {
                fields->levelKey = cfg::levelKey(m_level);
            }
            int cur = m_level->m_attempts.value();
            int saved = cfg::savedAttempts(fields->levelKey);
            if (cur > saved) {
                cfg::setSavedAttempts(fields->levelKey, cur);
            }
            else if (saved > cur) {
                m_level->m_attempts = saved;
            }
        }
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
            // Persist attempts right away so a crash on the next frame can't lose them.
            if (!fields->levelKey.empty() && m_level) {
                cfg::setSavedAttempts(fields->levelKey, m_level->m_attempts.value());
            }
            this->reportRun(fields->runStart, percent, best, false);
            return;
        }

        // Player survived: a noclip mod is active. Each new collision ends a run.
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

        if (m_level && !fields->levelKey.empty()) {
            cfg::setSavedAttempts(fields->levelKey, m_level->m_attempts.value());
        }

        if (track) this->reportRun(start, 100.f, best, true);
    }

    void reportRun(float rawStart, float rawEnd, int previousBest, bool completed) {
        auto key = cfg::levelKey(m_level);
        auto startPos = collectStartPositions(this);

        bool practice = m_isPracticeMode;
        double start = rawStart;
        if (!practice && startPos.activeRow > 0) {
            start = std::max(start, startPos.percents[startPos.activeRow - 1]);
        }

        int startInt = static_cast<int>(std::floor(std::clamp<double>(start, 0.0, 100.0)));
        int endInt = completed ? 100 : static_cast<int>(std::floor(std::clamp<double>(rawEnd, 0.0, 100.0)));
        auto counts = history::record(key, startInt, endInt);

        auto config = cfg::load(key, startPos.percents.size() + 1);
        if (!config.enabled) return;

        double shownStart = cfg::displayedPercent(start);
        double shownEnd = completed ? 100.0 : cfg::displayedPercent(rawEnd);
        bool fromZero = !practice && shownStart <= 0.0;

        if (config.runMode) {
            if (shownEnd - shownStart < config.minRun) return;
        }
        else {
            size_t row = std::min(startPos.activeRow, config.rowOn.size() - 1);
            if (!config.rowOn[row]) return;
            if (shownEnd < config.rowMin[row]) return;
            if (fromZero && !completed && cfg::setting<bool>("only-best")
                && std::floor(rawEnd) <= previousBest) {
                return;
            }
        }

        auto startText = cfg::formatPercent(shownStart);
        auto endText = completed ? std::string("100") : cfg::formatPercent(shownEnd);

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
        if (completed && isProg) templ = cfg::setting<std::string>("message-prog");
        else if (completed && fromZero) templ = cfg::setting<std::string>("message-beat");
        else if (fromZero) templ = cfg::setting<std::string>("message-death");
        else templ = cfg::setting<std::string>("message-run");

        bool showSession = cfg::setting<bool>("show-count-session");
        bool showTotal = cfg::setting<bool>("show-count-total");
        std::string countsText;
        if (showSession && showTotal) countsText = fmt::format(" x{} (total x{})", counts.session, counts.total);
        else if (showSession) countsText = fmt::format(" x{}", counts.session);
        else if (showTotal) countsText = fmt::format(" (total x{})", counts.total);

        int attempts = m_level->m_attempts.value();
        std::string attemptsText = cfg::setting<bool>("show-attempts")
            ? fmt::format(" Attempts: {}", attempts) : std::string();

        // Playtime vars (opt-in via message templates, e.g. "{playtime} {todayPlaytime}")
        double session = cfg::sessionPlaytime();
        double today   = cfg::todayPlaytime();
        double total   = cfg::totalPlaytime();
        std::string playtimeText       = fmt::format("{:.1f}h", total / 3600.0);
        std::string todayPlaytimeText  = fmt::format("+{:.1f}h today", today / 3600.0);
        std::string sessionPlaytimeText = fmt::format("{:.1f}h", session / 3600.0);

        auto caption = cfg::fillTemplate(templ, {
            { "player", cfg::playerName() },
            { "level", std::string(m_level->m_levelName) },
            { "percent", endText },
            { "start", startText },
            { "end", endText },
            { "count", std::to_string(counts.session) },
            { "total", std::to_string(counts.total) },
            { "attempts", std::to_string(attempts) },
            { "attemptsText", attemptsText },
            { "counts", countsText },
            { "runs", runsText },
            { "progcount", std::to_string(progCount) },
            { "playtime", playtimeText },
            { "todayPlaytime", todayPlaytimeText },
            { "sessionPlaytime", sessionPlaytimeText },
        });

        if (completed) {
            s_pendingComplete = std::move(caption);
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