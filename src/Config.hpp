#pragma once

#include <Geode/Geode.hpp>
#include <string>
#include <vector>

class GJGameLevel;
class PlayLayer;

// Per-level and global configuration.
// Per-level values are stored as saved values ("lvl-<key>-...").
// Global defaults come from the mod settings (mod.json).
namespace cfg {
    // Stable key for a level: online ID, or a hash of the name for local/editor levels.
    std::string levelKey(GJGameLevel* level);

    struct LevelConfig {
        bool enabled = false;
        bool runMode = false; // false = Start positions, true = Minimum run progress
        int minRun = 0;       // minimum run length, %
        // index 0 = from 0%, index i = i-th start position (sorted by X)
        std::vector<bool> rowOn;
        std::vector<int> rowMin;
    };

    // rows = 1 + number of start positions in the level
    LevelConfig load(std::string const& key, size_t rows);
    void save(std::string const& key, LevelConfig const& config);

    bool rowEnabled(std::string const& key, size_t row);
    int rowMinimum(std::string const& key, size_t row);

    enum class Service { Telegram, Discord };

    std::string token(Service service);
    void setToken(Service service, std::string const& token);
    std::string chatID(Service service);
    // The channel field may hold several channels separated by commas, spaces or semicolons.
    std::vector<std::string> splitChats(std::string const& text);
    std::vector<std::string> chatIDs(Service service);
    void setChatID(Service service, std::string const& id);
    bool serviceEnabled(Service service);
    void setServiceEnabled(Service service, bool enabled);
    // enabled in the settings AND token + channel are filled in
    bool serviceReady(Service service);

    // The hashtag of one level (falls back to the old global setting until it is saved for the level).
    std::string hashtag(std::string const& levelKey);
    void setHashtag(std::string const& levelKey, std::string const& text);

    std::string playerName();
    std::string formatPercent(double value);
    // Value used for threshold comparisons, matching what is displayed.
    double displayedPercent(double value);

    using Vars = std::vector<std::pair<std::string, std::string>>;
    // Replaces {name} placeholders with the given values.
    std::string fillTemplate(std::string text, Vars const& vars);

    template <class T>
    T setting(std::string_view key) {
        return geode::Mod::get()->getSettingValue<T>(key);
    }
}

// Start positions of the current level, sorted by X.
struct StartPosInfo {
    std::vector<double> percents; // percent of each start position (row 1..n)
    size_t activeRow = 0;         // 0 = no start position
};
StartPosInfo collectStartPositions(PlayLayer* layer);
