#pragma once

#include "Chain.hpp"
#include "Config.hpp"

#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>

#include <array>

// Pause-menu popup with five tabs:
//  - Runs: per-level settings (enabled, mode, thresholds per start position)
//  - Telegram / Discord: bot token (hidden), channel, on/off, test message
//  - Extra: nickname, what the messages show, prog limits
//  - History: playtime, attempts, run-history editor (add / remove runs)
class NotifierPopup : public geode::Popup {
public:
    static NotifierPopup* create(PlayLayer* layer);
    void onClose(cocos2d::CCObject* sender) override;

protected:
    bool init(PlayLayer* layer);

    void showTab(size_t tab);
    void buildRunsTab();
    void buildServiceTab(cfg::Service service);
    void buildExtraTab();
    void buildHistoryTab();
    void buildRows();
    void updateModeVisibility();
    void markDirty();
    void setStatus(std::string const& text, cocos2d::ccColor3B color);
    void save();

    void updatePlaytimeLabel();
    void updateAttemptsLabel();
    void rebuildHistoryList();
    void promptAddRun();
    void promptRemoveRun(chain::Run run);

    cocos2d::CCLabelBMFont* addLabel(
        cocos2d::CCNode* parent, std::string const& text, cocos2d::CCPoint pos,
        float scale, cocos2d::CCPoint anchor = { 0.f, .5f }, char const* font = "bigFont.fnt"
    );
    cocos2d::CCMenu* addMenu(cocos2d::CCNode* parent);

    static size_t index(cfg::Service service) { return service == cfg::Service::Telegram ? 0 : 1; }

    std::string m_key;
    StartPosInfo m_startPos;
    cfg::LevelConfig m_config;
    std::array<std::string, 2> m_token;
    std::array<std::string, 2> m_chat;
    std::array<bool, 2> m_on{};
    std::string m_nickname;
    bool m_showAttempts = true;
    bool m_showSession = true;
    bool m_showTotal = true;
    bool m_showProgs = true;
    int m_progMin = 2;
    int m_progMax = 8;
    bool m_dirty = false;
    size_t m_page = 0;

    std::array<cocos2d::CCNode*, 5> m_tabs{};
    std::array<CCMenuItemSpriteExtra*, 5> m_tabButtons{};
    cocos2d::CCNode* m_runModeNode = nullptr;
    cocos2d::CCNode* m_startPosNode = nullptr;
    cocos2d::CCNode* m_rowsNode = nullptr;
    cocos2d::CCMenu* m_pageMenu = nullptr;
    cocos2d::CCLabelBMFont* m_pageLabel = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    CCMenuItemSpriteExtra* m_resetButton = nullptr;
    std::array<geode::TextInput*, 2> m_tokenInput{};
    std::array<geode::TextInput*, 2> m_chatInput{};

    // History tab
    cocos2d::CCNode* m_historyListNode = nullptr;
    geode::TextInput* m_histStartInput = nullptr;
    geode::TextInput* m_histEndInput = nullptr;
    geode::TextInput* m_histCountInput = nullptr;
    cocos2d::CCLabelBMFont* m_playtimeLabel = nullptr;
    cocos2d::CCLabelBMFont* m_attemptsLabel = nullptr;
};