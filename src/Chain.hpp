#pragma once

#include <Geode/Geode.hpp>
#include <string>
#include <vector>

class GJGameLevel;
class PlayLayer;

namespace cfg {
    std::string levelKey(GJGameLevel* level);

    struct LevelConfig {
        bool enabled = false;
        bool runMode = false;
        int minRun = 0;
        std::vector<bool> rowOn;
        std::vector<int> rowMin;
    };

    LevelConfig load(std::string const& key, size_t rows);
    void save(std::string const& key, LevelConfig const& config);

    bool rowEnabled(std::string const& key, size_t row);
    int rowMinimum(std::string const& key, size_t row);

    // ---- Attempts (shared across copies of the same level) ----
    int  savedAttempts(std::string const& key);
    void setSavedAttempts(std::string const& key, int attempts);

    // ---- Playtime ----
    void   resetTodayIfNewDay();
    double sessionPlaytime();          // seconds since this game session started
    double totalPlaytime();            // all time
    double todayPlaytime();            // today
    void   addPlaytime(double seconds); // call every frame while in a level

    enum class Service { Telegram, Discord };

    std::string token(Service service);
    void setToken(Service service, std::string const& token);
    std::string chatID(Service service);
    void setChatID(Service service, std::string const& id);
    bool serviceEnabled(Service service);
    void setServiceEnabled(Service service, bool enabled);
    bool serviceReady(Service service);

    std::string playerName();
    std::string formatPercent(double value);
    double displayedPercent(double value);

    using Vars = std::vector<std::pair<std::string, std::string>>;
    std::string fillTemplate(std::string text, Vars const& vars);

    template <class T>
    T setting(std::string_view key) {
        return geode::Mod::get()->getSettingValue<T>(key);
    }
}

struct StartPosInfo {
    std::vector<double> percents;
    size_t activeRow = 0;
};
StartPosInfo collectStartPositions(PlayLayer* layer);