#include "NotifierPopup.hpp"
#include "History.hpp"
#include "Notify.hpp"
#include "Stats.hpp"

#include <Geode/binding/ButtonSprite.hpp>
#include <Geode/binding/CCMenuItemSpriteExtra.hpp>
#include <Geode/binding/CCMenuItemToggler.hpp>
#include <Geode/binding/PlayLayer.hpp>

#include <tuple>

using namespace geode::prelude;
using cfg::Service;

namespace {
    constexpr float WIDTH = 380.f;
    constexpr float HEIGHT = 290.f;
    constexpr size_t ROWS_PER_PAGE = 4;
    constexpr size_t PROG_ROWS_PER_PAGE = 4;
    constexpr char const* TOKEN_FILTER =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:._-";
    constexpr char const* TELEGRAM_CHAT_FILTER =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789@_-";
    constexpr char const* DISCORD_CHAT_FILTER = "0123456789";

    int parsePercent(std::string const& text) {
        return std::clamp(utils::numFromString<int>(text).unwrapOr(0), 0, 100);
    }

    TextInput* percentInput(int value, Function<void(int)> onChange) {
        auto input = TextInput::create(50.f, "0");
        input->setCommonFilter(CommonFilter::Uint);
        input->setMaxCharCount(3);
        input->setString(fmt::format("{}", value));
        input->setScale(.75f);
        input->setCallback([onChange = std::move(onChange)](std::string const& text) mutable {
            onChange(parsePercent(text));
        });
        return input;
    }

    // Whole-number input (digits only), e.g. attempts or a run count.
    TextInput* numberInput(int value, int maxChars, float width, Function<void(int)> onChange) {
        auto input = TextInput::create(width, "0");
        input->setCommonFilter(CommonFilter::Uint);
        input->setMaxCharCount(static_cast<size_t>(maxChars));
        input->setString(fmt::format("{}", value));
        input->setScale(.75f);
        input->setCallback([onChange = std::move(onChange)](std::string const& text) mutable {
            onChange(utils::numFromString<int>(text).unwrapOr(0));
        });
        return input;
    }

    char const* serviceTitle(Service service) {
        return service == Service::Telegram ? "Telegram" : "Discord";
    }
}

NotifierPopup* NotifierPopup::create(PlayLayer* layer) {
    auto ret = new NotifierPopup();
    if (ret->init(layer)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool NotifierPopup::init(PlayLayer* layer) {
    // GJ_square02 is the gray panel (the default GJ_square01 is brown)
    if (!Popup::init(WIDTH, HEIGHT, "GJ_square02.png")) return false;

    m_key = cfg::levelKey(layer->m_level);
    m_startPos = collectStartPositions(layer);
    m_config = cfg::load(m_key, m_startPos.percents.size() + 1);
    for (auto service : { Service::Telegram, Service::Discord }) {
        auto i = index(service);
        m_token[i] = cfg::token(service);
        m_chat[i] = cfg::chatID(service);
        m_on[i] = cfg::serviceEnabled(service);
    }
    m_nickname = cfg::setting<std::string>("nickname");
    m_hashtag = cfg::setting<std::string>("hashtag");
    m_showAttempts = cfg::setting<bool>("show-attempts");
    m_showSession = cfg::setting<bool>("show-count-session");
    m_showTotal = cfg::setting<bool>("show-count-total");
    m_showProgs = cfg::setting<bool>("show-progs");
    m_progMin = static_cast<int>(cfg::setting<int64_t>("prog-min-runs"));
    m_progMax = static_cast<int>(cfg::setting<int64_t>("prog-max-runs"));

    // stats + progs
    m_realAttempts = layer->m_level->m_attempts.value();
    m_bonusAttempts = stats::bonusAttempts(m_key);
    auto bonusSeconds = stats::bonusPlaytime(m_key);
    m_bonusHours = static_cast<int>(bonusSeconds / 3600);
    m_bonusMinutes = static_cast<int>((bonusSeconds % 3600) / 60);
    m_showPlaytime = cfg::setting<bool>("show-playtime");
    m_showToday = cfg::setting<bool>("show-today");
    m_showSessionTime = cfg::setting<bool>("show-session-time");
    m_sessionPerLevel = cfg::setting<bool>("session-per-level");
    m_progs = history::list(m_key);

    this->setTitle("Notifier");

    // tab buttons
    auto tabs = this->addMenu(m_mainLayer);
    char const* names[6] = { "Runs", "TG", "Discord", "Extra", "Stats", "Progs" };
    for (size_t i = 0; i < 6; i++) {
        m_tabButtons[i] = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create(names[i], 56, true, "bigFont.fnt", "GJ_button_04.png", 24.f, .45f),
            [this, i](auto) { this->showTab(i); }
        );
        m_tabButtons[i]->setPosition({ WIDTH / 2 + (static_cast<float>(i) - 2.5f) * 60.f, HEIGHT - 46.f });
        tabs->addChild(m_tabButtons[i]);
    }

    // save button + status line
    auto saveBtn = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("Save", "goldFont.fnt", "GJ_button_01.png", .7f),
        [this](auto) {
            if (this->save()) this->setStatus("All changes saved", { 120, 255, 120 });
        }
    );
    saveBtn->setPosition({ WIDTH / 2 + 50.f, 22.f });
    tabs->addChild(saveBtn);

    m_status = this->addLabel(m_mainLayer, "", { WIDTH / 2, 46.f }, .3f, { .5f, .5f });

    for (auto& tab : m_tabs) {
        tab = CCNode::create();
        m_mainLayer->addChild(tab);
    }

    this->buildRunsTab();
    this->buildServiceTab(Service::Telegram);
    this->buildServiceTab(Service::Discord);
    this->buildExtraTab();
    this->buildStatsTab();
    this->buildProgsTab();

    // open the service tab first if nothing is set up yet
    bool anyReady = cfg::serviceReady(Service::Telegram) || cfg::serviceReady(Service::Discord);
    size_t first = anyReady ? 0 : 1;
    this->showTab(first);
    return true;
}

CCLabelBMFont* NotifierPopup::addLabel(
    CCNode* parent, std::string const& text, CCPoint pos, float scale, CCPoint anchor, char const* font
) {
    auto label = CCLabelBMFont::create(text.c_str(), font);
    label->setScale(scale);
    label->setAnchorPoint(anchor);
    label->setPosition(pos);
    parent->addChild(label);
    return label;
}

CCMenu* NotifierPopup::addMenu(CCNode* parent) {
    auto menu = CCMenu::create();
    menu->ignoreAnchorPointForPosition(true);
    menu->setPosition({ 0.f, 0.f });
    menu->setContentSize({ WIDTH, HEIGHT });
    parent->addChild(menu);
    return menu;
}

void NotifierPopup::showTab(size_t tab) {
    for (size_t i = 0; i < m_tabs.size(); i++) {
        bool active = i == tab;
        m_tabs[i]->setVisible(active);
        // hidden text inputs and buttons must not receive touches
        m_tabs[i]->setPositionX(active ? 0.f : 10000.f);
        static_cast<ButtonSprite*>(m_tabButtons[i]->getNormalImage())
            ->updateBGImage(active ? "GJ_button_01.png" : "GJ_button_04.png");
    }
}

void NotifierPopup::buildRunsTab() {
    auto tab = m_tabs[0];
    auto menu = this->addMenu(tab);
    float left = 30.f;

    auto enabled = CCMenuItemExt::createTogglerWithStandardSprites(.6f, [this](CCMenuItemToggler* t) {
        // the callback fires before the toggler flips
        m_config.enabled = !t->isToggled();
        this->markDirty();
    });
    enabled->toggle(m_config.enabled);
    enabled->setPosition({ left, HEIGHT - 74.f });
    menu->addChild(enabled);
    this->addLabel(tab, "Enabled for this level", { left + 18.f, HEIGHT - 74.f }, .4f);

    auto mode = CCMenuItemExt::createTogglerWithStandardSprites(.6f, [this](CCMenuItemToggler* t) {
        m_config.runMode = !t->isToggled();
        this->markDirty();
        this->updateModeVisibility();
    });
    mode->toggle(m_config.runMode);
    mode->setPosition({ left, HEIGHT - 97.f });
    menu->addChild(mode);
    this->addLabel(tab, "Mode: minimum run progress", { left + 18.f, HEIGHT - 97.f }, .4f);
    this->addLabel(
        tab, "(off = Start positions mode)", { left + 18.f, HEIGHT - 111.f }, .5f,
        { 0.f, .5f }, "chatFont.fnt"
    )->setColor({ 200, 200, 200 });

    // reset run history of this level
    m_resetButton = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("Reset runs", "bigFont.fnt", "GJ_button_06.png", .5f),
        [this](auto) {
            createQuickPopup(
                "Reset runs", "Forget all recorded runs and counters (x2, x19) of this level?",
                "Cancel", "Reset",
                [self = Ref(this)](FLAlertLayer*, bool reset) {
                    if (!reset) return;
                    history::reset(self->m_key);
                    self->setStatus("Runs of this level were reset", { 120, 255, 120 });
                }
            );
        }
    );
    m_resetButton->setPosition({ WIDTH / 2 - 70.f, 22.f });
    menu->addChild(m_resetButton);

    // --- minimum run progress mode ---
    m_runModeNode = CCNode::create();
    tab->addChild(m_runModeNode);

    this->addLabel(m_runModeNode, "Minimum run length (%)", { left, HEIGHT - 145.f }, .4f);
    auto minRun = percentInput(m_config.minRun, [this](int value) {
        if (m_config.minRun == value) return;
        m_config.minRun = value;
        this->markDirty();
    });
    minRun->setPosition({ WIDTH - 60.f, HEIGHT - 145.f });
    m_runModeNode->addChild(minRun);

    this->addLabel(
        m_runModeNode, "Example: 4% -> 54% counts as a 50% run.", { left, HEIGHT - 172.f }, .55f,
        { 0.f, .5f }, "chatFont.fnt"
    );
    this->addLabel(
        m_runModeNode, "0% = every run is sent. Noclip: every collision starts a new run.",
        { left, HEIGHT - 187.f }, .55f, { 0.f, .5f }, "chatFont.fnt"
    );

    // --- start positions mode ---
    m_startPosNode = CCNode::create();
    tab->addChild(m_startPosNode);

    this->addLabel(m_startPosNode, "Start", { left, HEIGHT - 128.f }, .35f)->setColor({ 255, 200, 80 });
    this->addLabel(m_startPosNode, "Notify", { WIDTH - 130.f, HEIGHT - 128.f }, .35f, { .5f, .5f })
        ->setColor({ 255, 200, 80 });
    this->addLabel(m_startPosNode, "Min end %", { WIDTH - 60.f, HEIGHT - 128.f }, .35f, { .5f, .5f })
        ->setColor({ 255, 200, 80 });

    m_rowsNode = CCNode::create();
    m_startPosNode->addChild(m_rowsNode);

    size_t rows = m_startPos.percents.size() + 1;
    if (rows > ROWS_PER_PAGE) {
        // page controls sit in their own strip below the rows
        m_pageMenu = this->addMenu(m_startPosNode);
        auto prevSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        prevSpr->setScale(.4f);
        auto prev = CCMenuItemExt::createSpriteExtra(prevSpr, [this](auto) {
            if (m_page > 0) {
                m_page--;
                this->buildRows();
            }
        });
        prev->setPosition({ WIDTH / 2 - 45.f, 66.f });
        m_pageMenu->addChild(prev);

        auto nextSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        nextSpr->setScale(.4f);
        nextSpr->setFlipX(true);
        auto next = CCMenuItemExt::createSpriteExtra(nextSpr, [this](auto) {
            size_t pages = (m_startPos.percents.size() + ROWS_PER_PAGE) / ROWS_PER_PAGE;
            if (m_page + 1 < pages) {
                m_page++;
                this->buildRows();
            }
        });
        next->setPosition({ WIDTH / 2 + 45.f, 66.f });
        m_pageMenu->addChild(next);

        m_pageLabel = this->addLabel(m_startPosNode, "", { WIDTH / 2, 66.f }, .4f, { .5f, .5f });
        // start on the page with the active start position
        m_page = m_startPos.activeRow / ROWS_PER_PAGE;
    }

    if (m_startPos.percents.empty()) {
        this->addLabel(
            m_startPosNode, "No start positions in this level - only runs from 0% count.",
            { left, 66.f }, .5f, { 0.f, .5f }, "chatFont.fnt"
        )->setColor({ 200, 200, 200 });
    }

    this->buildRows();
    this->updateModeVisibility();
}

void NotifierPopup::buildRows() {
    m_rowsNode->removeAllChildren();
    auto menu = this->addMenu(m_rowsNode);

    size_t rows = m_startPos.percents.size() + 1;
    size_t first = m_page * ROWS_PER_PAGE;
    size_t last = std::min(rows, first + ROWS_PER_PAGE);

    for (size_t row = first; row < last; row++) {
        float y = HEIGHT - 150.f - static_cast<float>(row - first) * 21.f;

        std::string name = row == 0
            ? "From 0%"
            : fmt::format("SP {} ({}%)", row, cfg::formatPercent(m_startPos.percents[row - 1]));
        auto label = this->addLabel(m_rowsNode, name, { 30.f, y }, .35f);
        if (row == m_startPos.activeRow) {
            label->setColor({ 120, 255, 120 }); // the start position you are playing from
        }

        auto toggle = CCMenuItemExt::createTogglerWithStandardSprites(.5f, [this, row](CCMenuItemToggler* t) {
            m_config.rowOn[row] = !t->isToggled();
            this->markDirty();
        });
        toggle->toggle(m_config.rowOn[row]);
        toggle->setPosition({ WIDTH - 130.f, y });
        menu->addChild(toggle);

        auto input = percentInput(m_config.rowMin[row], [this, row](int value) {
            if (m_config.rowMin[row] == value) return;
            m_config.rowMin[row] = value;
            this->markDirty();
        });
        input->setPosition({ WIDTH - 60.f, y });
        m_rowsNode->addChild(input);
    }

    if (m_pageLabel) {
        size_t pages = (rows + ROWS_PER_PAGE - 1) / ROWS_PER_PAGE;
        m_pageLabel->setString(fmt::format("{}/{}", m_page + 1, pages).c_str());
    }
}

void NotifierPopup::updateModeVisibility() {
    m_runModeNode->setVisible(m_config.runMode);
    m_startPosNode->setVisible(!m_config.runMode);
    // keep hidden inputs out of reach
    m_runModeNode->setPositionX(m_config.runMode ? 0.f : 10000.f);
    m_startPosNode->setPositionX(m_config.runMode ? 10000.f : 0.f);
}

void NotifierPopup::buildServiceTab(Service service) {
    auto tab = m_tabs[service == Service::Telegram ? 1 : 2];
    auto i = index(service);
    bool telegram = service == Service::Telegram;
    float left = 30.f;

    auto menu = this->addMenu(tab);

    auto enabled = CCMenuItemExt::createTogglerWithStandardSprites(.6f, [this, i](CCMenuItemToggler* t) {
        m_on[i] = !t->isToggled();
        this->markDirty();
    });
    enabled->toggle(m_on[i]);
    enabled->setPosition({ left, HEIGHT - 76.f });
    menu->addChild(enabled);
    this->addLabel(tab, fmt::format("Send to {}", serviceTitle(service)), { left + 18.f, HEIGHT - 76.f }, .4f);

    this->addLabel(tab, "Bot token", { left, HEIGHT - 106.f }, .4f);
    auto tokenInput = TextInput::create(210.f, "Bot token (always hidden)");
    tokenInput->setFilter(TOKEN_FILTER);
    tokenInput->setPasswordMode(true);
    tokenInput->setScale(.8f);
    tokenInput->setString(m_token[i]);
    tokenInput->setPosition({ WIDTH - 110.f, HEIGHT - 106.f });
    tokenInput->setCallback([this, i](std::string const& text) {
        if (m_token[i] == text) return;
        m_token[i] = text;
        this->markDirty();
    });
    tab->addChild(tokenInput);
    m_tokenInput[i] = tokenInput;

    this->addLabel(tab, telegram ? "Channel" : "Channel ID", { left, HEIGHT - 134.f }, .4f);
    auto chatInput = TextInput::create(210.f, telegram ? "@name or -100..." : "Channel ID (numbers)");
    chatInput->setFilter(telegram ? TELEGRAM_CHAT_FILTER : DISCORD_CHAT_FILTER);
    chatInput->setScale(.8f);
    chatInput->setString(m_chat[i]);
    chatInput->setPosition({ WIDTH - 110.f, HEIGHT - 134.f });
    chatInput->setCallback([this, i](std::string const& text) {
        if (m_chat[i] == text) return;
        m_chat[i] = text;
        this->markDirty();
    });
    tab->addChild(chatInput);
    m_chatInput[i] = chatInput;

    auto clear = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("Clear token", "bigFont.fnt", "GJ_button_06.png", .45f),
        [this, i](auto) {
            m_token[i].clear();
            m_tokenInput[i]->setString("");
            this->markDirty();
            this->setStatus("Token cleared - press Save to apply", { 255, 200, 80 });
        }
    );
    clear->setPosition({ WIDTH / 2 - 60.f, HEIGHT - 166.f });
    menu->addChild(clear);

    auto test = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("Send test", "bigFont.fnt", "GJ_button_02.png", .45f),
        [this, service, i](auto) {
            this->setStatus("Sending test message...", { 255, 255, 255 });
            notify::sendTest(service, m_token[i], m_chat[i], [self = Ref(this)](bool ok, std::string error) {
                if (ok) self->setStatus("Test message sent!", { 120, 255, 120 });
                else self->setStatus(error, { 255, 110, 110 });
            });
        }
    );
    test->setPosition({ WIDTH / 2 + 60.f, HEIGHT - 166.f });
    menu->addChild(test);

    std::array<char const*, 3> help = telegram
        ? std::array<char const*, 3>{
            "1. Create a bot with @BotFather and copy its token.",
            "2. Add the bot to your channel as an admin.",
            "3. Paste the token and channel, press Send test, then Save.",
        }
        : std::array<char const*, 3>{
            "1. Create a bot in the Discord Developer Portal, copy its token.",
            "2. Invite it to your server (Send Messages + Attach Files).",
            "3. Enable Developer Mode, copy the channel ID, press Send test.",
        };
    for (size_t line = 0; line < help.size(); line++) {
        this->addLabel(
            tab, help[line], { left, HEIGHT - 196.f - static_cast<float>(line) * 14.f }, .55f,
            { 0.f, .5f }, "chatFont.fnt"
        );
    }
}

void NotifierPopup::buildExtraTab() {
    auto tab = m_tabs[3];
    auto menu = this->addMenu(tab);
    float left = 30.f;

    this->addLabel(tab, "Nickname", { left, HEIGHT - 78.f }, .4f);
    auto nick = TextInput::create(180.f, "empty = GD username");
    nick->setMaxCharCount(32);
    nick->setScale(.8f);
    nick->setString(m_nickname);
    nick->setPosition({ WIDTH - 100.f, HEIGHT - 78.f });
    nick->setCallback([this](std::string const& text) {
        if (m_nickname == text) return;
        m_nickname = text;
        this->markDirty();
    });
    tab->addChild(nick);

    this->addLabel(tab, "Hashtag", { left, HEIGHT - 102.f }, .4f);
    auto tag = TextInput::create(180.f, "#hashtag (empty = none)");
    tag->setMaxCharCount(40);
    tag->setScale(.8f);
    tag->setString(m_hashtag);
    tag->setPosition({ WIDTH - 100.f, HEIGHT - 102.f });
    tag->setCallback([this](std::string const& text) {
        if (m_hashtag == text) return;
        m_hashtag = text;
        this->markDirty();
    });
    tab->addChild(tag);

    struct Toggle { char const* label; bool NotifierPopup::* value; };
    Toggle toggles[] = {
        { "Show attempts", &NotifierPopup::m_showAttempts },
        { "Show run count: this session (x2)", &NotifierPopup::m_showSession },
        { "Show run count: all time (total x19)", &NotifierPopup::m_showTotal },
        { "Show progs (beaten in several runs)", &NotifierPopup::m_showProgs },
    };
    float y = HEIGHT - 132.f;
    for (auto const& toggle : toggles) {
        auto value = toggle.value;
        auto button = CCMenuItemExt::createTogglerWithStandardSprites(.55f, [this, value](CCMenuItemToggler* t) {
            this->*value = !t->isToggled();
            this->markDirty();
        });
        button->toggle(this->*value);
        button->setPosition({ left, y });
        menu->addChild(button);
        this->addLabel(tab, toggle.label, { left + 18.f, y }, .36f);
        y -= 20.f;
    }

    this->addLabel(tab, "Prog: beaten in N runs, from / to", { left, y - 6.f }, .36f);
    auto progMin = TextInput::create(40.f, "2");
    progMin->setCommonFilter(CommonFilter::Uint);
    progMin->setMaxCharCount(2);
    progMin->setString(fmt::format("{}", m_progMin));
    progMin->setScale(.75f);
    progMin->setPosition({ WIDTH - 90.f, y - 6.f });
    progMin->setCallback([this](std::string const& text) {
        int value = utils::numFromString<int>(text).unwrapOr(0);
        if (m_progMin == value) return;
        m_progMin = value;
        this->markDirty();
    });
    tab->addChild(progMin);

    auto progMax = TextInput::create(40.f, "8");
    progMax->setCommonFilter(CommonFilter::Uint);
    progMax->setMaxCharCount(2);
    progMax->setString(fmt::format("{}", m_progMax));
    progMax->setScale(.75f);
    progMax->setPosition({ WIDTH - 45.f, y - 6.f });
    progMax->setCallback([this](std::string const& text) {
        int value = utils::numFromString<int>(text).unwrapOr(0);
        if (m_progMax == value) return;
        m_progMax = value;
        this->markDirty();
    });
    tab->addChild(progMax);

    this->addLabel(
        tab, "Allowed range 2-20. A level beaten in more runs gets the normal message.",
        { left, y - 28.f }, .5f, { 0.f, .5f }, "chatFont.fnt"
    )->setColor({ 200, 200, 200 });
}

void NotifierPopup::refreshInfo() {
    if (!m_infoAttempts || !m_infoPlaytime) return;
    auto snap = stats::snapshot(m_key, m_realAttempts);
    m_infoAttempts->setString(fmt::format(
        "Attempts: {} ({} old + {} real), +{} today",
        snap.attemptsTotal, snap.attemptsBonus, snap.attemptsReal, snap.attemptsToday
    ).c_str());
    m_infoPlaytime->setString(fmt::format(
        "Playtime: {} (+{} today), session {}",
        stats::duration(snap.playtime), stats::duration(snap.playtimeToday), stats::duration(snap.session)
    ).c_str());
}

void NotifierPopup::buildStatsTab() {
    auto tab = m_tabs[4];
    auto menu = this->addMenu(tab);
    float left = 30.f;

    this->addLabel(tab, "Old attempts (added)", { left, HEIGHT - 76.f }, .4f);
    auto attempts = numberInput(m_bonusAttempts, 9, 100.f, [this](int value) {
        if (m_bonusAttempts == value) return;
        m_bonusAttempts = value;
        this->markDirty();
    });
    attempts->setPosition({ WIDTH - 80.f, HEIGHT - 76.f });
    tab->addChild(attempts);

    this->addLabel(tab, "Old playtime (h / min)", { left, HEIGHT - 102.f }, .4f);
    auto hours = numberInput(m_bonusHours, 5, 70.f, [this](int value) {
        if (m_bonusHours == value) return;
        m_bonusHours = value;
        this->markDirty();
    });
    hours->setPosition({ WIDTH - 105.f, HEIGHT - 102.f });
    tab->addChild(hours);
    auto minutes = numberInput(m_bonusMinutes, 3, 50.f, [this](int value) {
        if (m_bonusMinutes == value) return;
        m_bonusMinutes = value;
        this->markDirty();
    });
    minutes->setPosition({ WIDTH - 52.f, HEIGHT - 102.f });
    tab->addChild(minutes);

    struct Toggle { char const* label; bool NotifierPopup::* value; };
    Toggle toggles[] = {
        { "Show playtime", &NotifierPopup::m_showPlaytime },
        { "Show \"today\" values", &NotifierPopup::m_showToday },
        { "Show session time", &NotifierPopup::m_showSessionTime },
        { "Session: from level entry (off: game start)", &NotifierPopup::m_sessionPerLevel },
    };
    float y = HEIGHT - 130.f;
    for (auto const& toggle : toggles) {
        auto value = toggle.value;
        auto button = CCMenuItemExt::createTogglerWithStandardSprites(.55f, [this, value](CCMenuItemToggler* t) {
            this->*value = !t->isToggled();
            this->markDirty();
        });
        button->toggle(this->*value);
        button->setPosition({ left, y });
        menu->addChild(button);
        this->addLabel(tab, toggle.label, { left + 18.f, y }, .36f);
        y -= 22.f;
    }

    m_infoAttempts = this->addLabel(tab, "", { left, 76.f }, .55f, { 0.f, .5f }, "chatFont.fnt");
    m_infoPlaytime = this->addLabel(tab, "", { left, 63.f }, .55f, { 0.f, .5f }, "chatFont.fnt");
    m_infoAttempts->setColor({ 200, 200, 200 });
    m_infoPlaytime->setColor({ 200, 200, 200 });
    this->refreshInfo();
}

void NotifierPopup::buildProgsTab() {
    auto tab = m_tabs[5];
    auto menu = this->addMenu(tab);

    auto header = [&](char const* text, float x) {
        this->addLabel(tab, text, { x, HEIGHT - 70.f }, .33f, { .5f, .5f })->setColor({ 255, 200, 80 });
    };
    header("Start %", 80.f);
    header("End %", 140.f);
    header("Count", 215.f);

    m_progRowsNode = CCNode::create();
    tab->addChild(m_progRowsNode);

    // page arrows (a separate menu, so rebuilding the rows never frees a pressed button)
    auto prevSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
    prevSpr->setScale(.4f);
    auto prev = CCMenuItemExt::createSpriteExtra(prevSpr, [this](auto) {
        if (m_progPage > 0) {
            m_progPage--;
            this->rebuildProgsLater();
        }
    });
    prev->setPosition({ WIDTH / 2 - 45.f, 112.f });
    menu->addChild(prev);

    auto nextSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
    nextSpr->setScale(.4f);
    nextSpr->setFlipX(true);
    auto next = CCMenuItemExt::createSpriteExtra(nextSpr, [this](auto) {
        size_t pages = std::max<size_t>(1, (m_progs.size() + PROG_ROWS_PER_PAGE - 1) / PROG_ROWS_PER_PAGE);
        if (m_progPage + 1 < pages) {
            m_progPage++;
            this->rebuildProgsLater();
        }
    });
    next->setPosition({ WIDTH / 2 + 45.f, 112.f });
    menu->addChild(next);

    m_progPageLabel = this->addLabel(tab, "", { WIDTH / 2, 112.f }, .4f, { .5f, .5f });

    // add a new run
    this->addLabel(tab, "New", { 30.f, 86.f }, .35f)->setColor({ 120, 255, 120 });
    auto newStart = numberInput(m_newStart, 3, 50.f, [this](int value) { m_newStart = value; });
    newStart->setPosition({ 80.f, 86.f });
    tab->addChild(newStart);
    this->addLabel(tab, "-", { 110.f, 86.f }, .5f, { .5f, .5f });
    auto newEnd = numberInput(m_newEnd, 3, 50.f, [this](int value) { m_newEnd = value; });
    newEnd->setPosition({ 140.f, 86.f });
    tab->addChild(newEnd);
    this->addLabel(tab, "x", { 180.f, 86.f }, .4f, { .5f, .5f });
    auto newCount = numberInput(m_newCount, 5, 70.f, [this](int value) { m_newCount = value; });
    newCount->setPosition({ 215.f, 86.f });
    tab->addChild(newCount);

    auto add = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("Add", "goldFont.fnt", "GJ_button_01.png", .5f),
        [this](auto) { this->addProg(); }
    );
    add->setPosition({ 290.f, 86.f });
    menu->addChild(add);

    this->buildProgRows();
}

void NotifierPopup::rebuildProgsLater() {
    // rebuilt on the next frame: a pressed button must not be freed while it is still running
    this->runAction(CCSequence::create(
        CCDelayTime::create(0.f),
        CallFuncExt::create([this]() { this->buildProgRows(); }),
        nullptr
    ));
}

void NotifierPopup::buildProgRows() {
    m_progRowsNode->removeAllChildren();
    auto menu = this->addMenu(m_progRowsNode);

    size_t pages = std::max<size_t>(1, (m_progs.size() + PROG_ROWS_PER_PAGE - 1) / PROG_ROWS_PER_PAGE);
    if (m_progPage >= pages) m_progPage = pages - 1;
    size_t first = m_progPage * PROG_ROWS_PER_PAGE;
    size_t last = std::min(m_progs.size(), first + PROG_ROWS_PER_PAGE);

    for (size_t i = first; i < last; i++) {
        float y = HEIGHT - 90.f - static_cast<float>(i - first) * 21.f;

        auto start = numberInput(m_progs[i].start, 3, 50.f, [this, i](int value) {
            if (i >= m_progs.size() || m_progs[i].start == value) return;
            m_progs[i].start = value;
            m_progsChanged = true;
            this->markDirty();
        });
        start->setPosition({ 80.f, y });
        m_progRowsNode->addChild(start);

        this->addLabel(m_progRowsNode, "-", { 110.f, y }, .5f, { .5f, .5f });

        auto end = numberInput(m_progs[i].end, 3, 50.f, [this, i](int value) {
            if (i >= m_progs.size() || m_progs[i].end == value) return;
            m_progs[i].end = value;
            m_progsChanged = true;
            this->markDirty();
        });
        end->setPosition({ 140.f, y });
        m_progRowsNode->addChild(end);

        this->addLabel(m_progRowsNode, "x", { 180.f, y }, .4f, { .5f, .5f });

        auto count = numberInput(m_progs[i].count, 5, 70.f, [this, i](int value) {
            if (i >= m_progs.size() || m_progs[i].count == value) return;
            m_progs[i].count = value;
            m_progsChanged = true;
            this->markDirty();
        });
        count->setPosition({ 215.f, y });
        m_progRowsNode->addChild(count);

        auto trash = CCSprite::createWithSpriteFrameName("GJ_deleteBtn_001.png");
        trash->setScale(.5f);
        auto remove = CCMenuItemExt::createSpriteExtra(trash, [this, i](auto) {
            if (i >= m_progs.size()) return;
            m_progs.erase(m_progs.begin() + static_cast<std::ptrdiff_t>(i));
            m_progsChanged = true;
            this->markDirty();
            this->rebuildProgsLater();
        });
        remove->setPosition({ 290.f, y });
        menu->addChild(remove);
    }

    if (m_progs.empty()) {
        this->addLabel(
            m_progRowsNode, "No recorded runs for this level yet. Add one below.",
            { 30.f, HEIGHT - 100.f }, .55f, { 0.f, .5f }, "chatFont.fnt"
        )->setColor({ 200, 200, 200 });
    }

    if (m_progPageLabel) {
        m_progPageLabel->setString(fmt::format("{}/{}", m_progPage + 1, pages).c_str());
    }
}

void NotifierPopup::addProg() {
    if (m_newStart < 0 || m_newEnd > 100 || m_newStart >= m_newEnd) {
        this->setStatus("New run: start must be lower than end (0-100)", { 255, 110, 110 });
        return;
    }
    if (m_newCount <= 0) {
        this->setStatus("New run: count must be at least 1", { 255, 110, 110 });
        return;
    }

    bool merged = false;
    for (auto& entry : m_progs) {
        if (entry.start == m_newStart && entry.end == m_newEnd) {
            entry.count += m_newCount;
            merged = true;
            break;
        }
    }
    if (!merged) {
        m_progs.push_back({ m_newStart, m_newEnd, m_newCount });
        std::stable_sort(m_progs.begin(), m_progs.end(), [](auto const& a, auto const& b) {
            return std::tie(a.start, a.end) < std::tie(b.start, b.end);
        });
    }
    for (size_t i = 0; i < m_progs.size(); i++) {
        if (m_progs[i].start == m_newStart && m_progs[i].end == m_newEnd) {
            m_progPage = i / PROG_ROWS_PER_PAGE; // show the new row
            break;
        }
    }
    m_progsChanged = true;
    this->markDirty();
    this->rebuildProgsLater();
}

void NotifierPopup::markDirty() {
    m_dirty = true;
    this->setStatus("Unsaved changes - press Save", { 255, 200, 80 });
}

void NotifierPopup::setStatus(std::string const& text, ccColor3B color) {
    if (!m_status) return;
    m_status->setString(text.c_str());
    m_status->setColor(color);
    // keep long error messages inside the popup
    float maxWidth = WIDTH - 40.f;
    m_status->setScale(.3f);
    if (m_status->getScaledContentSize().width > maxWidth) {
        m_status->setScale(.3f * maxWidth / m_status->getScaledContentSize().width);
    }
}

bool NotifierPopup::save() {
    // validate the run history first: nothing is written if a row is broken
    if (m_progsChanged) {
        for (auto const& entry : m_progs) {
            // rows with count 0 are simply removed
            if (entry.count <= 0) continue;
            if (entry.start < 0 || entry.end > 100 || entry.start >= entry.end) {
                this->setStatus("Progs: every row needs 0 <= start < end <= 100", { 255, 110, 110 });
                return false;
            }
        }
    }

    cfg::save(m_key, m_config);
    for (auto service : { Service::Telegram, Service::Discord }) {
        auto i = index(service);
        cfg::setToken(service, m_token[i]);
        cfg::setChatID(service, m_chat[i]);
        cfg::setServiceEnabled(service, m_on[i]);
    }

    // global message options
    auto mod = Mod::get();
    m_progMin = std::clamp(m_progMin, 2, 20);
    m_progMax = std::clamp(m_progMax, m_progMin, 20);
    mod->setSettingValue<std::string>("nickname", m_nickname);
    mod->setSettingValue<std::string>("hashtag", m_hashtag);
    mod->setSettingValue<bool>("show-attempts", m_showAttempts);
    mod->setSettingValue<bool>("show-count-session", m_showSession);
    mod->setSettingValue<bool>("show-count-total", m_showTotal);
    mod->setSettingValue<bool>("show-progs", m_showProgs);
    mod->setSettingValue<int64_t>("prog-min-runs", m_progMin);
    mod->setSettingValue<int64_t>("prog-max-runs", m_progMax);
    mod->setSettingValue<bool>("show-playtime", m_showPlaytime);
    mod->setSettingValue<bool>("show-today", m_showToday);
    mod->setSettingValue<bool>("show-session-time", m_showSessionTime);
    mod->setSettingValue<bool>("session-per-level", m_sessionPerLevel);

    // per-level stats
    m_bonusAttempts = std::clamp(m_bonusAttempts, 0, 999999999);
    m_bonusHours = std::clamp(m_bonusHours, 0, 99999);
    m_bonusMinutes = std::clamp(m_bonusMinutes, 0, 999);
    stats::setBonusAttempts(m_key, m_bonusAttempts);
    stats::setBonusPlaytime(m_key, static_cast<int64_t>(m_bonusHours) * 3600 + static_cast<int64_t>(m_bonusMinutes) * 60);
    this->refreshInfo();

    // run history
    if (m_progsChanged) {
        history::replace(m_key, m_progs);
        m_progs = history::list(m_key); // merged / sorted / cleaned
        m_progsChanged = false;
        this->rebuildProgsLater();
    }

    m_dirty = false;
    return true;
}

void NotifierPopup::onClose(CCObject* sender) {
    if (!m_dirty) {
        Popup::onClose(sender);
        return;
    }
    createQuickPopup(
        "Unsaved changes", "Save changes before closing?", "Discard", "Save",
        [self = Ref(this)](FLAlertLayer*, bool save) {
            if (save && !self->save()) return; // invalid input: stay open so it can be fixed
            self->m_dirty = false;
            self->Popup::onClose(nullptr);
        }
    );
}
