#pragma once

#include "Config.hpp"
#include "History.hpp"

#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>

#include <array>

// Pause-menu popup with six tabs:
//  - Runs: per-level settings (enabled, mode, thresholds per start position)
//  - Services: Telegram and Discord side by side (bot token (hidden), channel, on/off, test message)
//  - Extra: nickname, what the messages show, prog limits
//  - Stats: attempts from an old copy, starting playtime, playtime / session options
//  - Progs: editor of the recorded runs of this level (add / change / delete)
//  - Today: send the runs of this session, minimum length, "25%+ xN" counters
class NotifierPopup : public geode::Popup {
public:
    static NotifierPopup* create(PlayLayer* layer);
    void onClose(cocos2d::CCObject* sender) override;

protected:
    bool init(PlayLayer* layer);

    void showTab(size_t tab);
    void buildRunsTab();
    void buildServicesTab();
    void buildTodayTab();
    void sendToday();
    void buildExtraTab();
    void buildStatsTab();
    void buildProgsTab();
    void buildProgRows();
    void rebuildProgsLater();
    void refreshInfo();
    void addProg();
    void buildRows();
    void updateModeVisibility();
    void markDirty();
    void setStatus(std::string const& text, cocos2d::ccColor3B color);
    // returns false if something is invalid and was not saved (the status line says what)
    bool save();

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
    std::string m_hashtag;
    std::string m_levelName;
    std::string m_thresholds;
    int m_todayMin = 5;
    bool m_showAttempts = true;
    bool m_showSession = true;
    bool m_showTotal = true;
    bool m_showProgs = true;
    int m_progMin = 2;
    int m_progMax = 8;

    // Stats tab
    int m_realAttempts = 0;
    int m_bonusAttempts = 0;
    int m_bonusHours = 0;
    int m_bonusMinutes = 0;
    bool m_showPlaytime = true;
    bool m_showToday = true;
    bool m_showSessionTime = false;
    bool m_sessionPerLevel = false;
    cocos2d::CCLabelBMFont* m_infoAttempts = nullptr;
    cocos2d::CCLabelBMFont* m_infoPlaytime = nullptr;

    // Progs tab: working copy of this level's run history
    std::vector<history::Entry> m_progs;
    bool m_progsChanged = false;
    size_t m_progPage = 0;
    int m_newStart = 0;
    int m_newEnd = 100;
    int m_newCount = 1;
    cocos2d::CCNode* m_progRowsNode = nullptr;
    cocos2d::CCLabelBMFont* m_progPageLabel = nullptr;
    bool m_dirty = false;
    size_t m_page = 0;

    std::array<cocos2d::CCNode*, 6> m_tabs{};
    std::array<CCMenuItemSpriteExtra*, 6> m_tabButtons{};
    cocos2d::CCNode* m_runModeNode = nullptr;
    cocos2d::CCNode* m_startPosNode = nullptr;
    cocos2d::CCNode* m_rowsNode = nullptr;
    cocos2d::CCMenu* m_pageMenu = nullptr;
    cocos2d::CCLabelBMFont* m_pageLabel = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    CCMenuItemSpriteExtra* m_resetButton = nullptr;
    std::array<geode::TextInput*, 2> m_tokenInput{};
    std::array<geode::TextInput*, 2> m_chatInput{};
};
