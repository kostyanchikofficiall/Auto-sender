#include "NotifierPopup.hpp"
#include "Telegram.hpp"

#include <Geode/binding/ButtonSprite.hpp>
#include <Geode/binding/CCMenuItemSpriteExtra.hpp>
#include <Geode/binding/CCMenuItemToggler.hpp>
#include <Geode/binding/PlayLayer.hpp>

using namespace geode::prelude;

namespace {
    constexpr float WIDTH = 380.f;
    constexpr float HEIGHT = 270.f;
    constexpr size_t ROWS_PER_PAGE = 4;
    constexpr char const* TOKEN_FILTER =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:_-";
    constexpr char const* CHAT_FILTER =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789@_-";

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
    if (!Popup::init(WIDTH, HEIGHT)) return false;

    m_key = cfg::levelKey(layer->m_level);
    m_startPos = collectStartPositions(layer);
    m_config = cfg::load(m_key, m_startPos.percents.size() + 1);
    m_token = cfg::token();
    m_chatID = cfg::chatID();

    this->setTitle("Telegram Notifier");

    // tab buttons
    auto tabs = this->addMenu(m_mainLayer);
    m_runsTabBtn = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("Runs", 80, true, "bigFont.fnt", "GJ_button_01.png", 26.f, .5f),
        [this](auto) { this->showTab(false); }
    );
    m_runsTabBtn->setPosition({ WIDTH / 2 - 50.f, HEIGHT - 50.f });
    tabs->addChild(m_runsTabBtn);

    m_telegramTabBtn = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("Telegram", 80, true, "bigFont.fnt", "GJ_button_04.png", 26.f, .5f),
        [this](auto) { this->showTab(true); }
    );
    m_telegramTabBtn->setPosition({ WIDTH / 2 + 50.f, HEIGHT - 50.f });
    tabs->addChild(m_telegramTabBtn);

    // save button + status line
    auto saveBtn = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("Save", "goldFont.fnt", "GJ_button_01.png", .7f),
        [this](auto) {
            this->save();
            this->setStatus("All changes saved", { 120, 255, 120 });
        }
    );
    saveBtn->setPosition({ WIDTH / 2, 24.f });
    tabs->addChild(saveBtn);

    m_status = this->addLabel(m_mainLayer, "", { WIDTH / 2, 50.f }, .3f, { .5f, .5f });

    m_runsTab = CCNode::create();
    m_mainLayer->addChild(m_runsTab);
    m_telegramTab = CCNode::create();
    m_mainLayer->addChild(m_telegramTab);

    this->buildRunsTab();
    this->buildTelegramTab();

    // open the Telegram tab first if the bot isn't set up yet
    this->showTab(m_token.empty() || m_chatID.empty());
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

void NotifierPopup::showTab(bool telegram) {
    m_runsTab->setVisible(!telegram);
    m_telegramTab->setVisible(telegram);
    static_cast<ButtonSprite*>(m_runsTabBtn->getNormalImage())
        ->updateBGImage(telegram ? "GJ_button_04.png" : "GJ_button_01.png");
    static_cast<ButtonSprite*>(m_telegramTabBtn->getNormalImage())
        ->updateBGImage(telegram ? "GJ_button_01.png" : "GJ_button_04.png");

    // hidden text inputs must not receive touches
    m_runsTab->setPositionX(telegram ? 10000.f : 0.f);
    m_telegramTab->setPositionX(telegram ? 0.f : 10000.f);
}

void NotifierPopup::buildRunsTab() {
    auto menu = this->addMenu(m_runsTab);
    float left = 30.f;

    auto enabled = CCMenuItemExt::createTogglerWithStandardSprites(.6f, [this](CCMenuItemToggler* t) {
        // the callback fires before the toggler flips
        m_config.enabled = !t->isToggled();
        this->markDirty();
    });
    enabled->toggle(m_config.enabled);
    enabled->setPosition({ left, HEIGHT - 82.f });
    menu->addChild(enabled);
    this->addLabel(m_runsTab, "Enabled for this level", { left + 18.f, HEIGHT - 82.f }, .4f);

    auto mode = CCMenuItemExt::createTogglerWithStandardSprites(.6f, [this](CCMenuItemToggler* t) {
        m_config.runMode = !t->isToggled();
        this->markDirty();
        this->updateModeVisibility();
    });
    mode->toggle(m_config.runMode);
    mode->setPosition({ left, HEIGHT - 107.f });
    menu->addChild(mode);
    this->addLabel(m_runsTab, "Mode: minimum run progress", { left + 18.f, HEIGHT - 107.f }, .4f);
    this->addLabel(
        m_runsTab, "(off = Start positions mode)", { left + 18.f, HEIGHT - 121.f }, .5f,
        { 0.f, .5f }, "chatFont.fnt"
    )->setColor({ 200, 200, 200 });

    // --- minimum run progress mode ---
    m_runModeNode = CCNode::create();
    m_runsTab->addChild(m_runModeNode);

    this->addLabel(m_runModeNode, "Minimum run length (%)", { left, HEIGHT - 150.f }, .4f);
    auto minRun = percentInput(m_config.minRun, [this](int value) {
        m_config.minRun = value;
        this->markDirty();
    });
    minRun->setPosition({ WIDTH - 60.f, HEIGHT - 150.f });
    m_runModeNode->addChild(minRun);

    this->addLabel(
        m_runModeNode, "Example: 4% -> 54% counts as a 50% run.", { left, HEIGHT - 175.f }, .55f,
        { 0.f, .5f }, "chatFont.fnt"
    );
    this->addLabel(
        m_runModeNode, "0% = every run is sent. Noclip: every collision starts a new run.",
        { left, HEIGHT - 190.f }, .55f, { 0.f, .5f }, "chatFont.fnt"
    );

    // --- start positions mode ---
    m_startPosNode = CCNode::create();
    m_runsTab->addChild(m_startPosNode);

    this->addLabel(m_startPosNode, "Start", { left, HEIGHT - 140.f }, .35f)->setColor({ 255, 200, 80 });
    this->addLabel(m_startPosNode, "Notify", { WIDTH - 130.f, HEIGHT - 140.f }, .35f, { .5f, .5f })
        ->setColor({ 255, 200, 80 });
    this->addLabel(m_startPosNode, "Min end %", { WIDTH - 60.f, HEIGHT - 140.f }, .35f, { .5f, .5f })
        ->setColor({ 255, 200, 80 });

    m_rowsNode = CCNode::create();
    m_startPosNode->addChild(m_rowsNode);

    size_t rows = m_startPos.percents.size() + 1;
    if (rows > ROWS_PER_PAGE) {
        auto pageMenu = this->addMenu(m_startPosNode);
        auto prevSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        prevSpr->setScale(.45f);
        auto prev = CCMenuItemExt::createSpriteExtra(prevSpr, [this](auto) {
            if (m_page > 0) {
                m_page--;
                this->buildRows();
            }
        });
        prev->setPosition({ WIDTH - 110.f, 72.f });
        pageMenu->addChild(prev);

        auto nextSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        nextSpr->setScale(.45f);
        nextSpr->setFlipX(true);
        auto next = CCMenuItemExt::createSpriteExtra(nextSpr, [this](auto) {
            size_t pages = (m_startPos.percents.size() + ROWS_PER_PAGE) / ROWS_PER_PAGE;
            if (m_page + 1 < pages) {
                m_page++;
                this->buildRows();
            }
        });
        next->setPosition({ WIDTH - 30.f, 72.f });
        pageMenu->addChild(next);

        m_pageLabel = this->addLabel(m_startPosNode, "", { WIDTH - 70.f, 72.f }, .35f, { .5f, .5f });
        // start on the page with the active start position
        m_page = m_startPos.activeRow / ROWS_PER_PAGE;
    }

    if (m_startPos.percents.empty()) {
        this->addLabel(
            m_startPosNode, "No start positions in this level - only runs from 0% count.",
            { left, 72.f }, .5f, { 0.f, .5f }, "chatFont.fnt"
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
        float y = HEIGHT - 162.f - static_cast<float>(row - first) * 22.f;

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

void NotifierPopup::buildTelegramTab() {
    float left = 30.f;

    this->addLabel(m_telegramTab, "Bot token", { left, HEIGHT - 85.f }, .4f);
    m_tokenInput = TextInput::create(210.f, "Bot token (always hidden)");
    m_tokenInput->setFilter(TOKEN_FILTER);
    m_tokenInput->setPasswordMode(true);
    m_tokenInput->setScale(.8f);
    m_tokenInput->setString(m_token);
    m_tokenInput->setPosition({ WIDTH - 110.f, HEIGHT - 85.f });
    m_tokenInput->setCallback([this](std::string const& text) {
        m_token = text;
        this->markDirty();
    });
    m_telegramTab->addChild(m_tokenInput);

    this->addLabel(m_telegramTab, "Channel", { left, HEIGHT - 117.f }, .4f);
    m_chatInput = TextInput::create(210.f, "@name or -100...");
    m_chatInput->setFilter(CHAT_FILTER);
    m_chatInput->setScale(.8f);
    m_chatInput->setString(m_chatID);
    m_chatInput->setPosition({ WIDTH - 110.f, HEIGHT - 117.f });
    m_chatInput->setCallback([this](std::string const& text) {
        m_chatID = text;
        this->markDirty();
    });
    m_telegramTab->addChild(m_chatInput);

    auto menu = this->addMenu(m_telegramTab);

    auto clear = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("Clear token", "bigFont.fnt", "GJ_button_06.png", .45f),
        [this](auto) {
            m_token.clear();
            m_tokenInput->setString("");
            this->markDirty();
            this->setStatus("Token cleared - press Save to apply", { 255, 200, 80 });
        }
    );
    clear->setPosition({ WIDTH / 2 - 60.f, HEIGHT - 150.f });
    menu->addChild(clear);

    auto test = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("Send test", "bigFont.fnt", "GJ_button_02.png", .45f),
        [this](auto) {
            this->setStatus("Sending test message...", { 255, 255, 255 });
            telegram::sendTestMessage(m_token, m_chatID, [self = Ref(this)](bool ok, std::string error) {
                if (ok) self->setStatus("Test message sent!", { 120, 255, 120 });
                else self->setStatus(error, { 255, 110, 110 });
            });
        }
    );
    test->setPosition({ WIDTH / 2 + 60.f, HEIGHT - 150.f });
    menu->addChild(test);

    char const* help[] = {
        "1. Create a bot with @BotFather and copy its token.",
        "2. Add the bot to your channel as an admin.",
        "3. Paste the token and channel, press Send test, then Save.",
    };
    for (int i = 0; i < 3; i++) {
        this->addLabel(
            m_telegramTab, help[i], { left, HEIGHT - 180.f - i * 14.f }, .55f, { 0.f, .5f }, "chatFont.fnt"
        );
    }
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

void NotifierPopup::save() {
    cfg::save(m_key, m_config);
    cfg::setToken(m_token);
    cfg::setChatID(m_chatID);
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
