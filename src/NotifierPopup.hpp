#pragma once

#include "Config.hpp"
#include "History.hpp"
#include "Routes.hpp"

#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/TextInput.hpp>

#include <array>
#include <vector>

// Pause-menu popup with four tabs:
//  - Settings (scrolls): runs of this level, message options, attempts / playtime, today's runs
//  - Services: Telegram and Discord side by side (bot token (hidden), channels, on/off, test message)
//  - Progs: editor of the recorded runs of this level (add / change / delete, page jump, length filter)
class NotifierPopup : public geode::Popup {
public:
    static NotifierPopup* create(PlayLayer* layer);
    void onClose(cocos2d::CCObject* sender) override;

protected:
    bool init(PlayLayer* layer);

    void showTab(size_t tab);
    void buildSettingsTab();
    void buildServicesTab();
    void buildProgsTab();
    void buildRoutesTab();
    void buildRouteRows();
    void rebuildRoutesLater();
    void removeRule(size_t index);
    void createTopicFor(size_t index);
    void exportRules();
    void importRules();
    void presets();
    void testRun();
    void copyFromLevel();
    std::vector<routes::Rule>& rules() { return m_editGlobal ? m_globalRules : m_rules; }
    void runTopicAction(routes::Rule const& rule, int action);
    void buildProgRows();
    void rebuildProgsLater();
    void updateProgView();
    size_t progPages() const;
    void sendToday();
    void showBeat();
    void sendBeat();
    void showPreview();
    void refreshInfo();
    void addProg();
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
    bool m_showRecord = true;
    bool m_summaryOn = true;
    bool m_summaryTime = true;
    bool m_summaryRecords = true;
    bool m_summaryDeaths = true;
    int m_autoMinutes = 0;
    int m_screenshotDelay = 100;
    int m_bestPercent = 0; // best percent of the level before this session
    int m_progMin = 2;
    int m_progMax = 8;

    // attempts / playtime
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
    std::vector<size_t> m_progView; // indices into m_progs that pass the length filter
    bool m_progsChanged = false;
    size_t m_progPage = 0;
    int m_progGoto = 1;
    int m_progFilter = 0;
    int m_newStart = 0;
    int m_newEnd = 100;
    int m_newCount = 1;
    cocos2d::CCNode* m_progRowsNode = nullptr;
    cocos2d::CCLabelBMFont* m_progPageLabel = nullptr;
    geode::TextInput* m_progPageInput = nullptr;
    bool m_dirty = false;

    // Routes tab (experimental): rules of this level + global routing options
    std::vector<routes::Rule> m_rules;
    bool m_routingOn = false;
    bool m_routingBase = false;
    std::string m_fallbackTelegram;
    std::string m_fallbackDiscord;
    int m_fallbackMin = 10;
    cocos2d::CCNode* m_routeHolder = nullptr;
    std::vector<routes::Rule> m_globalRules;
    bool m_useGlobal = true;
    bool m_editGlobal = false;
    std::string m_statsTelegram;
    std::string m_statsDiscord;
    cocos2d::CCNode* m_routeScroll = nullptr; // the ScrollLayer of the rules
    float m_routeTotal = 0.f;
    bool m_screenshots = true;
    bool m_quietOn = false;
    int m_quietStartH = 0;
    int m_quietStartM = 0;
    int m_quietEndH = 8;
    int m_quietEndM = 0;
    int m_quietMode = 0;

    std::array<cocos2d::CCNode*, 4> m_tabs{};
    std::array<CCMenuItemSpriteExtra*, 4> m_tabButtons{};
    geode::ScrollLayer* m_scroll = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    std::array<geode::TextInput*, 2> m_tokenInput{};
    std::array<geode::TextInput*, 2> m_chatInput{};
};
