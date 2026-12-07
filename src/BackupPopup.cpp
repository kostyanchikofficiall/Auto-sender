#include "BackupPopup.hpp"

#include <Geode/binding/ButtonSprite.hpp>
#include <Geode/binding/CCMenuItemSpriteExtra.hpp>
#include <Geode/ui/Scrollbar.hpp>

#include <algorithm>

using namespace geode::prelude;

namespace {
    constexpr float WIDTH = 420.f;
    constexpr float HEIGHT = 290.f;
    constexpr float LIST_W = 380.f;
    constexpr float LIST_H = 148.f;
    constexpr float ROW_H = 36.f;

    CCLabelBMFont* label(CCNode* parent, std::string const& text, CCPoint pos, float scale, ccColor3B color, char const* font) {
        auto node = CCLabelBMFont::create(text.c_str(), font);
        node->setScale(scale);
        node->setAnchorPoint({ 0.f, .5f });
        node->setPosition(pos);
        node->setColor(color);
        parent->addChild(node);
        return node;
    }

    std::string shortened(std::string text, size_t max) {
        if (text.size() > max) text = text.substr(0, max - 1) + "~";
        return text;
    }
}

BackupPopup* BackupPopup::create() {
    auto ret = new BackupPopup();
    if (ret->init()) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool BackupPopup::init() {
    if (!Popup::init(WIDTH, HEIGHT, "GJ_square02.png")) return false;
    this->setTitle("Backups");

    auto menu = CCMenu::create();
    menu->setPosition({ 0.f, 0.f });
    m_mainLayer->addChild(menu);

    auto create = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("New backup", "bigFont.fnt", "GJ_button_01.png", .5f),
        [this](auto) {
            auto result = backup::create("manual");
            if (result.ok) this->setStatus("Saved: " + result.text, { 120, 255, 120 });
            else this->setStatus(result.text, { 255, 110, 110 });
            this->rebuildLater();
        }
    );
    create->setPosition({ WIDTH / 2 - 70.f, HEIGHT - 52.f });
    menu->addChild(create);

    auto open = CCMenuItemExt::createSpriteExtra(
        ButtonSprite::create("Open folder", "bigFont.fnt", "GJ_button_04.png", .5f),
        [](auto) { backup::openFolder(); }
    );
    open->setPosition({ WIDTH / 2 + 70.f, HEIGHT - 52.f });
    menu->addChild(open);

    label(
        m_mainLayer, "Backups contain your tokens - do not share them.",
        { 20.f, 40.f }, .5f, { 255, 200, 80 }, "chatFont.fnt"
    );
    m_status = label(m_mainLayer, "", { 20.f, 22.f }, .5f, { 255, 255, 255 }, "chatFont.fnt");

    this->buildList();
    return true;
}

void BackupPopup::setStatus(std::string const& text, ccColor3B color) {
    if (!m_status) return;
    m_status->setString(shortened(text, 80).c_str());
    m_status->setColor(color);
}

void BackupPopup::rebuildLater() {
    geode::queueInMainThread([self = Ref(this)] { self->buildList(); });
}

void BackupPopup::buildList() {
    if (m_scroll) {
        m_scroll->removeFromParent();
        m_scroll = nullptr;
    }
    if (auto old = m_mainLayer->getChildByID("backup-scrollbar")) old->removeFromParent();

    auto others = backup::findOtherCopies();
    auto entries = backup::list();
    size_t rows = std::max<size_t>(1, others.size() + entries.size());

    m_scroll = ScrollLayer::create(CCSize{ LIST_W, LIST_H });
    m_scroll->setPosition({ WIDTH / 2 - LIST_W / 2, 56.f });
    m_mainLayer->addChild(m_scroll);

    float total = std::max(LIST_H, ROW_H * static_cast<float>(rows));
    m_scroll->m_contentLayer->setContentSize({ LIST_W, total });
    auto menu = CCMenu::create();
    menu->setPosition({ 0.f, 0.f });
    menu->setContentSize({ LIST_W, total });
    m_scroll->m_contentLayer->addChild(menu);

    if (others.empty() && entries.empty()) {
        label(m_scroll->m_contentLayer, "No backups yet. Press \"New backup\".", { 10.f, total - ROW_H / 2 }, .55f, { 200, 200, 200 }, "chatFont.fnt");
    }

    size_t row = 0;
    auto y = [&] { return total - ROW_H * (static_cast<float>(row) + .5f); };

    for (auto const& source : others) {
        label(m_scroll->m_contentLayer, shortened("Other copy: " + source.modId, 34), { 8.f, y() + 7.f }, .55f, { 120, 200, 255 }, "chatFont.fnt");
        label(m_scroll->m_contentLayer, source.description, { 8.f, y() - 8.f }, .45f, { 190, 190, 190 }, "chatFont.fnt");
        auto import = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create("Import", "bigFont.fnt", "GJ_button_02.png", .4f),
            [this, source](auto) { this->askImport(source); }
        );
        import->setPosition({ LIST_W - 40.f, y() });
        menu->addChild(import);
        row++;
    }

    for (auto const& entry : entries) {
        auto head = entry.valid
            ? fmt::format("{}  ({})", entry.created, entry.reason)
            : "Unreadable file: " + entry.file;
        label(
            m_scroll->m_contentLayer, shortened(head, 40), { 8.f, y() + 7.f }, .55f,
            entry.valid ? ccColor3B{ 255, 255, 255 } : ccColor3B{ 255, 110, 110 }, "chatFont.fnt"
        );
        if (entry.valid) {
            label(
                m_scroll->m_contentLayer,
                fmt::format("{} levels, {} KB{}{}", entry.levels, std::max<size_t>(1, entry.bytes / 1024),
                    entry.hasTokens ? ", tokens" : "", entry.version.empty() ? "" : ", " + entry.version),
                { 8.f, y() - 8.f }, .45f, { 190, 190, 190 }, "chatFont.fnt"
            );
            auto restore = CCMenuItemExt::createSpriteExtra(
                ButtonSprite::create("Restore", "bigFont.fnt", "GJ_button_01.png", .4f),
                [this, entry](auto) { this->askRestore(entry); }
            );
            restore->setPosition({ LIST_W - 84.f, y() });
            menu->addChild(restore);
        }
        auto remove = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create("Del", "bigFont.fnt", "GJ_button_06.png", .4f),
            [this, entry](auto) { this->askDelete(entry); }
        );
        remove->setPosition({ LIST_W - 22.f, y() });
        menu->addChild(remove);
        row++;
    }

    m_scroll->scrollToTop();
    auto bar = Scrollbar::create(m_scroll);
    bar->setID("backup-scrollbar");
    bar->setPosition({ WIDTH / 2 + LIST_W / 2 + 10.f, 56.f + LIST_H / 2 });
    m_mainLayer->addChild(bar);
}

void BackupPopup::askRestore(backup::Entry const& entry) {
    createQuickPopup(
        "Restore backup",
        fmt::format(
            "Replace ALL current data (levels, progs, stats, settings) with the backup from {}?\n"
            "A copy of the current data is saved first.", entry.created
        ),
        "Cancel", "Restore",
        [self = Ref(this), file = entry.file](FLAlertLayer*, bool yes) {
            if (!yes) return;
            auto result = backup::restore(file);
            if (!result.ok) {
                self->setStatus(result.text, { 255, 110, 110 });
                return;
            }
            self->setStatus("Restored. Restart the game.", { 120, 255, 120 });
            self->rebuildLater();
            FLAlertLayer::create(
                "Backup restored", "Restart the game to apply everything.\nThe previous data is saved as \"before restore\".", "OK"
            )->show();
        }
    );
}

void BackupPopup::askImport(backup::Source const& source) {
    createQuickPopup(
        "Import data",
        fmt::format(
            "Copy the data of {} into this mod? Values from there replace the same ones here.\n"
            "A backup of the current data is saved first.", source.modId
        ),
        "Cancel", "Import",
        [self = Ref(this), id = source.modId](FLAlertLayer*, bool yes) {
            if (!yes) return;
            auto result = backup::importFromCopy(id);
            if (!result.ok) {
                self->setStatus(result.text, { 255, 110, 110 });
                return;
            }
            self->setStatus("Imported. Restart the game.", { 120, 255, 120 });
            self->rebuildLater();
            FLAlertLayer::create("Data imported", "Restart the game to apply everything.", "OK")->show();
        }
    );
}

void BackupPopup::askDelete(backup::Entry const& entry) {
    createQuickPopup(
        "Delete backup",
        fmt::format("Delete the backup {}?", entry.valid ? entry.created : entry.file),
        "Cancel", "Delete",
        [self = Ref(this), file = entry.file](FLAlertLayer*, bool yes) {
            if (!yes) return;
            auto result = backup::remove(file);
            self->setStatus(result.ok ? "Deleted" : result.text, result.ok ? ccColor3B{ 120, 255, 120 } : ccColor3B{ 255, 110, 110 });
            self->rebuildLater();
        }
    );
}
