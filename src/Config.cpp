#include "Config.hpp"

#include <Geode/binding/GJGameLevel.hpp>
#include <Geode/binding/GameManager.hpp>
#include <Geode/binding/PlayLayer.hpp>
#include <Geode/binding/StartPosObject.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>

using namespace geode::prelude;

namespace {
    uint64_t fnv1a(std::string_view text) {
        uint64_t hash = 1469598103934665603ull;
        for (unsigned char c : text) {
            hash ^= c;
            hash *= 1099511628211ull;
        }
        return hash;
    }

    std::string lvl(std::string const& key, std::string_view suffix) {
        return fmt::format("lvl-{}-{}", key, suffix);
    }

    template <class T>
    T savedOr(std::string const& key, T fallback) {
        auto mod = Mod::get();
        if (!mod->hasSavedValue(key)) return fallback;
        return mod->getSavedValue<T>(key);
    }

    void replaceAll(std::string& text, std::string_view from, std::string const& to) {
        if (from.empty()) return;
        size_t pos = 0;
        while ((pos = text.find(from, pos)) != std::string::npos) {
            text.replace(pos, from.size(), to);
            pos += to.size();
        }
    }

    int decimalPlaces() {
        if (!cfg::setting<bool>("show-decimals")) return 0;
        return static_cast<int>(std::clamp<int64_t>(cfg::setting<int64_t>("decimal-places"), 1, 4));
    }

    std::string todayString() {
        auto now = std::chrono::system_clock::now();
        std::time_t t = std::chrono::system_clock::to_time_t(now);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &t);
#else
        localtime_r(&t, &tm);
#endif
        return fmt::format("{:04d}-{:02d}-{:02d}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    }

    constexpr char const* KEY_TOTAL_PLAYTIME = "playtime-total";
    constexpr char const* KEY_TODAY_PLAYTIME = "playtime-today";
    constexpr char const* KEY_TODAY_DATE     = "playtime-today-date";

    double s_sessionStart = 0.0;

    double steadyNow() {
        return std::chrono::duration<double>(
            std::chrono::steady_clock::now().time_since_epoch()
        ).count();
    }

    void ensureSession() {
        if (s_sessionStart == 0.0) s_sessionStart = steadyNow();
    }
}

namespace cfg {
    std::string levelKey(GJGameLevel* level) {
        if (!level) return "unknown";
        int id = level->m_levelID.value();
        if (id > 0) return fmt::format("{}", id);
        return fmt::format("local{:x}", fnv1a(std::string(level->m_levelName)));
    }

    LevelConfig load(std::string const& key, size_t rows) {
        LevelConfig config;
        config.enabled = savedOr<bool>(lvl(key, "on"), setting<bool>("default-enabled"));
        config.runMode = savedOr<bool>(lvl(key, "step-mode"), setting<bool>("run-progress-enabled"));
        config.minRun = savedOr<int>(
            lvl(key, "step-min"), static_cast<int>(setting<int64_t>("minimum-run-progress"))
        );
        for (size_t i = 0; i < rows; i++) {
            config.rowOn.push_back(rowEnabled(key, i));
            config.rowMin.push_back(rowMinimum(key, i));
        }
        return config;
    }

    void save(std::string const& key, LevelConfig const& config) {
        auto mod = Mod::get();
        mod->setSavedValue<bool>(lvl(key, "on"), config.enabled);
        mod->setSavedValue<bool>(lvl(key, "step-mode"), config.runMode);
        mod->setSavedValue<int>(lvl(key, "step-min"), std::clamp(config.minRun, 0, 100));
        for (size_t i = 0; i < config.rowOn.size(); i++) {
            mod->setSavedValue<bool>(lvl(key, fmt::format("sp{}-on", i)), config.rowOn[i]);
        }
        for (size_t i = 0; i < config.rowMin.size(); i++) {
            mod->setSavedValue<int>(lvl(key, fmt::format("sp{}-min", i)), std::clamp(config.rowMin[i], 0, 100));
        }
    }

    bool rowEnabled(std::string const& key, size_t row) {
        return savedOr<bool>(lvl(key, fmt::format("sp{}-on", row)), true);
    }

    int rowMinimum(std::string const& key, size_t row) {
        return savedOr<int>(
            lvl(key, fmt::format("sp{}-min", row)), static_cast<int>(setting<int64_t>("default-min"))
        );
    }

    // ---- Attempts ----
    int savedAttempts(std::string const& key) {
        return savedOr<int>(lvl(key, "attempts"), 0);
    }

    void setSavedAttempts(std::string const& key, int attempts) {
        Mod::get()->setSavedValue<int>(lvl(key, "attempts"), std::max(0, attempts));
    }

    // ---- Playtime ----
    void resetTodayIfNewDay() {
        auto mod = Mod::get();
        std::string today = todayString();
        std::string stored = mod->getSavedValue<std::string>(KEY_TODAY_DATE, "");
        if (stored != today) {
            mod->setSavedValue<std::string>(KEY_TODAY_DATE, today);
            mod->setSavedValue<double>(KEY_TODAY_PLAYTIME, 0.0);
        }
    }

    double sessionPlaytime() {
        ensureSession();
        return steadyNow() - s_sessionStart;
    }

    double totalPlaytime() {
        return Mod::get()->getSavedValue<double>(KEY_TOTAL_PLAYTIME, 0.0);
    }

    double todayPlaytime() {
        return Mod::get()->getSavedValue<double>(KEY_TODAY_PLAYTIME, 0.0);
    }

    void addPlaytime(double seconds) {
        if (seconds <= 0.0) return;
        ensureSession();
        resetTodayIfNewDay();
        auto mod = Mod::get();
        mod->setSavedValue<double>(KEY_TOTAL_PLAYTIME, totalPlaytime() + seconds);
        mod->setSavedValue<double>(KEY_TODAY_PLAYTIME, todayPlaytime() + seconds);
    }

    // ---- Services ----
    std::string token(Service service) {
        return savedOr<std::string>(service == Service::Telegram ? "bot-token" : "discord-token", "");
    }

    void setToken(Service service, std::string const& value) {
        Mod::get()->setSavedValue<std::string>(service == Service::Telegram ? "bot-token" : "discord-token", value);
    }

    std::string chatID(Service service) {
        if (service == Service::Telegram) return setting<std::string>("chat-id");
        return savedOr<std::string>("discord-channel", "");
    }

    void setChatID(Service service, std::string const& id) {
        if (service == Service::Telegram) Mod::get()->setSettingValue<std::string>("chat-id", id);
        else Mod::get()->setSavedValue<std::string>("discord-channel", id);
    }

    bool serviceEnabled(Service service) {
        return setting<bool>(service == Service::Telegram ? "telegram-enabled" : "discord-enabled");
    }

    void setServiceEnabled(Service service, bool enabled) {
        Mod::get()->setSettingValue<bool>(service == Service::Telegram ? "telegram-enabled" : "discord-enabled", enabled);
    }

    bool serviceReady(Service service) {
        return serviceEnabled(service) && !token(service).empty() && !chatID(service).empty();
    }

    std::string playerName() {
        auto nick = setting<std::string>("nickname");
        auto first = nick.find_first_not_of(" \t");
        if (first != std::string::npos) {
            return nick.substr(first, nick.find_last_not_of(" \t") - first + 1);
        }
        std::string name = GameManager::get()->m_playerName;
        return name.empty() ? "Player" : name;
    }

    double displayedPercent(double value) {
        value = std::clamp(value, 0.0, 100.0);
        int places = decimalPlaces();
        if (places == 0) return std::floor(value);
        double scale = std::pow(10.0, places);
        return std::round(value * scale) / scale;
    }

    std::string formatPercent(double value) {
        int places = decimalPlaces();
        double shown = displayedPercent(value);
        if (places == 0) return fmt::format("{}", static_cast<int>(shown));
        return fmt::format("{:.{}f}", shown, places);
    }

    std::string fillTemplate(std::string text, Vars const& vars) {
        for (auto const& [name, value] : vars) {
            replaceAll(text, "{" + name + "}", value);
        }
        return text;
    }
}

StartPosInfo collectStartPositions(PlayLayer* layer) {
    StartPosInfo info;
    if (!layer || !layer->m_startPosObjects) return info;

    std::vector<StartPosObject*> objects;
    for (auto obj : CCArrayExt<StartPosObject*>(layer->m_startPosObjects)) {
        if (obj) objects.push_back(obj);
    }
    std::stable_sort(objects.begin(), objects.end(), [](StartPosObject* a, StartPosObject* b) {
        return a->getPositionX() < b->getPositionX();
    });

    float length = layer->m_levelLength;
    for (size_t i = 0; i < objects.size(); i++) {
        double percent = length > 0.f ? objects[i]->getPositionX() / length * 100.0 : 0.0;
        info.percents.push_back(std::clamp(percent, 0.0, 100.0));
        if (objects[i] == layer->m_startPosObject) {
            info.activeRow = i + 1;
        }
    }
    return info;
}