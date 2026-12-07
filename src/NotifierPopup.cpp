#include "NotifierPopup.hpp"
#include "History.hpp"
#include "Message.hpp"
#include "Notify.hpp"
#include "Report.hpp"
#include "Stats.hpp"
#include "Today.hpp"

#include <Geode/binding/ButtonSprite.hpp>
#include <Geode/binding/CCMenuItemSpriteExtra.hpp>
#include <Geode/binding/CCMenuItemToggler.hpp>
#include <Geode/binding/PlayLayer.hpp>

#include <cctype>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/Scrollbar.hpp>

#include <tuple>

using namespace geode::prelude;
using cfg::Service;

namespace {
    constexpr float WIDTH = 460.f;
    constexpr float HEIGHT = 300.f;
    constexpr size_t PROG_ROWS = 5;      // rows per column
    constexpr size_t PROG_PER_PAGE = 10; // two columns
    constexpr char const* TOKEN_FILTER =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:._-";
    constexpr char const* TELEGRAM_CHAT_FILTER =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789@_-#, ;";
    constexpr char const* DISCORD_CHAT_FILTER = "0123456789, ;";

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

    // Asks what to do with the topic / channel of a removed rule. Closing the window cancels.
    class TopicActionPopup : public Popup {
    public:
        // action: 0 = remove the rule only, 1 = also close the topic, 2 = also delete it
        static TopicActionPopup* create(bool telegram, std::function<void(int)> onChoose) {
            auto ret = new TopicActionPopup();
            if (ret->init(telegram, std::move(onChoose))) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }

    protected:
        bool init(bool telegram, std::function<void(int)> onChoose) {
            if (!Popup::init(320.f, 190.f, "GJ_square02.png")) return false;
            this->setTitle("Remove rule");
            auto size = m_mainLayer->getContentSize();

            auto label = CCLabelBMFont::create(
                telegram ? "What to do with the topic of this rule?" : "What to do with the channel of this rule?",
                "chatFont.fnt"
            );
            label->setScale(.8f);
            label->setPosition({ size.width / 2, size.height - 52.f });
            m_mainLayer->addChild(label);

            auto menu = CCMenu::create();
            menu->setPosition({ 0.f, 0.f });
            m_mainLayer->addChild(menu);

            float y = size.height - 86.f;
            auto add = [&](char const* text, char const* bg, int action) {
                auto item = CCMenuItemExt::createSpriteExtra(
                    ButtonSprite::create(text, 210, true, "bigFont.fnt", bg, 28.f, .55f),
                    [this, onChoose, action](auto) {
                        onChoose(action);
                        this->onClose(nullptr);
                    }
                );
                item->setPosition({ size.width / 2, y });
                menu->addChild(item);
                y -= 34.f;
            };
            add("Remove rule only", "GJ_button_04.png", 0);
            if (telegram) add("Remove + close topic", "GJ_button_02.png", 1);
            add(telegram ? "Remove + delete topic" : "Remove + delete channel", "GJ_button_06.png", 2);
            return true;
        }
    };

    // Asks for a name (a topic / channel to create).
    class NamePopup : public Popup {
    public:
        static NamePopup* create(std::string name, std::function<void(std::string)> onCreate) {
            auto ret = new NamePopup();
            if (ret->init(std::move(name), std::move(onCreate))) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }

    protected:
        bool init(std::string name, std::function<void(std::string)> onCreate) {
            if (!Popup::init(320.f, 150.f, "GJ_square02.png")) return false;
            this->setTitle("Create a topic / channel");
            auto size = m_mainLayer->getContentSize();

            auto input = TextInput::create(250.f, "Name");
            input->setMaxCharCount(60);
            input->setString(name);
            input->setPosition({ size.width / 2, size.height - 64.f });
            m_mainLayer->addChild(input);

            auto menu = CCMenu::create();
            menu->setPosition({ 0.f, 0.f });
            m_mainLayer->addChild(menu);
            auto create = CCMenuItemExt::createSpriteExtra(
                ButtonSprite::create("Create", "goldFont.fnt", "GJ_button_01.png", .7f),
                [this, input, onCreate](auto) {
                    auto text = input->getString();
                    if (text.empty()) return;
                    onCreate(text);
                    this->onClose(nullptr);
                }
            );
            create->setPosition({ size.width / 2, 34.f });
            menu->addChild(create);
            return true;
        }
    };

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
    m_levelName = std::string(layer->m_level->m_levelName);
    m_thresholds = cfg::setting<std::string>("thresholds");
    m_todayMin = static_cast<int>(cfg::setting<int64_t>("today-min-length"));
    m_nickname = cfg::setting<std::string>("nickname");
    m_hashtag = cfg::hashtag(m_key);
    m_showAttempts = cfg::setting<bool>("show-attempts");
    m_showSession = cfg::setting<bool>("show-count-session");
    m_showTotal = cfg::setting<bool>("show-count-total");
    m_showProgs = cfg::setting<bool>("show-progs");
    m_showRecord = cfg::setting<bool>("show-record");
    m_summaryOn = cfg::setting<bool>("summary-enabled");
    m_summaryTime = cfg::setting<bool>("summary-attempts-time");
    m_summaryRecords = cfg::setting<bool>("summary-records");
    m_summaryDeaths = cfg::setting<bool>("summary-deaths");
    m_autoMinutes = static_cast<int>(cfg::setting<int64_t>("auto-send-minutes"));
    m_screenshotDelay = static_cast<int>(cfg::setting<int64_t>("screenshot-delay-ms"));
    m_bestPercent = layer->m_level->m_normalPercent.value();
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
    m_rules = routes::load(m_key);
    m_routingOn = routes::enabled();
    m_routingBase = cfg::setting<bool>("routing-base");
    m_fallbackTelegram = cfg::setting<std::string>("route-fallback-telegram");
    m_fallbackDiscord = cfg::setting<std::string>("route-fallback-discord");
    m_fallbackMin = static_cast<int>(cfg::setting<int64_t>("route-fallback-min"));

    this->setTitle("Notifier");

    // tab buttons
    auto tabs = this->addMenu(m_mainLayer);
    char const* names[4] = { "Settings", "Services", "Progs", "Routes" };
    for (size_t i = 0; i < 4; i++) {
        m_tabButtons[i] = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create(names[i], 90, true, "bigFont.fnt", "GJ_button_04.png", 26.f, .55f),
            [this, i](auto) { this->showTab(i); }
        );
        m_tabButtons[i]->setPosition({ WIDTH / 2 + (static_cast<float>(i) - 1.5f) * 104.f, HEIGHT - 46.f });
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

    this->buildSettingsTab();
    this->buildServicesTab();
    this->buildProgsTab();
    this->buildRoutesTab();

    // open the Services tab first if nothing is set up yet
    bool anyReady = cfg::serviceReady(Service::Telegram) || cfg::serviceReady(Service::Discord);
    this->showTab(anyReady ? 0 : 1);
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

void NotifierPopup::buildSettingsTab() {
    auto tab = m_tabs[0];

    constexpr float SCROLL_W = WIDTH - 52.f;
    constexpr float SCROLL_H = HEIGHT - 128.f;
    constexpr float W = SCROLL_W - 16.f; // room for the scrollbar

    m_scroll = ScrollLayer::create(CCSize{ SCROLL_W, SCROLL_H });
    m_scroll->setPosition({ 26.f + SCROLL_W / 2.f, 60.f + SCROLL_H / 2.f }); // anchored at the center
    tab->addChild(m_scroll);

    std::vector<CCNode*> rows;

    auto newRow = [&](float height) {
        auto row = CCNode::create();
        row->setAnchorPoint({ 0.f, 0.f });
        row->setContentSize({ W, height });
        rows.push_back(row);
        return row;
    };
    auto rowMenu = [&](CCNode* row) {
        auto menu = CCMenu::create();
        menu->ignoreAnchorPointForPosition(true);
        menu->setPosition({ 0.f, 0.f });
        menu->setContentSize(row->getContentSize());
        row->addChild(menu);
        return menu;
    };
    auto section = [&](char const* title) {
        auto row = newRow(30.f);
        this->addLabel(row, title, { 4.f, 14.f }, .55f)->setColor({ 255, 200, 80 });
        auto line = CCLayerColor::create({ 255, 255, 255, 60 }, W, 1.f);
        line->setPosition({ 0.f, 2.f });
        row->addChild(line);
    };
    auto note = [&](std::string const& text) {
        auto row = newRow(15.f);
        this->addLabel(row, text, { 6.f, 7.f }, .5f, { 0.f, .5f }, "chatFont.fnt")->setColor({ 200, 200, 200 });
    };
    auto toggle = [&](std::string const& label, bool value, std::function<void(bool)> set) {
        auto row = newRow(23.f);
        auto menu = rowMenu(row);
        auto button = CCMenuItemExt::createTogglerWithStandardSprites(.55f, [set](CCMenuItemToggler* t) {
            set(!t->isToggled()); // the callback fires before the toggler flips
        });
        button->toggle(value);
        button->setPosition({ 14.f, 11.5f });
        menu->addChild(button);
        this->addLabel(row, label, { 32.f, 11.5f }, .38f);
    };
    // label on the left, one or two inputs on the right
    auto inputRow = [&](std::string const& label, std::vector<TextInput*> inputs, float firstX, float gap) {
        auto row = newRow(27.f);
        this->addLabel(row, label, { 6.f, 13.5f }, .4f);
        float x = firstX;
        for (auto input : inputs) {
            input->setPosition({ x, 13.5f });
            row->addChild(input);
            x += gap;
        }
    };
    auto button = [&](char const* text, char const* font, char const* bg, float scale, std::function<void()> action) {
        auto row = newRow(32.f);
        auto menu = rowMenu(row);
        auto item = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create(text, font, bg, scale), [action](auto) { action(); }
        );
        item->setPosition({ W / 2, 16.f });
        menu->addChild(item);
    };
    auto textInput = [&](std::string const& value, float width, char const* placeholder, size_t maxChars,
                         std::function<void(std::string const&)> set) {
        auto input = TextInput::create(width, placeholder);
        input->setMaxCharCount(maxChars);
        input->setScale(.8f);
        input->setString(value);
        input->setCallback([set](std::string const& text) { set(text); });
        return input;
    };
    auto numeric = [&](int value, int maxChars, float width, std::function<void(int)> set) {
        return numberInput(value, maxChars, width, [set](int v) { set(v); });
    };

    // ---------------- Runs ----------------
    section("Runs (this level)");
    toggle("Enabled for this level", m_config.enabled, [this](bool on) {
        if (m_config.enabled == on) return;
        m_config.enabled = on;
        this->markDirty();
    });
    toggle("Mode: min run length (off = start positions)", m_config.runMode, [this](bool on) {
        if (m_config.runMode == on) return;
        m_config.runMode = on;
        this->markDirty();
    });
    inputRow("Minimum run length (%)", {
        percentInput(m_config.minRun, [this](int value) {
            if (m_config.minRun == value) return;
            m_config.minRun = value;
            this->markDirty();
        })
    }, W - 40.f, 0.f);
    note("Used when the mode is on. 4% -> 54% counts as a 50% run. 0% = every run.");

    {
        auto row = newRow(22.f);
        this->addLabel(row, "Start positions (used when the mode is off)", { 4.f, 11.f }, .38f)
            ->setColor({ 255, 255, 255 });
    }
    {
        auto row = newRow(18.f);
        this->addLabel(row, "Start", { 14.f, 9.f }, .33f)->setColor({ 255, 200, 80 });
        this->addLabel(row, "Notify", { W - 105.f, 9.f }, .33f, { .5f, .5f })->setColor({ 255, 200, 80 });
        this->addLabel(row, "Min end %", { W - 45.f, 9.f }, .33f, { .5f, .5f })->setColor({ 255, 200, 80 });
    }
    for (size_t r = 0; r < m_startPos.percents.size() + 1; r++) {
        auto row = newRow(25.f);
        auto menu = rowMenu(row);
        std::string name = r == 0
            ? "From 0%"
            : fmt::format("SP {} ({}%)", r, cfg::formatPercent(m_startPos.percents[r - 1]));
        auto label = this->addLabel(row, name, { 14.f, 12.5f }, .38f);
        if (r == m_startPos.activeRow) label->setColor({ 120, 255, 120 }); // the start position you play from

        auto on = CCMenuItemExt::createTogglerWithStandardSprites(.5f, [this, r](CCMenuItemToggler* t) {
            m_config.rowOn[r] = !t->isToggled();
            this->markDirty();
        });
        on->toggle(m_config.rowOn[r]);
        on->setPosition({ W - 105.f, 12.5f });
        menu->addChild(on);

        auto min = percentInput(m_config.rowMin[r], [this, r](int value) {
            if (m_config.rowMin[r] == value) return;
            m_config.rowMin[r] = value;
            this->markDirty();
        });
        min->setPosition({ W - 45.f, 12.5f });
        row->addChild(min);
    }
    if (m_startPos.percents.empty()) note("No start positions in this level - only runs from 0% count.");

    button("Reset runs of this level", "bigFont.fnt", "GJ_button_06.png", .5f, [this]() {
        createQuickPopup(
            "Reset runs", "Forget all recorded runs and counters (x2, x19) of this level?",
            "Cancel", "Reset",
            [self = Ref(this)](FLAlertLayer*, bool reset) {
                if (!reset) return;
                history::reset(self->m_key);
                self->m_progs.clear();
                self->m_progsChanged = false;
                self->rebuildProgsLater();
                self->setStatus("Runs of this level were reset", { 120, 255, 120 });
            }
        );
    });

    // ---------------- Messages ----------------
    section("Messages");
    inputRow("Nickname", {
        textInput(m_nickname, 190.f, "empty = GD username", 32, [this](std::string const& text) {
            if (m_nickname == text) return;
            m_nickname = text;
            this->markDirty();
        })
    }, W - 105.f, 0.f);
    inputRow("Hashtag (this level)", {
        textInput(m_hashtag, 190.f, "#hashtag (empty = none)", 40, [this](std::string const& text) {
            if (m_hashtag == text) return;
            m_hashtag = text;
            this->markDirty();
        })
    }, W - 105.f, 0.f);
    struct Flag { char const* label; bool NotifierPopup::* value; };
    for (auto flag : {
        Flag{ "Show attempts", &NotifierPopup::m_showAttempts },
        Flag{ "Show run count: this session (x2)", &NotifierPopup::m_showSession },
        Flag{ "Show run count: all time (total x19)", &NotifierPopup::m_showTotal },
        Flag{ "Show progs (beaten in several runs)", &NotifierPopup::m_showProgs },
        Flag{ "Show \"New best\" (run from 0%)", &NotifierPopup::m_showRecord },
    }) {
        auto value = flag.value;
        toggle(flag.label, this->*value, [this, value](bool on) {
            if (this->*value == on) return;
            this->*value = on;
            this->markDirty();
        });
    }
    inputRow("Prog: beaten in N runs, from / to", {
        numeric(m_progMin, 2, 40.f, [this](int v) {
            if (m_progMin == v) return;
            m_progMin = v;
            this->markDirty();
        }),
        numeric(m_progMax, 2, 40.f, [this](int v) {
            if (m_progMax == v) return;
            m_progMax = v;
            this->markDirty();
        }),
    }, W - 90.f, 45.f);
    note("Allowed range 2-20. A level beaten in more runs gets the normal message.");

    // ---------------- Summary ----------------
    section("Summary after beating a level");
    for (auto flag : {
        Flag{ "Send a summary message after the win", &NotifierPopup::m_summaryOn },
        Flag{ "Attempts and time", &NotifierPopup::m_summaryTime },
        Flag{ "Best from 0%", &NotifierPopup::m_summaryRecords },
        Flag{ "Where you died most often", &NotifierPopup::m_summaryDeaths },
    }) {
        auto value = flag.value;
        toggle(flag.label, this->*value, [this, value](bool on) {
            if (this->*value == on) return;
            this->*value = on;
            this->markDirty();
        });
    }

    // ---------------- Stats ----------------
    section("Attempts and playtime (this level)");
    inputRow("Old attempts (added)", {
        numeric(m_bonusAttempts, 9, 100.f, [this](int v) {
            if (m_bonusAttempts == v) return;
            m_bonusAttempts = v;
            this->markDirty();
        })
    }, W - 60.f, 0.f);
    inputRow("Old playtime (h / min)", {
        numeric(m_bonusHours, 5, 70.f, [this](int v) {
            if (m_bonusHours == v) return;
            m_bonusHours = v;
            this->markDirty();
        }),
        numeric(m_bonusMinutes, 3, 50.f, [this](int v) {
            if (m_bonusMinutes == v) return;
            m_bonusMinutes = v;
            this->markDirty();
        }),
    }, W - 88.f, 55.f);
    for (auto flag : {
        Flag{ "Show playtime", &NotifierPopup::m_showPlaytime },
        Flag{ "Show \"today\" values", &NotifierPopup::m_showToday },
        Flag{ "Show session time", &NotifierPopup::m_showSessionTime },
        Flag{ "Session: from level entry (off: game start)", &NotifierPopup::m_sessionPerLevel },
    }) {
        auto value = flag.value;
        toggle(flag.label, this->*value, [this, value](bool on) {
            if (this->*value == on) return;
            this->*value = on;
            this->markDirty();
        });
    }
    {
        auto row = newRow(15.f);
        m_infoAttempts = this->addLabel(row, "", { 6.f, 7.f }, .55f, { 0.f, .5f }, "chatFont.fnt");
        m_infoAttempts->setColor({ 200, 200, 200 });
    }
    {
        auto row = newRow(15.f);
        m_infoPlaytime = this->addLabel(row, "", { 6.f, 7.f }, .55f, { 0.f, .5f }, "chatFont.fnt");
        m_infoPlaytime->setColor({ 200, 200, 200 });
    }
    this->refreshInfo();

    // ---------------- Today ----------------
    section("Runs of this session");
    inputRow("Minimum run length (%)", {
        percentInput(m_todayMin, [this](int value) {
            if (m_todayMin == value) return;
            m_todayMin = value;
            this->markDirty();
        })
    }, W - 40.f, 0.f);
    note("Shorter runs are left out of the list (10-82 is 72% long).");
    {
        auto input = TextInput::create(180.f, "25, 50, 75 (empty = off)");
        input->setFilter("0123456789, ");
        input->setMaxCharCount(40);
        input->setScale(.8f);
        input->setString(m_thresholds);
        input->setCallback([this](std::string const& text) {
            if (m_thresholds == text) return;
            m_thresholds = text;
            this->markDirty();
        });
        inputRow("Counters: 25%+ xN", { input }, W - 100.f, 0.f);
    }
    note("Reaching a percent from 0% adds e.g. \"25%+ x3\" to the message.");
    button("Send today's runs", "goldFont.fnt", "GJ_button_01.png", .7f, [this]() { this->sendToday(); });
    note("Sends this level's runs since launch (no screenshot).");
    inputRow("Auto-send every N minutes (0 = off)", {
        numeric(m_autoMinutes, 4, 54.f, [this](int v) {
            if (m_autoMinutes == v) return;
            m_autoMinutes = v;
            this->markDirty();
        })
    }, W - 45.f, 0.f);
    note("Only when there are new runs since the last auto-send.");

    // ---------------- Beaten in N runs ----------------
    section("How the level was beaten");
    button("Beaten in how many runs?", "goldFont.fnt", "GJ_button_01.png", .7f, [this]() { this->showBeat(); });
    note("Shows the chain of runs and lets you send it (no screenshot).");

    // ---------------- Screenshots ----------------
    section("Screenshots");
    inputRow("Delay before a screenshot (ms, 0 = off)", {
        numeric(m_screenshotDelay, 4, 54.f, [this](int v) {
            if (m_screenshotDelay == v) return;
            m_screenshotDelay = v;
            this->markDirty();
        })
    }, W - 45.f, 0.f);
    note("Lets other mods (hitboxes on death) draw first. ~100 is a good start.");

    // ---------------- Preview ----------------
    section("Preview");
    button("Show preview of the messages", "bigFont.fnt", "GJ_button_02.png", .5f, [this]() { this->showPreview(); });
    note("Uses the saved settings: unsaved changes are saved first.");

    // ---------------- layout ----------------
    float total = 8.f;
    for (auto row : rows) total += row->getContentSize().height;
    total = std::max(total, SCROLL_H);

    m_scroll->m_contentLayer->setContentSize({ SCROLL_W, total });
    float y = total - 4.f;
    for (auto row : rows) {
        y -= row->getContentSize().height;
        row->setPosition({ 4.f, y });
        m_scroll->m_contentLayer->addChild(row);
    }
    m_scroll->scrollToTop();
    // hides the rows outside the visible area, so their inputs cannot catch touches
    m_scroll->m_contentLayer->setPosition(m_scroll->m_contentLayer->getPosition());

    auto bar = Scrollbar::create(m_scroll);
    bar->ignoreAnchorPointForPosition(false);
    bar->setAnchorPoint({ .5f, .5f });
    bar->setPosition({ 26.f + SCROLL_W + 6.f, 60.f + SCROLL_H / 2.f });
    tab->addChild(bar);
}

void NotifierPopup::buildServicesTab() {
    auto tab = m_tabs[1];
    auto menu = this->addMenu(tab);

    for (auto service : { Service::Telegram, Service::Discord }) {
        auto i = index(service);
        bool telegram = service == Service::Telegram;
        float cx = telegram ? WIDTH * .25f + 2.f : WIDTH * .75f - 2.f;
        float left = cx - 100.f;

        auto enabled = CCMenuItemExt::createTogglerWithStandardSprites(.6f, [this, i](CCMenuItemToggler* t) {
            m_on[i] = !t->isToggled();
            this->markDirty();
        });
        enabled->toggle(m_on[i]);
        enabled->setPosition({ left + 10.f, HEIGHT - 78.f });
        menu->addChild(enabled);
        this->addLabel(tab, fmt::format("Send to {}", serviceTitle(service)), { left + 30.f, HEIGHT - 78.f }, .45f)
            ->setColor({ 255, 200, 80 });

        this->addLabel(tab, "Bot token", { left, HEIGHT - 104.f }, .4f);
        auto tokenInput = TextInput::create(250.f, "Bot token (always hidden)");
        tokenInput->setFilter(TOKEN_FILTER);
        tokenInput->setPasswordMode(true);
        tokenInput->setScale(.8f);
        tokenInput->setString(m_token[i]);
        tokenInput->setPosition({ cx, HEIGHT - 124.f });
        tokenInput->setCallback([this, i](std::string const& text) {
            if (m_token[i] == text) return;
            m_token[i] = text;
            this->markDirty();
        });
        tab->addChild(tokenInput);
        m_tokenInput[i] = tokenInput;

        this->addLabel(tab, telegram ? "Channels (several: comma)" : "Channel IDs (several: comma)", { left, HEIGHT - 150.f }, .4f);
        auto chatInput = TextInput::create(250.f, telegram ? "@one, @two, -100..." : "id1, id2");
        chatInput->setFilter(telegram ? TELEGRAM_CHAT_FILTER : DISCORD_CHAT_FILTER);
        chatInput->setScale(.8f);
        chatInput->setString(m_chat[i]);
        chatInput->setPosition({ cx, HEIGHT - 170.f });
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
        clear->setPosition({ cx - 52.f, HEIGHT - 202.f });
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
        test->setPosition({ cx + 52.f, HEIGHT - 202.f });
        menu->addChild(test);

        std::array<char const*, 2> help = telegram
            ? std::array<char const*, 2>{
                "BotFather -> token. Add the bot to",
                "the channel as admin, paste both.",
            }
            : std::array<char const*, 2>{
                "Dev Portal -> bot token. Invite it with",
                "Send Messages + Attach Files.",
            };
        for (size_t line = 0; line < help.size(); line++) {
            this->addLabel(
                tab, help[line], { left, HEIGHT - 228.f - static_cast<float>(line) * 12.f }, .5f,
                { 0.f, .5f }, "chatFont.fnt"
            )->setColor({ 200, 200, 200 });
        }
    }
}

void NotifierPopup::showBeat() {
    auto info = report::beatInfo(m_key);
    std::string title = info.beaten ? "Beaten in " + std::to_string(info.count) + (info.count == 1 ? " run" : " runs") : "Not beaten yet";
    if (!info.beaten) {
        FLAlertLayer::create(nullptr, title.c_str(), info.text, "OK", nullptr, 400.f)->show();
        return;
    }
    createQuickPopup(
        title.c_str(), info.runs, "Close", "Send",
        [self = Ref(this)](auto, bool send) {
            if (send) self->sendBeat();
        }
    );
}

void NotifierPopup::sendBeat() {
    this->setStatus("Sending...", { 255, 255, 255 });
    report::sendBeat(m_key, m_levelName, m_realAttempts, [self = Ref(this)](bool ok, std::string error) {
        if (ok) self->setStatus("Sent!", { 120, 255, 120 });
        else self->setStatus(error, { 255, 110, 110 });
    });
}

void NotifierPopup::exportRules() {
    if (m_rules.empty()) {
        this->setStatus("No rules to export", { 255, 200, 80 });
        return;
    }
    auto text = routes::exportText(m_rules);
    bool copied = utils::clipboard::write(text);
    auto path = Mod::get()->getSaveDir() / "routes-export.txt";
    bool saved = utils::file::writeString(path, text).isOk();
    if (copied && saved) this->setStatus("Rules copied to the clipboard and saved to routes-export.txt", { 120, 255, 120 });
    else if (copied) this->setStatus("Rules copied to the clipboard", { 120, 255, 120 });
    else if (saved) this->setStatus("Saved to routes-export.txt in the mod's save folder", { 120, 255, 120 });
    else this->setStatus("Could not export the rules", { 255, 110, 110 });
}

void NotifierPopup::importRules() {
    auto rules = routes::parse(utils::clipboard::read());
    if (rules.empty()) {
        auto file = utils::file::readString(Mod::get()->getSaveDir() / "routes-import.txt");
        if (file.isOk()) rules = routes::parse(file.unwrap());
    }
    if (rules.empty()) {
        this->setStatus("No rules in the clipboard (or routes-import.txt)", { 255, 110, 110 });
        return;
    }
    auto apply = [self = Ref(this), rules]() {
        self->m_rules = rules;
        self->markDirty();
        self->rebuildRoutesLater();
        self->setStatus(fmt::format("Imported {} rules (press Save)", rules.size()), { 120, 255, 120 });
    };
    if (m_rules.empty()) {
        apply();
        return;
    }
    createQuickPopup(
        "Import rules",
        fmt::format("Replace the {} rules of this level with the {} imported ones?", m_rules.size(), rules.size()),
        "Cancel", "Replace",
        [apply](FLAlertLayer*, bool yes) {
            if (yes) apply();
        }
    );
}

void NotifierPopup::removeRule(size_t index) {
    if (index >= m_rules.size()) return;
    auto rule = m_rules[index];

    // only a topic / channel that nothing else uses may be closed or deleted
    bool manageable = false;
    if (!rule.target.empty()) {
        auto service = rule.telegram ? Service::Telegram : Service::Discord;
        bool topic = rule.telegram && rule.target.find('#') != std::string::npos
            && rule.target.back() != '#' && rule.target.substr(rule.target.find('#') + 1) != "1";
        manageable = rule.telegram ? topic : true;

        auto sameTarget = [&](std::string const& other) { return other == rule.target; };
        for (auto const& chat : cfg::splitChats(m_chat[this->index(service)])) {
            if (sameTarget(chat)) manageable = false; // the main chat of the Services tab
        }
        if (sameTarget(rule.telegram ? m_fallbackTelegram : m_fallbackDiscord)) manageable = false;
        for (size_t i = 0; i < m_rules.size(); i++) {
            if (i != index && m_rules[i].telegram == rule.telegram && m_rules[i].target == rule.target) manageable = false;
        }
    }

    auto remove = [this, index]() {
        if (index >= m_rules.size()) return;
        m_rules.erase(m_rules.begin() + static_cast<std::ptrdiff_t>(index));
        this->markDirty();
        this->rebuildRoutesLater();
    };
    if (!manageable) {
        remove();
        return;
    }
    if (auto popup = TopicActionPopup::create(rule.telegram, [this, rule, remove](int action) {
        remove();
        if (action != 0) this->runTopicAction(rule, action);
    })) popup->show();
}

void NotifierPopup::createTopicFor(size_t index) {
    if (index >= m_rules.size()) return;
    auto rule = m_rules[index];
    auto service = rule.telegram ? Service::Telegram : Service::Discord;

    // the chat to create it in: the one already written in the target, else the main chat
    std::string reference = rule.target;
    if (rule.telegram) {
        auto hash = reference.find('#');
        if (hash != std::string::npos) reference.resize(hash);
    }
    if (reference.empty()) {
        auto chats = cfg::splitChats(m_chat[this->index(service)]);
        if (!chats.empty()) reference = chats.front();
    }
    if (reference.empty()) {
        this->setStatus("Set the main chat / channel on the Services tab first", { 255, 110, 110 });
        return;
    }
    if (m_token[this->index(service)] != cfg::token(service)) {
        this->setStatus("Press Save first (the new token is not saved yet)", { 255, 200, 80 });
        return;
    }

    // suggested name: "25%+ с нуля", "Ран 33%+", "Новые бесты" (Discord: "25-с-нуля", "ран-33", "новые-бесты")
    bool dc = !rule.telegram;
    bool open = rule.max >= 100;
    std::string range = dc
        ? (open ? fmt::format("{}", rule.min) : fmt::format("{}-{}", rule.min, rule.max))
        : (open ? fmt::format("{}%+", rule.min) : fmt::format("{}-{}%", rule.min, rule.max));
    std::string name;
    if (rule.kind == routes::Record) name = dc ? "новые-бесты" : "Новые бесты";
    else if (rule.kind == routes::Beat) name = dc ? "прохождения" : "Прохождения";
    else if (rule.kind == routes::Prog) name = dc ? "проги" : "Проги";
    else if (rule.byLength && rule.origin != routes::FromZero) name = dc ? "ран-" + range : "Ран " + range;
    else if (rule.origin == routes::FromZero) name = range + (dc ? "-с-нуля" : " с нуля");
    else if (rule.origin == routes::NotFromZero) name = range + (dc ? "-не-с-нуля" : " не с нуля");
    else name = range;
    if (auto popup = NamePopup::create(name, [this, index, service, reference](std::string text) {
        this->setStatus("Creating...", { 255, 255, 255 });
        notify::createTopic(service, reference, text, [self = Ref(this), index](bool ok, std::string result) {
            if (!ok) {
                self->setStatus(result, { 255, 110, 110 });
                return;
            }
            if (index < self->m_rules.size()) {
                self->m_rules[index].target = result;
                self->markDirty();
                self->rebuildRoutesLater();
            }
            self->setStatus("Created: " + result + " (press Save)", { 120, 255, 120 });
        });
    })) popup->show();
}

void NotifierPopup::runTopicAction(routes::Rule const& rule, int action) {
    auto target = notify::Target{ rule.telegram ? Service::Telegram : Service::Discord, rule.target };
    auto doIt = [self = Ref(this), target, action]() {
        self->setStatus(action == 1 ? "Closing the topic..." : "Deleting...", { 255, 255, 255 });
        notify::manageTopic(
            target, action == 1 ? notify::TopicAction::Close : notify::TopicAction::Delete,
            [self](bool ok, std::string error) {
                if (ok) self->setStatus("Done", { 120, 255, 120 });
                else self->setStatus(error, { 255, 110, 110 });
            }
        );
    };
    if (action == 1) {
        doIt();
        return;
    }
    createQuickPopup(
        "Delete forever?",
        "The topic / channel is deleted <cr>with all its messages</c>. This cannot be undone.\n"
        "The bot needs the right to manage topics / channels.",
        "Cancel", "Delete",
        [doIt](FLAlertLayer*, bool yes) {
            if (yes) doIt();
        }
    );
}

void NotifierPopup::rebuildRoutesLater() {
    // rebuilt on the next frame: a pressed button must not be freed while it is still running
    this->runAction(CCSequence::create(
        CCDelayTime::create(0.f),
        CallFuncExt::create([this]() { this->buildRouteRows(); }),
        nullptr
    ));
}

void NotifierPopup::buildRoutesTab() {
    m_routeHolder = CCNode::create();
    m_tabs[3]->addChild(m_routeHolder);
    this->buildRouteRows();
}

void NotifierPopup::buildRouteRows() {
    m_routeHolder->removeAllChildren();

    constexpr float SCROLL_W = WIDTH - 52.f;
    constexpr float SCROLL_H = HEIGHT - 128.f;
    constexpr float W = SCROLL_W - 16.f;

    auto scroll = ScrollLayer::create(CCSize{ SCROLL_W, SCROLL_H });
    scroll->setPosition({ 26.f + SCROLL_W / 2.f, 60.f + SCROLL_H / 2.f }); // anchored at the center
    m_routeHolder->addChild(scroll);

    std::vector<CCNode*> rows;
    auto newRow = [&](float height) {
        auto row = CCNode::create();
        row->setAnchorPoint({ 0.f, 0.f });
        row->setContentSize({ W, height });
        rows.push_back(row);
        return row;
    };
    auto rowMenu = [&](CCNode* row) {
        auto menu = CCMenu::create();
        menu->ignoreAnchorPointForPosition(true);
        menu->setPosition({ 0.f, 0.f });
        menu->setContentSize(row->getContentSize());
        row->addChild(menu);
        return menu;
    };
    auto section = [&](std::string const& title, ccColor3B color) {
        auto row = newRow(30.f);
        this->addLabel(row, title, { 4.f, 14.f }, .55f)->setColor(color);
        auto line = CCLayerColor::create({ 255, 255, 255, 60 }, W, 1.f);
        line->setPosition({ 0.f, 2.f });
        row->addChild(line);
    };
    auto note = [&](std::string const& text) {
        auto row = newRow(15.f);
        this->addLabel(row, text, { 6.f, 7.f }, .5f, { 0.f, .5f }, "chatFont.fnt")->setColor({ 200, 200, 200 });
    };
    auto toggler = [&](CCMenu* menu, float x, float y, float scale, bool value, std::function<void(bool)> set) {
        auto button = CCMenuItemExt::createTogglerWithStandardSprites(scale, [set](CCMenuItemToggler* t) {
            set(!t->isToggled()); // the callback fires before the toggler flips
        });
        button->toggle(value);
        button->setPosition({ x, y });
        menu->addChild(button);
    };
    auto field = [&](std::string const& value, float width, char const* placeholder, size_t maxChars,
                     std::string const& filter, std::function<void(std::string const&)> set) {
        auto input = TextInput::create(width, placeholder);
        input->setMaxCharCount(maxChars);
        input->setFilter(filter);
        input->setScale(.8f);
        input->setString(value);
        input->setCallback([set](std::string const& text) { set(text); });
        return input;
    };
    auto smallButton = [&](CCMenu* menu, std::string const& text, int width, float x, float y,
                           std::function<void(ButtonSprite*)> action) {
        auto item = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create(text.c_str(), width, true, "bigFont.fnt", "GJ_button_04.png", 22.f, .42f),
            [action](CCMenuItemSpriteExtra* self) { action(static_cast<ButtonSprite*>(self->getNormalImage())); }
        );
        item->setPosition({ x, y });
        menu->addChild(item);
        return item;
    };

    // ---------------- header ----------------
    section("BETA", { 255, 200, 80 });
    note("Routing is still being tested and may change. Keep it off if unsure.");
    {
        auto row = newRow(23.f);
        auto menu = rowMenu(row);
        toggler(menu, 14.f, 11.5f, .55f, m_routingOn, [this](bool on) {
            if (m_routingOn == on) return;
            m_routingOn = on;
            this->markDirty();
            if (on) {
                FLAlertLayer::create(
                    "Experimental",
                    "Routing is a <cy>beta feature</c>.\n"
                    "While it is on, the run filters of the Settings tab are ignored and only the rules of "
                    "this tab decide where runs go. Switch on \"Also send by the Settings rules\" to keep "
                    "the main chats working as before as well.",
                    "OK"
                )->show();
            }
        });
        this->addLabel(row, "Send runs by the rules below", { 32.f, 11.5f }, .38f);
    }
    {
        auto row = newRow(23.f);
        auto menu = rowMenu(row);
        toggler(menu, 14.f, 11.5f, .55f, m_routingBase, [this](bool on) {
            if (m_routingBase == on) return;
            m_routingBase = on;
            this->markDirty();
        });
        this->addLabel(row, "Also send by the Settings rules (main chats)", { 32.f, 11.5f }, .38f);
    }
    note("Runs that pass the Settings-tab filters also go to the main chat / channel (never twice).");
    note("Telegram: @channel, chatId or chatId#topicId (forum topic). Discord: a channel id.");

    // ---------------- fallback ----------------
    section("Runs that match no rule", { 255, 200, 80 });
    {
        auto row = newRow(27.f);
        this->addLabel(row, "Telegram target", { 6.f, 13.5f }, .4f);
        auto input = field(m_fallbackTelegram, 190.f, "empty = main chat", 40, TELEGRAM_CHAT_FILTER, [this](std::string const& t) {
            m_fallbackTelegram = t;
            this->markDirty();
        });
        input->setPosition({ 270.f, 13.5f });
        row->addChild(input);
    }
    {
        auto row = newRow(27.f);
        this->addLabel(row, "Discord channel", { 6.f, 13.5f }, .4f);
        auto input = field(m_fallbackDiscord, 190.f, "empty = main channel", 40, "0123456789", [this](std::string const& t) {
            m_fallbackDiscord = t;
            this->markDirty();
        });
        input->setPosition({ 270.f, 13.5f });
        row->addChild(input);
    }
    {
        auto row = newRow(27.f);
        this->addLabel(row, "Minimum run length (%)", { 6.f, 13.5f }, .4f);
        auto input = numberInput(m_fallbackMin, 3, 54.f, [this](int v) {
            if (m_fallbackMin == v) return;
            m_fallbackMin = v;
            this->markDirty();
        });
        input->setPosition({ W - 60.f, 13.5f });
        row->addChild(input);
    }

    // ---------------- rules ----------------
    section("Rules of this level", { 255, 200, 80 });
    note("end = the percent the run ended at, len = how many percent the run covered.");
    note("The first matching rule wins. \"+next\" keeps checking the rules below it too.");
    note("New: the bot creates a topic / channel and fills in the target. X removes the rule.");
    note("The box on the left switches a rule off for a while (its #N turns gray).");
    {
        auto row = newRow(34.f);
        auto menu = rowMenu(row);
        auto add = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create("Add rule", "goldFont.fnt", "GJ_button_01.png", .6f),
            [this](auto) {
                routes::Rule rule;
                if (!m_rules.empty()) {
                    rule = m_rules.back();
                    rule.target.clear();
                }
                m_rules.push_back(rule);
                this->markDirty();
                this->rebuildRoutesLater();
            }
        );
        add->setPosition({ W / 2 - 80.f, 17.f });
        menu->addChild(add);
        auto exp = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create("Export", "goldFont.fnt", "GJ_button_02.png", .5f),
            [this](auto) { this->exportRules(); }
        );
        exp->setPosition({ W / 2 + 25.f, 17.f });
        menu->addChild(exp);
        auto imp = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create("Import", "goldFont.fnt", "GJ_button_02.png", .5f),
            [this](auto) { this->importRules(); }
        );
        imp->setPosition({ W / 2 + 100.f, 17.f });
        menu->addChild(imp);
    }
    note("Export copies the rules of this level to the clipboard (and saves routes-export.txt).");
    note("Import takes them from the clipboard (or routes-import.txt) and replaces the rules.");

    static char const* const kindNames[] = { "Any run", "Death", "Win", "Prog", "New best" };
    static char const* const originNames[] = { "Any start", "From 0%", "Not from 0%" };

    for (size_t i = 0; i < m_rules.size(); i++) {
        // line A: on / service / target / delete
        {
            auto row = newRow(27.f);
            auto menu = rowMenu(row);
            auto number = this->addLabel(row, fmt::format("#{}", i + 1), { 30.f, 13.5f }, .4f);
            number->setColor(m_rules[i].on ? ccColor3B{ 255, 200, 80 } : ccColor3B{ 120, 120, 120 });
            toggler(menu, 14.f, 13.5f, .5f, m_rules[i].on, [this, i, number](bool on) {
                if (i >= m_rules.size()) return;
                m_rules[i].on = on;
                number->setColor(on ? ccColor3B{ 255, 200, 80 } : ccColor3B{ 120, 120, 120 });
                this->markDirty();
            });
            smallButton(menu, m_rules[i].telegram ? "Telegram" : "Discord", 70, 90.f, 13.5f, [this, i](ButtonSprite* sprite) {
                if (i >= m_rules.size()) return;
                m_rules[i].telegram = !m_rules[i].telegram;
                sprite->setString(m_rules[i].telegram ? "Telegram" : "Discord");
                this->markDirty();
            });
            auto input = field(m_rules[i].target, 170.f, "chatId#topicId / @channel", 40, TELEGRAM_CHAT_FILTER, [this, i](std::string const& t) {
                if (i >= m_rules.size()) return;
                m_rules[i].target = t;
                this->markDirty();
            });
            input->setPosition({ 222.f, 13.5f });
            row->addChild(input);
            auto create = CCMenuItemExt::createSpriteExtra(
                ButtonSprite::create("New", "goldFont.fnt", "GJ_button_02.png", .45f),
                [this, i](auto) { this->createTopicFor(i); }
            );
            create->setPosition({ W - 62.f, 13.5f });
            menu->addChild(create);
            auto del = CCMenuItemExt::createSpriteExtra(
                ButtonSprite::create("X", "goldFont.fnt", "GJ_button_06.png", .5f),
                [this, i](auto) { this->removeRule(i); }
            );
            del->setPosition({ W - 18.f, 13.5f });
            menu->addChild(del);
        }
        // line B: kind / origin / end percent range / +next
        {
            auto row = newRow(30.f);
            auto menu = rowMenu(row);
            smallButton(menu, kindNames[m_rules[i].kind], 62, 40.f, 15.f, [this, i](ButtonSprite* sprite) {
                if (i >= m_rules.size()) return;
                m_rules[i].kind = (m_rules[i].kind + 1) % 5;
                sprite->setString(kindNames[m_rules[i].kind]);
                this->markDirty();
            });
            smallButton(menu, originNames[m_rules[i].origin], 74, 122.f, 15.f, [this, i](ButtonSprite* sprite) {
                if (i >= m_rules.size()) return;
                m_rules[i].origin = (m_rules[i].origin + 1) % 3;
                sprite->setString(originNames[m_rules[i].origin]);
                this->markDirty();
            });
            smallButton(menu, m_rules[i].byLength ? "len" : "end", 30, 184.f, 15.f, [this, i](ButtonSprite* sprite) {
                if (i >= m_rules.size()) return;
                m_rules[i].byLength = !m_rules[i].byLength;
                sprite->setString(m_rules[i].byLength ? "len" : "end");
                this->markDirty();
            });
            auto minInput = numberInput(m_rules[i].min, 3, 44.f, [this, i](int v) {
                if (i >= m_rules.size()) return;
                m_rules[i].min = std::clamp(v, 0, 100);
                this->markDirty();
            });
            minInput->setPosition({ 214.f, 15.f });
            row->addChild(minInput);
            this->addLabel(row, "-", { 240.f, 15.f }, .5f, { .5f, .5f });
            auto maxInput = numberInput(m_rules[i].max, 3, 44.f, [this, i](int v) {
                if (i >= m_rules.size()) return;
                m_rules[i].max = std::clamp(v, 0, 100);
                this->markDirty();
            });
            maxInput->setPosition({ 266.f, 15.f });
            row->addChild(maxInput);
            this->addLabel(row, "%", { 286.f, 15.f }, .35f);
            toggler(menu, 318.f, 15.f, .45f, m_rules[i].more, [this, i](bool on) {
                if (i >= m_rules.size()) return;
                m_rules[i].more = on;
                this->markDirty();
            });
            this->addLabel(row, "+next", { 332.f, 15.f }, .35f);
            auto line = CCLayerColor::create({ 255, 255, 255, 30 }, W, 1.f);
            line->setPosition({ 0.f, 0.f });
            row->addChild(line);
        }
    }
    if (m_rules.empty()) note("No rules yet: press \"Add rule\".");

    float total = 8.f;
    for (auto row : rows) total += row->getContentSize().height;
    total = std::max(total, SCROLL_H);
    scroll->m_contentLayer->setContentSize({ SCROLL_W, total });
    float y = total - 4.f;
    for (auto row : rows) {
        y -= row->getContentSize().height;
        row->setPosition({ 4.f, y });
        scroll->m_contentLayer->addChild(row);
    }
    scroll->scrollToTop();
    scroll->m_contentLayer->setPosition(scroll->m_contentLayer->getPosition());

    auto bar = Scrollbar::create(scroll);
    bar->ignoreAnchorPointForPosition(false);
    bar->setAnchorPoint({ .5f, .5f });
    bar->setPosition({ 26.f + SCROLL_W + 6.f, 60.f + SCROLL_H / 2.f });
    m_routeHolder->addChild(bar);
}

void NotifierPopup::sendToday() {
    int minLength = std::clamp(m_todayMin, 0, 100);
    this->setStatus("Sending today's runs...", { 255, 255, 255 });
    bool sent = report::sendToday(m_key, m_levelName, minLength, [self = Ref(this)](bool ok, std::string error) {
        if (ok) self->setStatus("Today's runs sent!", { 120, 255, 120 });
        else self->setStatus(error, { 255, 110, 110 });
    });
    if (!sent) {
        this->setStatus(fmt::format("No runs of {}%+ length this session yet", minLength), { 255, 200, 80 });
    }
}

void NotifierPopup::showPreview() {
    if (m_dirty && !this->save()) return; // the preview shows the saved settings

    auto build = [&](bool completed, bool fromZero, bool isProg, int start, int end, int session, int total,
                     bool newBest = false) {
        message::Info info;
        info.key = m_key;
        info.level = m_levelName;
        info.startInt = start;
        info.endInt = end;
        info.startText = std::to_string(start);
        info.endText = std::to_string(end);
        info.completed = completed;
        info.fromZero = fromZero;
        info.isProg = isProg;
        info.runsText = isProg ? "0-34, 25-76, 50-100" : fmt::format("{}-{}", start, end);
        info.progCount = isProg ? 3 : 1;
        info.countSession = session;
        info.countTotal = total;
        info.attemptsReal = m_realAttempts;
        info.previousBest = newBest ? std::max(0, end - 19) : end + 5;
        return message::build(info);
    };

    std::string text;
    text += "<cy>Death from 0%</c>\n" + build(false, true, false, 0, 54, 2, 19) + "\n\n";
    text += "<cy>New best from 0%</c>\n" + build(false, true, false, 0, 71, 1, 1, true) + "\n\n";
    text += "<cy>Run from a start position</c>\n" + build(false, false, false, 20, 54, 2, 19) + "\n\n";
    text += "<cy>Level beaten</c>\n" + build(true, true, false, 0, 100, 1, 1) + "\n\n";
    text += "<cy>Level beaten in several runs</c>\n" + build(true, false, true, 50, 100, 1, 1);
    if (m_summaryOn) {
        text += "\n\n<cy>Summary after the win</c>\n" + report::summary(m_key, m_levelName, m_realAttempts, m_bestPercent, false);
    }
    FLAlertLayer::create(nullptr, "Preview", text, "OK", nullptr, 440.f, true, 270.f, 1.f)->show();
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

void NotifierPopup::buildProgsTab() {
    auto tab = m_tabs[2];
    auto menu = this->addMenu(tab);

    // column headers
    for (float base : { -6.f, 210.f }) {
        auto header = [&](char const* text, float x) {
            this->addLabel(tab, text, { base + x, HEIGHT - 72.f }, .3f, { .5f, .5f })->setColor({ 255, 200, 80 });
        };
        header("Start %", 52.f);
        header("End %", 108.f);
        header("Count", 168.f);
    }

    m_progRowsNode = CCNode::create();
    tab->addChild(m_progRowsNode);

    // pager: [<]  Page [  ] / N  [>]  [Go]
    float const pagerY = 100.f;
    auto arrow = [&](bool right, float x, int step) {
        auto spr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        spr->setScale(.4f);
        spr->setFlipX(right);
        auto item = CCMenuItemExt::createSpriteExtra(spr, [this, step](auto) {
            auto pages = static_cast<long>(this->progPages());
            auto page = std::clamp(static_cast<long>(m_progPage) + step, 0L, pages - 1);
            if (static_cast<size_t>(page) == m_progPage) return;
            m_progPage = static_cast<size_t>(page);
            this->rebuildProgsLater();
        });
        item->setPosition({ x, pagerY });
        menu->addChild(item);
    };
    arrow(false, 150.f, -1);
    this->addLabel(tab, "Page", { 182.f, pagerY }, .38f, { .5f, .5f });
    m_progPageInput = numberInput(1, 4, 46.f, [this](int value) { m_progGoto = value; });
    m_progPageInput->setPosition({ 226.f, pagerY });
    tab->addChild(m_progPageInput);
    m_progPageLabel = this->addLabel(tab, "/ 1", { 256.f, pagerY }, .38f, { 0.f, .5f });
    arrow(true, 308.f, 1);

    auto go = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("Go", "goldFont.fnt", "GJ_button_01.png", .5f),
        [this](auto) {
            auto pages = static_cast<int>(this->progPages());
            m_progPage = static_cast<size_t>(std::clamp(m_progGoto, 1, pages) - 1);
            this->rebuildProgsLater();
        }
    );
    go->setPosition({ 352.f, pagerY });
    menu->addChild(go);

    // add a new run
    float const newY = 62.f;
    this->addLabel(tab, "New", { 26.f, newY }, .35f)->setColor({ 120, 255, 120 });
    auto newStart = numberInput(m_newStart, 3, 50.f, [this](int value) { m_newStart = value; });
    newStart->setPosition({ 82.f, newY });
    tab->addChild(newStart);
    this->addLabel(tab, "-", { 112.f, newY }, .5f, { .5f, .5f });
    auto newEnd = numberInput(m_newEnd, 3, 50.f, [this](int value) { m_newEnd = value; });
    newEnd->setPosition({ 142.f, newY });
    tab->addChild(newEnd);
    this->addLabel(tab, "x", { 178.f, newY }, .4f, { .5f, .5f });
    auto newCount = numberInput(m_newCount, 5, 70.f, [this](int value) { m_newCount = value; });
    newCount->setPosition({ 216.f, newY });
    tab->addChild(newCount);

    auto add = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("Add", "goldFont.fnt", "GJ_button_01.png", .5f),
        [this](auto) { this->addProg(); }
    );
    add->setPosition({ 280.f, newY });
    menu->addChild(add);

    // hide short runs from the list (so 0-1, 0-2, ... do not bury the real ones)
    this->addLabel(tab, "Hide runs shorter than (%)", { 322.f, newY + 13.f }, .3f, { 0.f, .5f });
    auto filter = numberInput(m_progFilter, 3, 46.f, [this](int value) {
        value = std::clamp(value, 0, 100);
        if (m_progFilter == value) return;
        m_progFilter = value;
        m_progPage = 0;
        this->rebuildProgsLater();
    });
    filter->setPosition({ 352.f, newY - 6.f });
    tab->addChild(filter);

    this->buildProgRows();
}

void NotifierPopup::updateProgView() {
    m_progView.clear();
    for (size_t i = 0; i < m_progs.size(); i++) {
        if (m_progs[i].end - m_progs[i].start >= m_progFilter) m_progView.push_back(i);
    }
}

size_t NotifierPopup::progPages() const {
    return std::max<size_t>(1, (m_progView.size() + PROG_PER_PAGE - 1) / PROG_PER_PAGE);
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

    this->updateProgView();
    size_t pages = this->progPages();
    if (m_progPage >= pages) m_progPage = pages - 1;
    size_t first = m_progPage * PROG_PER_PAGE;
    size_t last = std::min(m_progView.size(), first + PROG_PER_PAGE);

    for (size_t k = first; k < last; k++) {
        size_t slot = k - first;
        float base = slot / PROG_ROWS == 0 ? -6.f : 210.f;
        float y = HEIGHT - 92.f - static_cast<float>(slot % PROG_ROWS) * 19.f;
        size_t i = m_progView[k]; // index in m_progs

        auto field = [&](int value, int maxChars, float width, float x, int history::Entry::* member) {
            auto input = numberInput(value, maxChars, width, [this, i, member](int v) {
                if (i >= m_progs.size() || m_progs[i].*member == v) return;
                m_progs[i].*member = v;
                m_progsChanged = true;
                this->markDirty();
            });
            input->setPosition({ base + x, y });
            m_progRowsNode->addChild(input);
        };
        field(m_progs[i].start, 3, 46.f, 52.f, &history::Entry::start);
        this->addLabel(m_progRowsNode, "-", { base + 80.f, y }, .5f, { .5f, .5f });
        field(m_progs[i].end, 3, 46.f, 108.f, &history::Entry::end);
        this->addLabel(m_progRowsNode, "x", { base + 138.f, y }, .4f, { .5f, .5f });
        field(m_progs[i].count, 5, 56.f, 168.f, &history::Entry::count);

        auto trash = CCSprite::createWithSpriteFrameName("GJ_deleteBtn_001.png");
        trash->setScale(.5f);
        auto remove = CCMenuItemExt::createSpriteExtra(trash, [this, i](auto) {
            if (i >= m_progs.size()) return;
            m_progs.erase(m_progs.begin() + static_cast<std::ptrdiff_t>(i));
            m_progsChanged = true;
            this->markDirty();
            this->rebuildProgsLater();
        });
        remove->setPosition({ base + 205.f, y });
        menu->addChild(remove);
    }

    if (m_progView.empty()) {
        this->addLabel(
            m_progRowsNode,
            m_progs.empty() ? "No recorded runs for this level yet. Add one below."
                            : "No runs of this length - lower \"Hide runs shorter than\".",
            { 30.f, HEIGHT - 100.f }, .55f, { 0.f, .5f }, "chatFont.fnt"
        )->setColor({ 200, 200, 200 });
    }

    if (m_progPageLabel) m_progPageLabel->setString(fmt::format("/ {}", pages).c_str());
    if (m_progPageInput) m_progPageInput->setString(fmt::format("{}", m_progPage + 1));
    m_progGoto = static_cast<int>(m_progPage) + 1;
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
    // jump to the page with the new row (clear the filter if it hides it)
    if (m_newEnd - m_newStart < m_progFilter) m_progFilter = std::max(0, m_newEnd - m_newStart);
    this->updateProgView();
    for (size_t k = 0; k < m_progView.size(); k++) {
        auto const& e = m_progs[m_progView[k]];
        if (e.start == m_newStart && e.end == m_newEnd) {
            m_progPage = k / PROG_PER_PAGE;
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

    for (auto& rule : m_rules) {
        rule.min = std::clamp(rule.min, 0, 100);
        rule.max = std::clamp(rule.max, rule.min, 100);
    }
    routes::save(m_key, m_rules);
    cfg::save(m_key, m_config);
    for (auto service : { Service::Telegram, Service::Discord }) {
        auto i = index(service);
        cfg::setToken(service, m_token[i]);
        cfg::setChatID(service, m_chat[i]);
        cfg::setServiceEnabled(service, m_on[i]);
    }

    // global message options
    auto mod = Mod::get();
    m_fallbackMin = std::clamp(m_fallbackMin, 0, 100);
    mod->setSettingValue<bool>("routing-enabled", m_routingOn);
    mod->setSettingValue<bool>("routing-base", m_routingBase);
    mod->setSettingValue<std::string>("route-fallback-telegram", m_fallbackTelegram);
    mod->setSettingValue<std::string>("route-fallback-discord", m_fallbackDiscord);
    mod->setSettingValue<int64_t>("route-fallback-min", m_fallbackMin);
    m_progMin = std::clamp(m_progMin, 2, 20);
    m_progMax = std::clamp(m_progMax, m_progMin, 20);
    m_todayMin = std::clamp(m_todayMin, 0, 100);
    m_thresholds = today::joinThresholds(today::parseThresholds(m_thresholds));
    mod->setSettingValue<int64_t>("today-min-length", m_todayMin);
    mod->setSettingValue<std::string>("thresholds", m_thresholds);
    mod->setSettingValue<std::string>("nickname", m_nickname);
    cfg::setHashtag(m_key, m_hashtag);
    mod->setSettingValue<bool>("show-attempts", m_showAttempts);
    mod->setSettingValue<bool>("show-count-session", m_showSession);
    mod->setSettingValue<bool>("show-count-total", m_showTotal);
    mod->setSettingValue<bool>("show-progs", m_showProgs);
    mod->setSettingValue<bool>("show-record", m_showRecord);
    mod->setSettingValue<bool>("summary-enabled", m_summaryOn);
    mod->setSettingValue<bool>("summary-attempts-time", m_summaryTime);
    mod->setSettingValue<bool>("summary-records", m_summaryRecords);
    mod->setSettingValue<bool>("summary-deaths", m_summaryDeaths);
    m_autoMinutes = std::clamp(m_autoMinutes, 0, 1440);
    mod->setSettingValue<int64_t>("auto-send-minutes", m_autoMinutes);
    m_screenshotDelay = std::clamp(m_screenshotDelay, 0, 2000);
    mod->setSettingValue<int64_t>("screenshot-delay-ms", m_screenshotDelay);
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

