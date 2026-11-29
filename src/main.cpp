#include "Config.hpp"
#include "NotifierPopup.hpp"
#include "Telegram.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <algorithm>
#include <cmath>

using namespace geode::prelude;

namespace {
    // Caption for a completed level; the screenshot is taken once the end screen is shown.
    std::optional<std::string> s_pendingComplete;
}

class $modify(NotifierPlayLayer, PlayLayer) {
    struct Fields {
        float runStart = 0.f;          // percent where the current run started
        bool deathHandled = false;     // one report per attempt (dual mode calls destroyPlayer twice)
        bool inCollision = false;      // noclip: currently inside a hazard
        unsigned int lastHitFrame = 0;
    };

    static void onModify(auto& self) {
        // Run before noclip mods: they skip the original destroyPlayer,
        // so hooks with a later priority would never see the collision.
        if (self.setHookPriority("PlayLayer::destroyPlayer", Priority::First).isErr()) {
            log::warn("Failed to set destroyPlayer hook priority");
        }
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        auto fields = m_fields.self();
        // In practice mode this is the checkpoint position after a respawn.
        fields->runStart = this->getCurrentPercent();
        fields->deathHandled = false;
        fields->inCollision = false;
        s_pendingComplete.reset();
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
        auto config = cfg::load(key, startPos.percents.size() + 1);
        if (!config.enabled) return;

        bool practice = m_isPracticeMode;
        double start = rawStart;
        // playing from a start position: the run starts there even if the
        // position wasn't known yet when the attempt began
        if (!practice && startPos.activeRow > 0) {
            start = std::max(start, startPos.percents[startPos.activeRow - 1]);
        }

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

        auto player = cfg::playerName();
        std::string level = m_level->m_levelName;
        auto startText = cfg::formatPercent(shownStart);
        auto endText = completed ? std::string("100") : cfg::formatPercent(shownEnd);

        std::string templ;
        if (completed && fromZero) templ = cfg::setting<std::string>("msg-beat");
        else if (fromZero) templ = cfg::setting<std::string>("msg-death");
        else templ = cfg::setting<std::string>("msg-run");

        auto caption = cfg::fillTemplate(templ, player, level, endText, startText, endText);

        if (completed) {
            s_pendingComplete = std::move(caption);
        }
        else {
            telegram::sendScreenshot(std::move(caption));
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
                telegram::sendScreenshot(caption);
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
