#pragma once

#include "Backup.hpp"

#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>

// Backups window: make a backup, restore or delete one, import the data of another copy of the mod
// (e.g. the same mod under an older ID).
class BackupPopup : public geode::Popup {
public:
    static BackupPopup* create();

protected:
    bool init();
    void buildList();
    void rebuildLater();
    void setStatus(std::string const& text, cocos2d::ccColor3B color);
    void askRestore(backup::Entry const& entry);
    void askImport(backup::Source const& source);
    void askDelete(backup::Entry const& entry);

    geode::ScrollLayer* m_scroll = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
};
