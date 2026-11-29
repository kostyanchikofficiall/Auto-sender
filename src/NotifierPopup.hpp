#pragma once

#include "Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>

// Pause-menu popup with two tabs:
//  - Runs: per-level settings (enabled, mode, thresholds per start position)
//  - Telegram: bot token (hidden), channel, test message
class NotifierPopup : public geode::Popup {
public:
    static NotifierPopup* create(PlayLayer* layer);
    void onClose(cocos2d::CCObject* sender) override;

protected:
    bool init(PlayLayer* layer);

    void showTab(bool telegram);
    void buildRunsTab();
    void buildTelegramTab();
    void buildRows();
    void updateModeVisibility();
    void markDirty();
    void setStatus(std::string const& text, cocos2d::ccColor3B color);
    void save();

    cocos2d::CCLabelBMFont* addLabel(
        cocos2d::CCNode* parent, std::string const& text, cocos2d::CCPoint pos,
        float scale, cocos2d::CCPoint anchor = { 0.f, .5f }, char const* font = "bigFont.fnt"
    );
    cocos2d::CCMenu* addMenu(cocos2d::CCNode* parent);

    std::string m_key;
    StartPosInfo m_startPos;
    cfg::LevelConfig m_config;
    std::string m_token;
    std::string m_chatID;
    bool m_dirty = false;
    size_t m_page = 0;

    cocos2d::CCNode* m_runsTab = nullptr;
    cocos2d::CCNode* m_telegramTab = nullptr;
    cocos2d::CCNode* m_runModeNode = nullptr;
    cocos2d::CCNode* m_startPosNode = nullptr;
    cocos2d::CCNode* m_rowsNode = nullptr;
    cocos2d::CCLabelBMFont* m_pageLabel = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    CCMenuItemSpriteExtra* m_runsTabBtn = nullptr;
    CCMenuItemSpriteExtra* m_telegramTabBtn = nullptr;
    geode::TextInput* m_tokenInput = nullptr;
    geode::TextInput* m_chatInput = nullptr;
};
