#include "NotifierPopup.hpp"
#include "History.hpp"
#include "Notify.hpp"

#include <Geode/binding/ButtonSprite.hpp>
#include <Geode/binding/CCMenuItemSpriteExtra.hpp>
#include <Geode/binding/CCMenuItemToggler.hpp>
#include <Geode/binding/PlayLayer.hpp>

#include <algorithm>

using namespace geode::prelude;
using cfg::Service;

namespace {
    constexpr float WIDTH = 380.f;
    constexpr float HEIGHT = 290.f;
    constexpr size_t ROWS_PER_PAGE = 4;
    constexpr size_t HIST_MAX_VISIBLE = 5;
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
    m_showAttempts = cfg::setting<bool>("show-attempts");
    m_showSession = cfg::setting<bool>("show-count-session");
    m_showTotal = cfg::setting<bool>("show-count-total");
    m_showProgs = cfg::setting<bool>("show-progs");
    m_progMin = static_cast<int>(cfg::setting<int64_t>("prog-min-runs"));
    m_progMax = static_cast<int>(cfg::setting<int64_t>("prog-max-runs"));

    this->setTitle("Notifier");

    auto tabs = this->addMenu(m_mainLayer);
    char const* names[5] = { "Runs", "Telegram", "Discord", "Extra", "History" };
    for (size_t i = 0; i < 5; i++) {
        m_tabButtons[i] = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create(names[i], 70, true, "bigFont.fnt", "GJ_button_04.png", 24.f, .5f),
            [this, i](auto) { this->showTab(i); }
        );
        m_tabButtons[i]->setPosition({ WIDTH / 2 + (static_cast<float>(i) - 2.f) * 70.f, HEIGHT - 46.f });
        tabs->addChild(m_tabButtons[i]);
    }

    auto saveBtn = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("Save", "goldFont.fnt", "GJ_button_01.png", .7f),
        [this](auto) {
            this->save();
            this->setStatus("All changes saved", { 120, 255, 120 });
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
    this->buildHistoryTab();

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
        m_tabs[i]->setPositionX(active ? 0.f : 10000.f);
        static_cast<ButtonSprite*>(m_tabButtons[i]->getNormalImage())
            ->updateBGImage(active ? "GJ_button_01.png" : "GJ_button_04.png");
    }
    if (tab == 4) {
        this->updatePlaytimeLabel();
        this->updateAttemptsLabel();
    }
}

void NotifierPopup::buildRunsTab() {
    auto tab = m_tabs[0];
    auto menu = this->addMenu(tab);
    float left = 30.f;

    auto enabled = CCMenuItemExt::createTogglerWithStandardSprites(.6f, [this](CCMenuItemToggler* t) {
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
            label->setColor({ 120, 255, 120 });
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

    struct Toggle { char const* label; bool NotifierPopup::* value; };
    Toggle toggles[] = {
        { "Show attempts", &NotifierPopup::m_showAttempts },
        { "Show run count: this session (x2)", &NotifierPopup::m_showSession },
        { "Show run count: all time (total x19)", &NotifierPopup::m_showTotal },
        { "Show progs (beaten in several runs)", &NotifierPopup::m_showProgs },
    };
    float y = HEIGHT - 108.f;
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

// ---------------- History tab ----------------

void NotifierPopup::buildHistoryTab() {
    auto tab = m_tabs[4];
    auto menu = this->addMenu(tab);
    float left = 30.f;

    m_playtimeLabel = this->addLabel(tab, "", { left, HEIGHT - 76.f }, .4f, { 0.f, .5f });
    this->updatePlaytimeLabel();

    m_attemptsLabel = this->addLabel(tab, "", { left, HEIGHT - 94.f }, .4f, { 0.f, .5f });
    this->updateAttemptsLabel();

    auto resetAttempts = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("Reset attempts", "bigFont.fnt", "GJ_button_06.png", .4f),
        [this](auto) {
            createQuickPopup(
                "Reset attempts",
                "Forget the saved attempts count for this level?",
                "Cancel", "Reset",
                [self = Ref(this)](FLAlertLayer*, bool ok) {
                    if (!ok) return;
                    cfg::setSavedAttempts(self->m_key, 0);
                    self->updateAttemptsLabel();
                    self->setStatus("Attempts reset", { 120, 255, 120 });
                }
            );
        }
    );
    resetAttempts->setPosition({ WIDTH - 70.f, HEIGHT - 94.f });
    menu->addChild(resetAttempts);

    // Add run row
    this->addLabel(tab, "Start", { left, HEIGHT - 122.f }, .35f);
    m_histStartInput = TextInput::create(50.f, "0");
    m_histStartInput->setCommonFilter(CommonFilter::Uint);
    m_histStartInput->setMaxCharCount(3);
    m_histStartInput->setScale(.75f);
    m_histStartInput->setString("0");
    m_histStartInput->setPosition({ left + 60.f, HEIGHT - 122.f });
    tab->addChild(m_histStartInput);

    this->addLabel(tab, "End", { left + 100.f, HEIGHT - 122.f }, .35f);
    m_histEndInput = TextInput::create(50.f, "100");
    m_histEndInput->setCommonFilter(CommonFilter::Uint);
    m_histEndInput->setMaxCharCount(3);
    m_histEndInput->setScale(.75f);
    m_histEndInput->setString("100");
    m_histEndInput->setPosition({ left + 140.f, HEIGHT - 122.f });
    tab->addChild(m_histEndInput);

    this->addLabel(tab, "x", { left + 178.f, HEIGHT - 122.f }, .35f);
    m_histCountInput = TextInput::create(40.f, "1");
    m_histCountInput->setCommonFilter(CommonFilter::Uint);
    m_histCountInput->setMaxCharCount(3);
    m_histCountInput->setScale(.75f);
    m_histCountInput->setString("1");
    m_histCountInput->setPosition({ left + 205.f, HEIGHT - 122.f });
    tab->addChild(m_histCountInput);

    auto addBtn = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("Add", "bigFont.fnt", "GJ_button_01.png", .5f),
        [this](auto) { this->promptAddRun(); }
    );
    addBtn->setPosition({ WIDTH - 50.f, HEIGHT - 122.f });
    menu->addChild(addBtn);

    m_historyListNode = CCNode::create();
    tab->addChild(m_historyListNode);

    this->rebuildHistoryList();
}

void NotifierPopup::updatePlaytimeLabel() {
    if (!m_playtimeLabel) return;
    double session = cfg::sessionPlaytime();
    double today   = cfg::todayPlaytime();
    double total   = cfg::totalPlaytime();
    m_playtimeLabel->setString(
        fmt::format(
            "Session {:.1f}h   Today {:.1f}h   Total {:.1f}h",
            session / 3600.0, today / 3600.0, total / 3600.0
        ).c_str()
    );
}

void NotifierPopup::updateAttemptsLabel() {
    if (!m_attemptsLabel) return;
    int saved = cfg::savedAttempts(m_key);
    m_attemptsLabel->setString(fmt::format("Saved attempts: {}", saved).c_str());
}

void NotifierPopup::rebuildHistoryList() {
    if (!m_historyListNode) return;
    m_historyListNode->removeAllChildren();
    auto menu = this->addMenu(m_historyListNode);

    auto entries = history::list(m_key);
    std::sort(entries.begin(), entries.end(), [](auto const& a, auto const& b) {
        if (a.first.start != b.first.start) return a.first.start < b.first.start;
        return a.first.end < b.first.end;
    });

    float y = HEIGHT - 152.f;
    size_t shown = 0;
    for (auto const& [run, count] : entries) {
        if (shown >= HIST_MAX_VISIBLE) break;
        auto text = fmt::format("{}-{}  x{}", run.start, run.end, count);
        this->addLabel(m_historyListNode, text, { 30.f, y }, .35f, { 0.f, .5f });

        auto delBtn = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create("X", "bigFont.fnt", "GJ_button_06.png", .4f),
            [this, run = run](auto) { this->promptRemoveRun(run); }
        );
        delBtn->setPosition({ WIDTH - 40.f, y });
        menu->addChild(delBtn);

        y -= 20.f;
        shown++;
    }

    if (entries.empty()) {
        this->addLabel(
            m_historyListNode, "No runs recorded yet.",
            { 30.f, HEIGHT - 152.f }, .5f, { 0.f, .5f }, "chatFont.fnt"
        )->setColor({ 200, 200, 200 });
    } else if (entries.size() > HIST_MAX_VISIBLE) {
        this->addLabel(
            m_historyListNode, fmt::format("... and {} more", entries.size() - HIST_MAX_VISIBLE),
            { 30.f, y }, .5f, { 0.f, .5f }, "chatFont.fnt"
        )->setColor({ 200, 200, 200 });
    }
}

void NotifierPopup::promptAddRun() {
    int start = parsePercent(m_histStartInput->getString());
    int end   = parsePercent(m_histEndInput->getString());
    int count = std::max(1, utils::numFromString<int>(m_histCountInput->getString()).unwrapOr(1));
    if (end <= start) {
        this->setStatus("End must be > Start", { 255, 110, 110 });
        return;
    }
    history::addRun(m_key, start, end, count);
    this->rebuildHistoryList();
    this->setStatus(fmt::format("Added {}-{} x{}", start, end, count), { 120, 255, 120 });
}

void NotifierPopup::promptRemoveRun(chain::Run run) {
    createQuickPopup(
        "Delete run",
        fmt::format("Remove all records of {}-{}?", run.start, run.end),
        "Cancel", "Delete",
        [this, run](FLAlertLayer*, bool ok) {
            if (!ok) return;
            history::removeRun(m_key, run.start, run.end);
            this->rebuildHistoryList();
            this->setStatus("Run removed", { 120, 255, 120 });
        }
    );
}

// ---------------- Common ----------------

void NotifierPopup::markDirty() {
    m_dirty = true;
    this->setStatus("Unsaved changes - press Save", { 255, 200, 80 });
}

void NotifierPopup::setStatus(std::string const& text, ccColor3B color) {
    if (!m_status) return;
    m_status->setString(text.c_str());
    m_status->setColor(color);
    float maxWidth = WIDTH - 40.f;
    m_status->setScale(.3f);
    if (m_status->getScaledContentSize().width > maxWidth) {
        m_status->setScale(.3f * maxWidth / m_status->getScaledContentSize().width);
    }
}

void NotifierPopup::save() {
    cfg::save(m_key, m_config);
    for (auto service : { Service::Telegram, Service::Discord }) {
        auto i = index(service);
        cfg::setToken(service, m_token[i]);
        cfg::setChatID(service, m_chat[i]);
        cfg::setServiceEnabled(service, m_on[i]);
    }

    auto mod = Mod::get();
    m_progMin = std::clamp(m_progMin, 2, 20);
    m_progMax = std::clamp(m_progMax, m_progMin, 20);
    mod->setSettingValue<std::string>("nickname", m_nickname);
    mod->setSettingValue<bool>("show-attempts", m_showAttempts);
    mod->setSettingValue<bool>("show-count-session", m_showSession);
    mod->setSettingValue<bool>("show-count-total", m_showTotal);
    mod->setSettingValue<bool>("show-progs", m_showProgs);
    mod->setSettingValue<int64_t>("prog-min-runs", m_progMin);
    mod->setSettingValue<int64_t>("prog-max-runs", m_progMax);
    m_dirty = false;
}

void NotifierPopup::onClose(CCObject* sender) {
    if (!m_dirty) {
        Popup::onClose(sender);
        return;
    }
    createQuickPopup(
        "Unsaved changes", "Save changes before closing?", "Discard", "Save",
        [self = Ref(this)](FLAlertLayer*, bool save) {
            if (save) self->save();
            self->m_dirty = false;
            self->Popup::onClose(nullptr);
        }
    );
}