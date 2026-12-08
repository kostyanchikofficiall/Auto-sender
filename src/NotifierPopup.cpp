#include "NotifierPopup.hpp"
#include "BackupPopup.hpp"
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

    // A scrolling list of choices; closing the window cancels.
    class ChoicePopup : public Popup {
    public:
        static ChoicePopup* create(std::string title, std::vector<std::string> items, std::function<void(size_t)> onChoose) {
            auto ret = new ChoicePopup();
            if (ret->init(std::move(title), std::move(items), std::move(onChoose))) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }

    protected:
        bool init(std::string title, std::vector<std::string> items, std::function<void(size_t)> onChoose) {
            if (!Popup::init(340.f, 240.f, "GJ_square02.png")) return false;
            this->setTitle(title);
            auto size = m_mainLayer->getContentSize();

            constexpr float LIST_W = 300.f;
            constexpr float LIST_H = 170.f;
            constexpr float ROW_H = 34.f;
            auto scroll = ScrollLayer::create(CCSize{ LIST_W, LIST_H });
            scroll->setPosition({ size.width / 2, size.height / 2 - 14.f }); // anchored at the center
            m_mainLayer->addChild(scroll);

            float total = std::max(LIST_H, ROW_H * static_cast<float>(items.size()));
            scroll->m_contentLayer->setContentSize({ LIST_W, total });
            auto menu = CCMenu::create();
            menu->setPosition({ 0.f, 0.f });
            menu->setContentSize({ LIST_W, total });
            for (size_t i = 0; i < items.size(); i++) {
                auto text = items[i].size() > 40 ? items[i].substr(0, 39) + "~" : items[i];
                auto item = CCMenuItemExt::createSpriteExtra(
                    ButtonSprite::create(text.c_str(), 280, true, "bigFont.fnt", "GJ_button_04.png", 26.f, .5f),
                    [this, i, onChoose](auto) {
                        onChoose(i);
                        this->onClose(nullptr);
                    }
                );
                item->setPosition({ LIST_W / 2, total - ROW_H * (static_cast<float>(i) + .5f) });
                menu->addChild(item);
            }
            scroll->m_contentLayer->addChild(menu);
            scroll->scrollToTop();
            return true;
        }
    };

    // "What happens to a run that starts at X and ends at Y?"
    class TestRunPopup : public Popup {
    public:
        static TestRunPopup* create(std::function<std::string(int, int, int)> evaluate) {
            auto ret = new TestRunPopup();
            if (ret->init(std::move(evaluate))) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }

    protected:
        int m_start = 0;
        int m_end = 40;
        int m_kind = 1; // routes::Death
        CCLabelBMFont* m_result = nullptr;

        bool init(std::function<std::string(int, int, int)> evaluate) {
            if (!Popup::init(360.f, 250.f, "GJ_square02.png")) return false;
            this->setTitle("Test run");
            auto size = m_mainLayer->getContentSize();

            auto number = [&](char const* label, float x, int value, int* target) {
                auto text = CCLabelBMFont::create(label, "bigFont.fnt");
                text->setScale(.4f);
                text->setPosition({ x, size.height - 56.f });
                m_mainLayer->addChild(text);
                auto input = TextInput::create(54.f, "0");
                input->setFilter("0123456789");
                input->setMaxCharCount(3);
                input->setString(std::to_string(value));
                input->setCallback([target](std::string const& s) {
                    *target = std::clamp(utils::numFromString<int>(s).unwrapOr(0), 0, 100);
                });
                input->setPosition({ x + 48.f, size.height - 56.f });
                m_mainLayer->addChild(input);
            };
            number("From", 30.f, m_start, &m_start);
            number("To", 150.f, m_end, &m_end);

            auto menu = CCMenu::create();
            menu->setPosition({ 0.f, 0.f });
            m_mainLayer->addChild(menu);

            static char const* const kindNames[] = { "Death", "Win", "Prog", "New best" };
            auto kind = CCMenuItemExt::createSpriteExtra(
                ButtonSprite::create(kindNames[m_kind - 1], 80, true, "bigFont.fnt", "GJ_button_04.png", 24.f, .45f),
                [this](CCMenuItemSpriteExtra* self) {
                    m_kind = m_kind % 4 + 1;
                    static_cast<ButtonSprite*>(self->getNormalImage())->setString(kindNames[m_kind - 1]);
                }
            );
            kind->setPosition({ size.width - 70.f, size.height - 56.f });
            menu->addChild(kind);

            auto check = CCMenuItemExt::createSpriteExtra(
                ButtonSprite::create("Check", "goldFont.fnt", "GJ_button_01.png", .6f),
                [this, evaluate](auto) {
                    m_result->setString(evaluate(m_start, std::max(m_start, m_end), m_kind).c_str());
                }
            );
            check->setPosition({ size.width / 2, size.height - 94.f });
            menu->addChild(check);

            m_result = CCLabelBMFont::create("Pick a start and an end, then press Check.", "chatFont.fnt");
            m_result->setAnchorPoint({ 0.f, 1.f });
            m_result->setScale(.62f);
            m_result->setPosition({ 20.f, size.height - 120.f });
            m_mainLayer->addChild(m_result);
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
    m_routingOn = routes::enabled(m_key);
    m_globalRules = routes::loadGlobal();
    m_useGlobal = routes::useGlobal(m_key);
    m_statsTelegram = cfg::setting<std::string>("stats-telegram");
    m_statsDiscord = cfg::setting<std::string>("stats-discord");
    m_screenshots = cfg::setting<bool>("screenshots-enabled");
    m_quietOn = cfg::setting<bool>("quiet-enabled");
    {
        auto start = static_cast<int>(cfg::setting<int64_t>("quiet-start"));
        auto end = static_cast<int>(cfg::setting<int64_t>("quiet-end"));
        m_quietStartH = start / 60;
        m_quietStartM = start % 60;
        m_quietEndH = end / 60;
        m_quietEndM = end % 60;
    }
    m_quietMode = static_cast<int>(cfg::setting<int64_t>("quiet-mode"));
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
    saveBtn->setPosition({ WIDTH / 2, 22.f });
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
    toggle("Send screenshots (off = text only)", m_screenshots, [this](bool on) {
        if (m_screenshots == on) return;
        m_screenshots = on;
        this->markDirty();
    });

    // ---------------- Quiet hours ----------------
    section("Quiet hours");
    toggle("Use quiet hours", m_quietOn, [this](bool on) {
        if (m_quietOn == on) return;
        m_quietOn = on;
        this->markDirty();
    });
    inputRow("From (hour : minute)", {
        numeric(m_quietStartH, 2, 44.f, [this](int v) {
            m_quietStartH = std::clamp(v, 0, 23);
            this->markDirty();
        }),
        numeric(m_quietStartM, 2, 44.f, [this](int v) {
            m_quietStartM = std::clamp(v, 0, 59);
            this->markDirty();
        }),
    }, W - 105.f, 52.f);
    inputRow("To (hour : minute)", {
        numeric(m_quietEndH, 2, 44.f, [this](int v) {
            m_quietEndH = std::clamp(v, 0, 23);
            this->markDirty();
        }),
        numeric(m_quietEndM, 2, 44.f, [this](int v) {
            m_quietEndM = std::clamp(v, 0, 59);
            this->markDirty();
        }),
    }, W - 105.f, 52.f);
    {
        auto row = newRow(30.f);
        auto menu = rowMenu(row);
        this->addLabel(row, "What to do", { 6.f, 15.f }, .4f);
        static char const* const modes[] = { "Send silently", "Skip small runs", "Save, send later" };
        auto item = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create(modes[std::clamp(m_quietMode, 0, 2)], 150, true, "bigFont.fnt", "GJ_button_04.png", 22.f, .42f),
            [this](CCMenuItemSpriteExtra* self) {
                m_quietMode = (m_quietMode + 1) % 3;
                static_cast<ButtonSprite*>(self->getNormalImage())->setString(modes[m_quietMode]);
                this->markDirty();
            }
        );
        item->setPosition({ W - 90.f, 15.f });
        menu->addChild(item);
    }
    note("Wins, progs and new bests are never skipped, only sent without a sound.");
    note("Saved runs are sent as one list when quiet hours end (kept only while the game is open).");
    note("A rule can override this with its \"Quiet\" button in the Routes tab.");

    // ---------------- Preview ----------------
    section("Preview");
    button("Show preview of the messages", "bigFont.fnt", "GJ_button_02.png", .5f, [this]() { this->showPreview(); });
    note("Uses the saved settings: unsaved changes are saved first.");

    // ---------------- Backups ----------------
    section("Backups");
    button("Open backups", "bigFont.fnt", "GJ_button_04.png", .5f, []() {
        if (auto popup = BackupPopup::create()) popup->show();
    });
    note("Backup of all data of all levels: settings, progs, stats, routes, tokens.");
    note("Made automatically after an update and once a day. Restore, import from another copy.");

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
    if (rules().empty()) {
        this->setStatus("No rules to export", { 255, 200, 80 });
        return;
    }
    auto text = routes::exportText(rules());
    bool copied = utils::clipboard::write(text);
    auto path = Mod::get()->getSaveDir() / "routes-export.txt";
    bool saved = utils::file::writeString(path, text).isOk();
    if (copied && saved) this->setStatus("Rules copied to the clipboard and saved to routes-export.txt", { 120, 255, 120 });
    else if (copied) this->setStatus("Rules copied to the clipboard", { 120, 255, 120 });
    else if (saved) this->setStatus("Saved to routes-export.txt in the mod's save folder", { 120, 255, 120 });
    else this->setStatus("Could not export the rules", { 255, 110, 110 });
}

void NotifierPopup::importRules() {
    auto parsed = routes::parse(utils::clipboard::read());
    if (parsed.empty()) {
        auto file = utils::file::readString(Mod::get()->getSaveDir() / "routes-import.txt");
        if (file.isOk()) parsed = routes::parse(file.unwrap());
    }
    if (parsed.empty()) {
        this->setStatus("No rules in the clipboard (or routes-import.txt)", { 255, 110, 110 });
        return;
    }
    auto apply = [self = Ref(this), parsed]() {
        self->rules() = parsed;
        self->markDirty();
        self->rebuildRoutesLater();
        self->setStatus(fmt::format("Imported {} rules (press Save)", parsed.size()), { 120, 255, 120 });
    };
    if (rules().empty()) {
        apply();
        return;
    }
    createQuickPopup(
        "Import rules",
        fmt::format("Replace the {} rules of this level with the {} imported ones?", rules().size(), parsed.size()),
        "Cancel", "Replace",
        [apply](FLAlertLayer*, bool yes) {
            if (yes) apply();
        }
    );
}

void NotifierPopup::removeRule(size_t index) {
    if (index >= rules().size()) return;
    auto rule = rules()[index];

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
        for (size_t i = 0; i < rules().size(); i++) {
            if (i != index && rules()[i].telegram == rule.telegram && rules()[i].target == rule.target) manageable = false;
        }
    }

    auto remove = [this, index]() {
        if (index >= rules().size()) return;
        rules().erase(rules().begin() + static_cast<std::ptrdiff_t>(index));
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
    if (index >= rules().size()) return;
    auto rule = rules()[index];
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
        notify::createTopic(service, reference, text, [self = Ref(this), index, name = text](bool ok, std::string result) {
            if (!ok) {
                self->setStatus(result, { 255, 110, 110 });
                return;
            }
            if (index < self->rules().size()) {
                self->rules()[index].target = result;
                if (self->rules()[index].label.empty()) self->rules()[index].label = routes::cleanLabel(name);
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

void NotifierPopup::presets() {
    std::vector<std::string> names = {
        "Thresholds from 0% (10, 22, 39, 49, 61)",
        "Not from 0%, by length (20, 33, 50)",
        "Important to a channel, small to a topic",
        "New bests",
        "Wins and progs",
    };
    if (auto popup = ChoicePopup::create("Add rules from a preset", names, [this](size_t choice) {
        auto make = [](int kind, int origin, int min, int max, bool more, bool byLength, std::string label) {
            routes::Rule rule;
            rule.kind = kind;
            rule.origin = origin;
            rule.min = min;
            rule.max = max;
            rule.more = more;
            rule.byLength = byLength;
            rule.label = std::move(label);
            return rule;
        };
        std::vector<routes::Rule> add;
        if (choice == 0) {
            for (int t : { 10, 22, 39, 49, 61 }) {
                add.push_back(make(routes::AnyKind, routes::FromZero, t, 100, true, false, fmt::format("{}%+ с нуля", t)));
            }
        }
        else if (choice == 1) {
            for (int t : { 20, 33, 50 }) {
                add.push_back(make(routes::AnyKind, routes::NotFromZero, t, 100, true, true, fmt::format("Ран {}%+", t)));
            }
        }
        else if (choice == 2) {
            add.push_back(make(routes::AnyKind, routes::FromZero, 49, 100, false, false, "Important (channel)"));
            add.push_back(make(routes::AnyKind, routes::FromZero, 10, 48, false, false, "Small (topic)"));
        }
        else if (choice == 3) {
            add.push_back(make(routes::Record, routes::FromZero, 0, 100, true, false, "Новые бесты"));
        }
        else {
            add.push_back(make(routes::Beat, routes::AnyOrigin, 0, 100, true, false, "Прохождения"));
            add.push_back(make(routes::Prog, routes::AnyOrigin, 0, 100, true, false, "Проги"));
        }
        for (auto& rule : add) this->rules().push_back(std::move(rule));
        this->markDirty();
        this->setStatus("Rules added: fill in their targets (or press New)", { 120, 255, 120 });
        this->rebuildRoutesLater();
    })) popup->show();
}

void NotifierPopup::testRun() {
    // the rules of this level followed by the global ones, as the game uses them
    auto levelRules = m_rules;
    auto all = levelRules;
    if (m_useGlobal) {
        for (auto const& rule : m_globalRules) all.push_back(rule);
    }
    auto levelCount = levelRules.size();
    bool routingOn = m_routingOn;
    int fallbackMin = m_fallbackMin;
    auto fallbackTelegram = m_fallbackTelegram;
    auto fallbackDiscord = m_fallbackDiscord;

    auto evaluate = [=](int start, int end, int kind) {
        routes::Run run;
        run.kind = kind;
        run.fromZero = start == 0;
        run.end = end;
        run.length = end - start;
        std::string out;
        if (!routingOn) out += "Routing is off on this level: the Settings rules decide.\n";
        auto hits = routes::match(all, run);
        static char const* const quietNames[] = { "", " [quiet: send]", " [quiet: skip]", " [quiet: save]", " [quiet: silent]" };
        for (auto const& hit : hits) {
            auto const& rule = all[hit.rule];
            out += fmt::format(
                "#{}{} -> {} {}{}\n", hit.rule + 1, hit.rule < levelCount ? "" : " (global)",
                hit.telegram ? "Telegram" : "Discord",
                rule.label.empty() ? rule.target : rule.label + " (" + rule.target + ")",
                quietNames[std::clamp(rule.quiet, 0, 4)]
            );
        }
        if (hits.empty()) {
            if (run.length < fallbackMin) {
                out += fmt::format("No rule matches and the run is shorter than {}%: not sent.", fallbackMin);
            }
            else if (fallbackTelegram.empty() && fallbackDiscord.empty()) {
                out += "No rule matches: it goes to the main chat / channel.";
            }
            else {
                out += "No rule matches: it goes to the \"other runs\" target.";
            }
        }
        return out;
    };
    if (auto popup = TestRunPopup::create(evaluate)) popup->show();
}

void NotifierPopup::copyFromLevel() {
    std::vector<std::pair<std::string, std::string>> levels;
    for (auto& level : routes::levelsWithRules()) {
        if (level.first != m_key) levels.push_back(level);
    }
    if (levels.empty()) {
        this->setStatus("No other level has rules yet (open Save on it first)", { 255, 200, 80 });
        return;
    }
    std::vector<std::string> names;
    for (auto const& [key, name] : levels) names.push_back(name.empty() ? "Level " + key : name + " (" + key + ")");
    if (auto popup = ChoicePopup::create("Copy rules from", names, [this, levels](size_t choice) {
        if (choice >= levels.size()) return;
        auto copied = routes::load(levels[choice].first);
        auto apply = [self = Ref(this), copied]() {
            self->m_rules = copied;
            self->m_editGlobal = false;
            self->markDirty();
            self->setStatus(fmt::format("Copied {} rules (press Save)", copied.size()), { 120, 255, 120 });
            self->rebuildRoutesLater();
        };
        if (m_rules.empty()) {
            apply();
            return;
        }
        createQuickPopup(
            "Copy rules",
            fmt::format("Replace the {} rules of this level with the {} copied ones?", m_rules.size(), copied.size()),
            "Cancel", "Replace",
            [apply](FLAlertLayer*, bool yes) {
                if (yes) apply();
            }
        );
    })) popup->show();
}

void NotifierPopup::buildRouteRows() {
    constexpr float SCROLL_W = WIDTH - 52.f;
    constexpr float SCROLL_H = HEIGHT - 128.f;
    constexpr float W = SCROLL_W - 16.f;

    // remember how far the list was scrolled, so adding or moving a rule does not jump to the top
    float scrolled = 0.f;
    if (m_routeScroll) {
        auto old = static_cast<ScrollLayer*>(m_routeScroll);
        scrolled = std::max(0.f, old->m_contentLayer->getPositionY() - (SCROLL_H - m_routeTotal));
    }
    m_routeScroll = nullptr;
    m_routeHolder->removeAllChildren();

    auto scroll = ScrollLayer::create(CCSize{ SCROLL_W, SCROLL_H });
    scroll->setPosition({ 26.f + SCROLL_W / 2.f, 60.f + SCROLL_H / 2.f }); // anchored at the center
    m_routeHolder->addChild(scroll);
    m_routeScroll = scroll;

    auto& list = this->rules();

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
    auto toggleRow = [&](std::string const& label, bool value, std::function<void(bool)> set) {
        auto row = newRow(23.f);
        auto menu = rowMenu(row);
        toggler(menu, 14.f, 11.5f, .55f, value, std::move(set));
        this->addLabel(row, label, { 32.f, 11.5f }, .38f);
    };
    auto field = [&](std::string const& value, float width, char const* placeholder, size_t maxChars,
                     std::string const& filter, std::function<void(std::string const&)> set) {
        auto input = TextInput::create(width, placeholder);
        input->setMaxCharCount(maxChars);
        if (!filter.empty()) input->setFilter(filter);
        input->setScale(.8f);
        input->setString(value);
        input->setCallback([set](std::string const& text) { set(text); });
        return input;
    };
    auto smallButton = [&](CCMenu* menu, std::string const& text, int width, float x, float y,
                           std::function<void(ButtonSprite*)> action, char const* bg = "GJ_button_04.png") {
        auto item = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create(text.c_str(), width, true, "bigFont.fnt", bg, 20.f, .32f),
            [action](CCMenuItemSpriteExtra* self) { action(static_cast<ButtonSprite*>(self->getNormalImage())); }
        );
        item->setPosition({ x, y });
        menu->addChild(item);
        return item;
    };
    auto buttonRow = [&](std::vector<std::pair<std::string, std::function<void()>>> buttons) {
        auto row = newRow(32.f);
        auto menu = rowMenu(row);
        float step = W / static_cast<float>(buttons.size());
        float x = step / 2;
        for (auto& [text, action] : buttons) {
            auto item = CCMenuItemExt::createSpriteExtra(
                ButtonSprite::create(text.c_str(), "goldFont.fnt", "GJ_button_01.png", .5f),
                [action = action](auto) { action(); }
            );
            item->setPosition({ x, 16.f });
            menu->addChild(item);
            x += step;
        }
    };

    // ---------------- header ----------------
    section("BETA", { 255, 200, 80 });
    note("Routing is still being tested and may change. Keep it off if unsure.");
    toggleRow("Use routing on this level", m_routingOn, [this](bool on) {
        if (m_routingOn == on) return;
        m_routingOn = on;
        this->markDirty();
        if (on) {
            FLAlertLayer::create(
                "Beta",
                "Routing is a <cy>beta feature</c>.\n"
                "While it is on, the run filters of the Settings tab are ignored and only the rules of "
                "this tab decide where runs go. Switch on \"Also send by the Settings rules\" to keep "
                "the main chats working as before as well.",
                "OK"
            )->show();
        }
    });
    toggleRow("Also send by the Settings rules (main chats)", m_routingBase, [this](bool on) {
        if (m_routingBase == on) return;
        m_routingBase = on;
        this->markDirty();
    });
    note("Telegram: @channel, chatId or chatId#topicId (forum topic). Discord: a channel id.");

    // ---------------- which list ----------------
    section("Rules", { 255, 200, 80 });
    {
        auto row = newRow(30.f);
        auto menu = rowMenu(row);
        this->addLabel(row, "Editing", { 6.f, 15.f }, .4f);
        smallButton(menu, m_editGlobal ? "All levels (global)" : "This level", 150, 160.f, 15.f, [this](ButtonSprite*) {
            m_editGlobal = !m_editGlobal;
            this->rebuildRoutesLater();
        });
    }
    toggleRow("Use the global rules on this level too", m_useGlobal, [this](bool on) {
        if (m_useGlobal == on) return;
        m_useGlobal = on;
        this->markDirty();
    });
    note("Rules of the level are checked first, then the global ones.");

    // ---------------- fallback + statistics ----------------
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
    section("Statistics (auto-send, Today, beaten in N runs)", { 255, 200, 80 });
    {
        auto row = newRow(27.f);
        this->addLabel(row, "Telegram target", { 6.f, 13.5f }, .4f);
        auto input = field(m_statsTelegram, 190.f, "empty = main chat", 40, TELEGRAM_CHAT_FILTER, [this](std::string const& t) {
            m_statsTelegram = t;
            this->markDirty();
        });
        input->setPosition({ 270.f, 13.5f });
        row->addChild(input);
    }
    {
        auto row = newRow(27.f);
        this->addLabel(row, "Discord channel", { 6.f, 13.5f }, .4f);
        auto input = field(m_statsDiscord, 190.f, "empty = main channel", 40, "0123456789", [this](std::string const& t) {
            m_statsDiscord = t;
            this->markDirty();
        });
        input->setPosition({ 270.f, 13.5f });
        row->addChild(input);
    }

    // ---------------- buttons ----------------
    section(m_editGlobal ? "Global rules" : "Rules of this level", { 255, 200, 80 });
    note("The first matching rule wins. \"+next\" keeps checking the rules below it too.");
    note("end = the percent the run ended at, len = how many percent the run covered.");
    note("The box on the left switches a rule off for a while (its #N turns gray).");
    buttonRow({
        { "Add rule", [this]() {
            routes::Rule rule;
            auto& list = this->rules();
            if (!list.empty()) {
                rule = list.back();
                rule.target.clear();
                rule.label.clear();
                rule.folded = false;
            }
            list.push_back(rule);
            this->markDirty();
            this->rebuildRoutesLater();
        } },
        { "Presets", [this]() { this->presets(); } },
        { "Test run", [this]() { this->testRun(); } },
    });
    buttonRow({
        { "Export", [this]() { this->exportRules(); } },
        { "Import", [this]() { this->importRules(); } },
        { "Copy from level", [this]() { this->copyFromLevel(); } },
    });
    note("Export copies the rules to the clipboard (and saves routes-export.txt). Import takes them from there.");

    static char const* const kindNames[] = { "Any run", "Death", "Win", "Prog", "New best" };
    static char const* const originNames[] = { "Any start", "From 0%", "Not 0%" };
    static char const* const quietNames[] = { "Quiet: global", "Quiet: send", "Quiet: skip", "Quiet: save", "Quiet: silent" };

    // what is wrong with a rule (empty = nothing)
    auto problem = [&](size_t i) -> std::string {
        auto const& rule = list[i];
        if (rule.target.empty()) return "No target: this rule does nothing";
        if (rule.min > rule.max) return "Min is above max: this rule never matches";
        for (size_t j = 0; j < i; j++) {
            auto const& other = list[j];
            if (other.telegram == rule.telegram && other.target == rule.target && other.kind == rule.kind
                && other.origin == rule.origin && other.min == rule.min && other.max == rule.max
                && other.byLength == rule.byLength) {
                return fmt::format("Same as rule #{}", j + 1);
            }
        }
        return "";
    };
    auto numberColor = [&](size_t i) {
        if (!list[i].on) return ccColor3B{ 120, 120, 120 };
        if (!problem(i).empty()) return ccColor3B{ 255, 110, 110 };
        return ccColor3B{ 255, 200, 80 };
    };

    // ---------------- rules ----------------
    for (size_t i = 0; i < list.size(); i++) {
        auto isFolded = list[i].folded;
        auto number = static_cast<CCLabelBMFont*>(nullptr);

        auto moveRule = [this, i](int delta) {
            auto& list = this->rules();
            auto j = static_cast<int>(i) + delta;
            if (j < 0 || j >= static_cast<int>(list.size())) return;
            std::swap(list[i], list[static_cast<size_t>(j)]);
            this->markDirty();
            this->rebuildRoutesLater();
        };
        auto duplicate = [this, i]() {
            auto& list = this->rules();
            if (i >= list.size()) return;
            auto copy = list[i];
            list.insert(list.begin() + static_cast<std::ptrdiff_t>(i) + 1, copy);
            this->markDirty();
            this->rebuildRoutesLater();
        };
        auto toggleFold = [this, i]() {
            auto& list = this->rules();
            if (i >= list.size()) return;
            list[i].folded = !list[i].folded;
            this->rebuildRoutesLater();
        };

        if (isFolded) {
            auto row = newRow(27.f);
            auto menu = rowMenu(row);
            number = this->addLabel(row, fmt::format("#{}", i + 1), { 30.f, 13.5f }, .4f);
            number->setColor(numberColor(i));
            toggler(menu, 14.f, 13.5f, .5f, list[i].on, [this, i, number](bool on) {
                auto& list = this->rules();
                if (i >= list.size()) return;
                list[i].on = on;
                number->setColor(on ? ccColor3B{ 255, 200, 80 } : ccColor3B{ 120, 120, 120 });
                this->markDirty();
            });
            auto const& rule = list[i];
            auto summary = fmt::format(
                "{} {} {} {}-{}{} {}", rule.telegram ? "TG" : "DC", kindNames[rule.kind], originNames[rule.origin],
                rule.min, rule.max, rule.byLength ? " len" : "", rule.label.empty() ? rule.target : rule.label
            );
            if (summary.size() > 40) summary = summary.substr(0, 39) + "~";
            this->addLabel(row, summary, { 52.f, 13.5f }, .3f, { 0.f, .5f }, "chatFont.fnt");
            smallButton(menu, "Open", 30, 236.f, 13.5f, [toggleFold](ButtonSprite*) { toggleFold(); });
            smallButton(menu, "Up", 20, 272.f, 13.5f, [moveRule](ButtonSprite*) { moveRule(-1); });
            smallButton(menu, "Dn", 20, 304.f, 13.5f, [moveRule](ButtonSprite*) { moveRule(1); });
            smallButton(menu, "Copy", 30, 340.f, 13.5f, [duplicate](ButtonSprite*) { duplicate(); });
            auto del = CCMenuItemExt::createSpriteExtra(
                ButtonSprite::create("X", "goldFont.fnt", "GJ_button_06.png", .4f),
                [this, i](auto) { this->removeRule(i); }
            );
            del->setPosition({ W - 14.f, 13.5f });
            menu->addChild(del);
            auto line = CCLayerColor::create({ 255, 255, 255, 30 }, W, 1.f);
            row->addChild(line);
            continue;
        }

        // line A: on / service / target / New / delete
        {
            auto row = newRow(27.f);
            auto menu = rowMenu(row);
            number = this->addLabel(row, fmt::format("#{}", i + 1), { 30.f, 13.5f }, .4f);
            number->setColor(numberColor(i));
            toggler(menu, 14.f, 13.5f, .5f, list[i].on, [this, i, number](bool on) {
                auto& list = this->rules();
                if (i >= list.size()) return;
                list[i].on = on;
                number->setColor(on ? ccColor3B{ 255, 200, 80 } : ccColor3B{ 120, 120, 120 });
                this->markDirty();
            });
            smallButton(menu, list[i].telegram ? "Telegram" : "Discord", 56, 96.f, 13.5f, [this, i](ButtonSprite* sprite) {
                auto& list = this->rules();
                if (i >= list.size()) return;
                list[i].telegram = !list[i].telegram;
                sprite->setString(list[i].telegram ? "Telegram" : "Discord");
                this->markDirty();
            });
            auto input = field(list[i].target, 170.f, "chatId#topicId / @channel", 40, TELEGRAM_CHAT_FILTER, [this, i](std::string const& t) {
                auto& list = this->rules();
                if (i >= list.size()) return;
                list[i].target = t;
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
            smallButton(menu, kindNames[list[i].kind], 50, 32.f, 15.f, [this, i](ButtonSprite* sprite) {
                auto& list = this->rules();
                if (i >= list.size()) return;
                list[i].kind = (list[i].kind + 1) % 5;
                sprite->setString(kindNames[list[i].kind]);
                this->markDirty();
            });
            smallButton(menu, originNames[list[i].origin], 56, 104.f, 15.f, [this, i](ButtonSprite* sprite) {
                auto& list = this->rules();
                if (i >= list.size()) return;
                list[i].origin = (list[i].origin + 1) % 3;
                sprite->setString(originNames[list[i].origin]);
                this->markDirty();
            });
            smallButton(menu, list[i].byLength ? "len" : "end", 24, 158.f, 15.f, [this, i](ButtonSprite* sprite) {
                auto& list = this->rules();
                if (i >= list.size()) return;
                list[i].byLength = !list[i].byLength;
                sprite->setString(list[i].byLength ? "len" : "end");
                this->markDirty();
            });
            auto minInput = numberInput(list[i].min, 3, 44.f, [this, i](int v) {
                auto& list = this->rules();
                if (i >= list.size()) return;
                list[i].min = std::clamp(v, 0, 100);
                this->markDirty();
            });
            minInput->setPosition({ 198.f, 15.f });
            row->addChild(minInput);
            this->addLabel(row, "-", { 222.f, 15.f }, .5f, { .5f, .5f });
            auto maxInput = numberInput(list[i].max, 3, 44.f, [this, i](int v) {
                auto& list = this->rules();
                if (i >= list.size()) return;
                list[i].max = std::clamp(v, 0, 100);
                this->markDirty();
            });
            maxInput->setPosition({ 246.f, 15.f });
            row->addChild(maxInput);
            this->addLabel(row, "%", { 268.f, 15.f }, .35f);
            toggler(menu, 296.f, 15.f, .45f, list[i].more, [this, i](bool on) {
                auto& list = this->rules();
                if (i >= list.size()) return;
                list[i].more = on;
                this->markDirty();
            });
            this->addLabel(row, "+next", { 310.f, 15.f }, .35f);
        }
        // line C: name / quiet hours / move, copy, fold
        {
            auto row = newRow(27.f);
            auto menu = rowMenu(row);
            auto input = field(list[i].label, 110.f, "name (optional)", 30, "", [this, i](std::string const& t) {
                auto& list = this->rules();
                if (i >= list.size()) return;
                list[i].label = routes::cleanLabel(t);
                this->markDirty();
            });
            input->setPosition({ 56.f, 13.5f });
            row->addChild(input);
            smallButton(menu, quietNames[list[i].quiet], 80, 160.f, 13.5f, [this, i](ButtonSprite* sprite) {
                auto& list = this->rules();
                if (i >= list.size()) return;
                list[i].quiet = (list[i].quiet + 1) % 5;
                sprite->setString(quietNames[list[i].quiet]);
                this->markDirty();
            });
            smallButton(menu, "Up", 20, 232.f, 13.5f, [moveRule](ButtonSprite*) { moveRule(-1); });
            smallButton(menu, "Dn", 20, 266.f, 13.5f, [moveRule](ButtonSprite*) { moveRule(1); });
            smallButton(menu, "Copy", 30, 306.f, 13.5f, [duplicate](ButtonSprite*) { duplicate(); });
            smallButton(menu, "Fold", 28, 352.f, 13.5f, [toggleFold](ButtonSprite*) { toggleFold(); });
        }
        // warning
        if (auto text = problem(i); !text.empty()) {
            auto row = newRow(15.f);
            this->addLabel(row, text, { 6.f, 7.f }, .45f, { 0.f, .5f }, "chatFont.fnt")->setColor({ 255, 110, 110 });
        }
        {
            auto row = newRow(4.f);
            auto line = CCLayerColor::create({ 255, 255, 255, 30 }, W, 1.f);
            line->setPosition({ 0.f, 2.f });
            row->addChild(line);
        }
    }
    if (list.empty()) note("No rules yet: press \"Add rule\" or \"Presets\".");

    float total = 8.f;
    for (auto row : rows) total += row->getContentSize().height;
    total = std::max(total, SCROLL_H);
    m_routeTotal = total;
    scroll->m_contentLayer->setContentSize({ SCROLL_W, total });
    float y = total - 4.f;
    for (auto row : rows) {
        y -= row->getContentSize().height;
        row->setPosition({ 4.f, y });
        scroll->m_contentLayer->addChild(row);
    }
    // keep the old scroll position (clamped to the new length)
    float top = SCROLL_H - total; // content position when scrolled to the top
    scroll->m_contentLayer->setPosition({ 0.f, std::clamp(top + scrolled, top, 0.f) });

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
    for (auto& rule : m_globalRules) {
        rule.min = std::clamp(rule.min, 0, 100);
        rule.max = std::clamp(rule.max, rule.min, 100);
    }
    routes::saveGlobal(m_globalRules);
    routes::setUseGlobal(m_key, m_useGlobal);
    Mod::get()->setSavedValue<std::string>("lvl-" + m_key + "-name", m_levelName);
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
    routes::setEnabled(m_key, m_routingOn);
    mod->setSettingValue<bool>("routing-base", m_routingBase);
    mod->setSettingValue<std::string>("route-fallback-telegram", m_fallbackTelegram);
    mod->setSettingValue<std::string>("route-fallback-discord", m_fallbackDiscord);
    mod->setSettingValue<int64_t>("route-fallback-min", m_fallbackMin);
    mod->setSettingValue<std::string>("stats-telegram", m_statsTelegram);
    mod->setSettingValue<std::string>("stats-discord", m_statsDiscord);
    mod->setSettingValue<bool>("screenshots-enabled", m_screenshots);
    mod->setSettingValue<bool>("quiet-enabled", m_quietOn);
    mod->setSettingValue<int64_t>("quiet-start", std::clamp(m_quietStartH, 0, 23) * 60 + std::clamp(m_quietStartM, 0, 59));
    mod->setSettingValue<int64_t>("quiet-end", std::clamp(m_quietEndH, 0, 23) * 60 + std::clamp(m_quietEndM, 0, 59));
    mod->setSettingValue<int64_t>("quiet-mode", std::clamp(m_quietMode, 0, 2));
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

