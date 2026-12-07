#include "Backup.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <set>

using namespace geode::prelude;

namespace {
    constexpr int FORMAT = 1;
    constexpr std::string_view TOKEN_KEYS[] = { "bot-token", "discord-token" };

    asp::fs::Path folderPath() {
        return Mod::get()->getSaveDir() / "backups";
    }

    std::string baseName(asp::fs::PathView path) {
        auto text = asp::fs::Path(path).string();
        auto pos = text.find_last_of("/\\");
        return pos == std::string::npos ? text : text.substr(pos + 1);
    }

    std::int64_t nowSeconds() {
        return std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count();
    }

    std::tm localTime(std::int64_t seconds) {
        std::time_t t = static_cast<std::time_t>(seconds);
        std::tm out{};
#ifdef _WIN32
        localtime_s(&out, &t);
#else
        localtime_r(&t, &out);
#endif
        return out;
    }

    std::string formatTime(std::int64_t seconds, char const* pattern) {
        auto tm = localTime(seconds);
        char buffer[64] = {};
        std::strftime(buffer, sizeof(buffer), pattern, &tm);
        return buffer;
    }

    std::string slug(std::string const& text) {
        std::string out;
        for (unsigned char c : text) {
            if (std::isalnum(c)) out += static_cast<char>(std::tolower(c));
            else if (!out.empty() && out.back() != '-') out += '-';
        }
        while (!out.empty() && out.back() == '-') out.pop_back();
        return out.empty() ? "backup" : out;
    }

    bool safeFileName(std::string const& file) {
        if (file.empty() || file.find("..") != std::string::npos) return false;
        if (file.find_first_of("/\\") != std::string::npos) return false;
        return file.size() > 5 && file.compare(file.size() - 5, 5, ".json") == 0;
    }

    // The number of levels that have saved data ("lvl-<key>-...").
    size_t countLevels(matjson::Value const& saved) {
        std::set<std::string> keys;
        if (!saved.isObject()) return 0;
        constexpr std::string_view prefix = "lvl-";
        for (auto const& [name, value] : saved) {
            if (name.size() <= prefix.size() || name.compare(0, prefix.size(), prefix) != 0) continue;
            auto end = name.find('-', prefix.size());
            if (end == std::string::npos) continue;
            keys.insert(name.substr(prefix.size(), end - prefix.size()));
        }
        return keys.size();
    }

    bool hasTokens(matjson::Value const& saved) {
        if (!saved.isObject()) return false;
        for (auto const& key : TOKEN_KEYS) {
            if (saved.contains(key) && !saved[key].asString().unwrapOr("").empty()) return true;
        }
        return false;
    }

    // Every mod setting that holds a value (title entries have none).
    matjson::Value settingsSnapshot() {
        auto mod = Mod::get();
        auto out = matjson::Value::object();
        for (auto const& key : mod->getSettingKeys()) {
            auto setting = mod->getSetting(key);
            if (!setting) continue;
            if (auto b = geode::cast::typeinfo_pointer_cast<BoolSetting>(setting)) {
                out[key] = static_cast<bool>(b->getValue());
            }
            else if (auto i = geode::cast::typeinfo_pointer_cast<IntSetting>(setting)) {
                out[key] = static_cast<std::intmax_t>(i->getValue());
            }
            else if (auto s = geode::cast::typeinfo_pointer_cast<StringSetting>(setting)) {
                out[key] = std::string(s->getValue());
            }
        }
        return out;
    }

    // Applies simple values to the mod settings; unknown keys and mismatching types are skipped.
    void applySettings(matjson::Value const& settings) {
        if (!settings.isObject()) return;
        auto mod = Mod::get();
        for (auto const& [key, value] : settings) {
            if (!mod->hasSetting(key)) continue;
            if (value.isBool()) mod->setSettingValue<bool>(key, value.asBool().unwrapOr(false));
            else if (value.isNumber()) mod->setSettingValue<int64_t>(key, static_cast<int64_t>(value.asInt().unwrapOr(0)));
            else if (value.isString()) mod->setSettingValue<std::string>(key, value.asString().unwrapOr(""));
        }
    }

    backup::Entry parseEntry(std::string const& file, std::string const& text) {
        backup::Entry entry;
        entry.file = file;
        entry.bytes = text.size();
        auto parsed = matjson::Value::parse(text);
        if (!parsed.isOk()) return entry;
        auto const& json = parsed.unwrap();
        if (!json.isObject() || !json.contains("saved") || !json["saved"].isObject()) return entry;
        entry.valid = true;
        entry.created = json["created-text"].asString().unwrapOr("");
        entry.reason = json["reason"].asString().unwrapOr("");
        entry.modId = json["mod-id"].asString().unwrapOr("");
        entry.version = json["version"].asString().unwrapOr("");
        entry.levels = countLevels(json["saved"]);
        entry.hasTokens = hasTokens(json["saved"]);
        return entry;
    }

    std::int64_t createdOf(std::string const& text) {
        auto parsed = matjson::Value::parse(text);
        if (!parsed.isOk() || !parsed.unwrap().isObject()) return 0;
        return static_cast<std::int64_t>(parsed.unwrap()["created"].asInt().unwrapOr(0));
    }

    void prune() {
        auto keep = static_cast<size_t>(std::max<int64_t>(3, Mod::get()->getSettingValue<int64_t>("backup-keep")));
        std::vector<backup::Entry> automatic;
        for (auto& entry : backup::list()) {
            if (entry.valid && (entry.reason == "auto" || entry.reason == "update")) automatic.push_back(entry);
        }
        // list() is newest first: everything past `keep` is deleted
        for (size_t i = keep; i < automatic.size(); i++) backup::remove(automatic[i].file);
    }

    matjson::Value readJsonFile(asp::fs::PathView path) {
        auto text = utils::file::readString(path);
        if (!text.isOk()) return matjson::Value();
        auto parsed = matjson::Value::parse(text.unwrap());
        if (!parsed.isOk()) return matjson::Value();
        return parsed.unwrap();
    }
}

namespace backup {
    std::string folder() {
        return folderPath().string();
    }

    Outcome create(std::string const& reason) {
        auto mod = Mod::get();
        auto dir = folderPath();
        if (!utils::file::createDirectoryAll(dir).isOk()) return { false, "Could not create the backups folder" };

        auto saved = mod->getSaveContainerConst();
        if (!saved.isObject()) saved = matjson::Value::object();
        if (!mod->getSettingValue<bool>("backup-tokens")) {
            for (auto const& key : TOKEN_KEYS) saved.erase(key);
        }

        auto now = nowSeconds();
        auto json = matjson::makeObject({
            { "format", FORMAT },
            { "mod-id", mod->getID() },
            { "version", mod->getVersion().toVString() },
            { "created", static_cast<std::intmax_t>(now) },
            { "created-text", formatTime(now, "%Y-%m-%d %H:%M") },
            { "reason", reason },
        });
        json["saved"] = saved;
        json["settings"] = settingsSnapshot();

        auto base = fmt::format("backup-{}-{}", formatTime(now, "%Y%m%d-%H%M%S"), slug(reason));
        auto name = base + ".json";
        for (int n = 2; utils::file::readString(dir / name).isOk(); n++) {
            name = fmt::format("{}-{}.json", base, n);
        }
        if (!utils::file::writeStringSafe(dir / name, json.dump(2)).isOk()) {
            return { false, "Could not write the backup file" };
        }
        return { true, name };
    }

    std::vector<Entry> list() {
        std::vector<std::pair<std::int64_t, Entry>> found;
        auto files = utils::file::readDirectory(folderPath());
        if (!files.isOk()) return {};
        for (auto const& path : files.unwrap()) {
            auto name = baseName(path);
            if (!safeFileName(name) || name.compare(0, 7, "backup-") != 0) continue;
            auto text = utils::file::readString(path);
            if (!text.isOk()) continue;
            found.emplace_back(createdOf(text.unwrap()), parseEntry(name, text.unwrap()));
        }
        std::sort(found.begin(), found.end(), [](auto const& a, auto const& b) {
            if (a.first != b.first) return a.first > b.first;
            return a.second.file > b.second.file;
        });
        std::vector<Entry> out;
        for (auto& [created, entry] : found) out.push_back(std::move(entry));
        return out;
    }

    Outcome restore(std::string const& file) {
        if (!safeFileName(file)) return { false, "Invalid file name" };
        auto text = utils::file::readString(folderPath() / file);
        if (!text.isOk()) return { false, "Could not read the backup file" };
        auto parsed = matjson::Value::parse(text.unwrap());
        if (!parsed.isOk() || !parsed.unwrap().isObject()) return { false, "The file is not a valid backup" };
        auto json = parsed.unwrap();
        if (!json.contains("saved") || !json["saved"].isObject()) return { false, "The file is not a valid backup" };

        // a safety copy of what is there now, so a restore can be undone
        auto safety = create("before restore");
        if (!safety.ok) return { false, "Safety backup failed: " + safety.text };

        auto mod = Mod::get();
        auto& container = mod->getSaveContainer();
        auto old = container;
        container = json["saved"];
        // a backup made without tokens must not wipe the tokens that are set now
        for (auto const& key : TOKEN_KEYS) {
            if (!container.contains(key) && old.isObject() && old.contains(key)) container[key] = old[key];
        }
        applySettings(json["settings"]);
        mod->saveData();
        return { true, safety.text };
    }

    Outcome remove(std::string const& file) {
        if (!safeFileName(file)) return { false, "Invalid file name" };
        std::error_code ec;
        std::filesystem::remove(std::filesystem::path(folderPath().string()) / file, ec);
        if (ec) return { false, "Could not delete the file" };
        return { true, file };
    }

    std::vector<Source> findOtherCopies() {
        std::vector<Source> out;
        auto dirs = utils::file::readDirectory(dirs::getModsSaveDir());
        if (!dirs.isOk()) return out;
        auto own = Mod::get()->getID();
        for (auto const& path : dirs.unwrap()) {
            auto id = baseName(path);
            if (id == own) continue;
            std::string lower = id;
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return std::tolower(c); });
            if (lower.find("notifier") == std::string::npos) continue;
            auto saved = readJsonFile(path / "saved.json");
            // this mod's own data: per-level keys or a token
            if (!saved.isObject() || (countLevels(saved) == 0 && !hasTokens(saved))) continue;
            out.push_back({ id, fmt::format("{} levels{}", countLevels(saved), hasTokens(saved) ? ", has tokens" : "") });
        }
        return out;
    }

    Outcome importFromCopy(std::string const& modId) {
        if (modId.empty() || modId.find_first_of("/\\") != std::string::npos || modId.find("..") != std::string::npos) {
            return { false, "Invalid mod ID" };
        }
        auto source = dirs::getModsSaveDir() / modId;
        auto saved = readJsonFile(source / "saved.json");
        if (!saved.isObject()) return { false, "No saved data found in that copy" };

        auto safety = create("before import");
        if (!safety.ok) return { false, "Safety backup failed: " + safety.text };

        auto mod = Mod::get();
        auto& container = mod->getSaveContainer();
        // merge: the imported values win, whatever only exists here stays
        for (auto const& [key, value] : saved) container[key] = value;
        applySettings(readJsonFile(source / "settings.json"));
        mod->saveData();
        return { true, safety.text };
    }

    void autoBackup() {
        auto mod = Mod::get();
        auto const& saved = mod->getSaveContainerConst();
        if (!saved.isObject() || saved.size() == 0) return; // fresh install: nothing to protect yet

        auto version = mod->getVersion().toVString();
        auto lastVersion = mod->getSavedValue<std::string>("backup-last-version", "");
        auto lastTime = mod->getSavedValue<int64_t>("backup-last-time", 0);
        auto now = nowSeconds();

        std::string reason;
        if (lastVersion != version) reason = "update";
        else if (now - lastTime >= 24 * 60 * 60) reason = "auto";
        if (reason.empty()) return;

        auto result = create(reason);
        if (!result.ok) {
            log::warn("Automatic backup failed: {}", result.text);
            return;
        }
        mod->setSavedValue<std::string>("backup-last-version", version);
        mod->setSavedValue<int64_t>("backup-last-time", now);
        prune();
    }

    void openFolder() {
        utils::file::createDirectoryAll(folderPath());
        utils::file::openFolder(folderPath());
    }
}

$on_mod(Loaded) {
    backup::autoBackup();
}
