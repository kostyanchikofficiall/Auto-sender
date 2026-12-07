#pragma once

#include <Geode/Geode.hpp>

#include <string>
#include <vector>

// Full backups of everything the mod stores: the per-level data (saved values: settings of each
// level, progs, attempts / playtime, routes, tokens) and the mod settings.
// A backup is one JSON file in <save folder>/backups/. Restoring does not depend on the mod ID,
// so a backup made by this mod can be restored into a copy of it with another ID.
namespace backup {
    struct Entry {
        std::string file;    // file name inside the backups folder
        std::string created; // "2026-12-08 21:30"
        std::string reason;  // "manual", "auto", "update", "before restore", "before import"
        std::string modId;
        std::string version;
        size_t levels = 0;   // levels that have saved data
        size_t bytes = 0;
        bool hasTokens = false;
        bool valid = false;  // false: the file could not be read as a backup
    };

    struct Outcome {
        bool ok = false;
        std::string text; // file name on success, a reason on failure
    };

    std::string folder();

    // Writes a new backup file.
    Outcome create(std::string const& reason);
    // Newest first.
    std::vector<Entry> list();
    // Replaces all data with the backup (a safety backup of the current data is made first).
    Outcome restore(std::string const& file);
    Outcome remove(std::string const& file);

    // Other copies of this mod on this PC (same mod, another ID), found in the save folders of mods.
    struct Source {
        std::string modId;
        std::string description;
    };
    std::vector<Source> findOtherCopies();
    // Copies the data (saved values + settings) of another copy into this mod.
    Outcome importFromCopy(std::string const& modId);

    // Called once when the mod is loaded: a backup after a version change and at most one a day.
    void autoBackup();
    void openFolder();
}
