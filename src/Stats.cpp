#include "Stats.hpp"
#include "Config.hpp"

#include <Geode/Geode.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <vector>

using namespace geode::prelude;

namespace {
    using Clock = std::chrono::steady_clock;

    constexpr double SAVE_INTERVAL = 30.0; // seconds of counted time between disk writes
    constexpr double MAX_FRAME = 0.5;      // a single frame never adds more than this

    // the game was (practically) just launched when the mod loads
    Clock::time_point const s_launch = Clock::now();
    Clock::time_point s_levelStart = s_launch;

    std::string lvl(std::string const& key, std::string_view suffix) {
        return fmt::format("lvl-{}-{}", key, suffix);
    }

    template <class T>
    T savedOr(std::string const& key, T fallback) {
        auto mod = Mod::get();
        if (!mod->hasSavedValue(key)) return fallback;
        return mod->getSavedValue<T>(key);
    }

    // yyyymmdd in local time
    int currentDay() {
        std::time_t t = std::time(nullptr);
        std::tm tm{};
#ifdef GEODE_IS_WINDOWS
        localtime_s(&tm, &t);
#else
        localtime_r(&t, &tm);
#endif
        return (tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday;
    }

    struct Tracker {
        bool active = false;
        std::string key;
        double total = 0.0;  // tracked seconds, all time (without the manual bonus)
        double today = 0.0;
        int day = 0;
        Clock::time_point last;
        double sinceSave = 0.0;
        double sinceDayCheck = 0.0;
    };
    Tracker s_tracker;

    void loadTracker(Tracker& t, std::string const& key) {
        t.key = key;
        t.total = savedOr<double>(lvl(key, "pt-total"), 0.0);
        t.day = currentDay();
        int savedDay = savedOr<int>(lvl(key, "pt-day"), 0);
        t.today = savedDay == t.day ? savedOr<double>(lvl(key, "pt-today"), 0.0) : 0.0;
        t.sinceSave = 0.0;
        t.sinceDayCheck = 0.0;
    }

    void storeTracker(Tracker const& t) {
        auto mod = Mod::get();
        mod->setSavedValue<double>(lvl(t.key, "pt-total"), t.total);
        mod->setSavedValue<int>(lvl(t.key, "pt-day"), t.day);
        mod->setSavedValue<double>(lvl(t.key, "pt-today"), t.today);
    }

    void writeToDisk() {
        // so that a crash does not lose the tracked time
        (void)Mod::get()->saveData();
    }

    // Attempts made since the first entry into the level today.
    int64_t attemptsToday(std::string const& key, int real) {
        auto mod = Mod::get();
        int day = currentDay();
        if (savedOr<int>(lvl(key, "att-day"), 0) != day) {
            mod->setSavedValue<int>(lvl(key, "att-day"), day);
            mod->setSavedValue<int>(lvl(key, "att-base"), real);
            return 0;
        }
        int base = savedOr<int>(lvl(key, "att-base"), real);
        if (real < base) {
            // the counter went backwards (level was reset or replaced)
            base = real;
            mod->setSavedValue<int>(lvl(key, "att-base"), base);
        }
        return static_cast<int64_t>(real) - base;
    }

    int64_t seconds(double value) {
        return static_cast<int64_t>(std::llround(std::max(0.0, value)));
    }

    int64_t since(Clock::time_point from) {
        return std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - from).count();
    }
}

namespace stats {
    int bonusAttempts(std::string const& key) {
        return std::max(0, savedOr<int>(lvl(key, "att-bonus"), 0));
    }

    void setBonusAttempts(std::string const& key, int value) {
        Mod::get()->setSavedValue<int>(lvl(key, "att-bonus"), std::max(0, value));
    }

    int64_t bonusPlaytime(std::string const& key) {
        return seconds(savedOr<double>(lvl(key, "pt-bonus"), 0.0));
    }

    void setBonusPlaytime(std::string const& key, int64_t value) {
        Mod::get()->setSavedValue<double>(lvl(key, "pt-bonus"), static_cast<double>(std::max<int64_t>(0, value)));
    }

    void enter(std::string const& key, int realAttempts) {
        if (s_tracker.active && s_tracker.key != key) flush();
        loadTracker(s_tracker, key);
        s_tracker.active = true;
        s_tracker.last = Clock::now();
        s_levelStart = Clock::now();
        attemptsToday(key, realAttempts); // fixes today's baseline
    }

    void tick(std::string const& key, bool counting) {
        auto now = Clock::now();
        if (!s_tracker.active || s_tracker.key != key) {
            if (s_tracker.active) flush();
            loadTracker(s_tracker, key);
            s_tracker.active = true;
            s_tracker.last = now;
            return;
        }

        double dt = std::chrono::duration<double>(now - s_tracker.last).count();
        s_tracker.last = now;
        if (!counting || dt <= 0.0) return;
        dt = std::min(dt, MAX_FRAME);

        s_tracker.sinceDayCheck += dt;
        if (s_tracker.sinceDayCheck >= 1.0) {
            s_tracker.sinceDayCheck = 0.0;
            int day = currentDay();
            if (day != s_tracker.day) {
                s_tracker.day = day;
                s_tracker.today = 0.0; // midnight passed
            }
        }

        s_tracker.total += dt;
        s_tracker.today += dt;
        s_tracker.sinceSave += dt;
        if (s_tracker.sinceSave >= SAVE_INTERVAL) {
            s_tracker.sinceSave = 0.0;
            storeTracker(s_tracker);
            writeToDisk();
        }
    }

    void flush() {
        if (!s_tracker.active) return;
        storeTracker(s_tracker);
        s_tracker.sinceSave = 0.0;
        writeToDisk();
    }

    Snapshot snapshot(std::string const& key, int realAttempts) {
        Snapshot s;
        s.attemptsReal = realAttempts;
        s.attemptsBonus = bonusAttempts(key);
        s.attemptsTotal = s.attemptsReal + s.attemptsBonus;
        s.attemptsToday = attemptsToday(key, realAttempts);

        double total = 0.0, today = 0.0;
        if (s_tracker.active && s_tracker.key == key) {
            total = s_tracker.total;
            today = s_tracker.today;
        }
        else {
            Tracker t;
            loadTracker(t, key);
            total = t.total;
            today = t.today;
        }
        s.playtime = bonusPlaytime(key) + seconds(total);
        s.playtimeToday = seconds(today);

        bool perLevel = cfg::setting<bool>("session-per-level");
        s.session = since(perLevel ? s_levelStart : s_launch);
        return s;
    }

    std::string duration(int64_t value) {
        if (value < 0) value = 0;
        int64_t hours = value / 3600;
        int64_t minutes = (value % 3600) / 60;
        if (value < 60) return fmt::format("{}s", value);
        if (hours > 0) return fmt::format("{}h {:02}m", hours, minutes);
        return fmt::format("{}m", minutes);
    }

    std::string line(Snapshot const& s) {
        bool showToday = cfg::setting<bool>("show-today");

        std::vector<std::pair<std::string, std::string>> parts; // label, value
        if (cfg::setting<bool>("show-attempts")) {
            auto text = fmt::format("{}", s.attemptsTotal);
            if (showToday) text += fmt::format(" (+{} today)", s.attemptsToday);
            parts.push_back({ "attempts", text });
        }
        if (cfg::setting<bool>("show-playtime")) {
            auto text = duration(s.playtime);
            if (showToday) text += fmt::format(" (+{} today)", duration(s.playtimeToday));
            parts.push_back({ "playtime", text });
        }
        if (cfg::setting<bool>("show-session-time")) {
            parts.push_back({ "session", duration(s.session) });
        }

        std::string out;
        for (size_t i = 0; i < parts.size(); i++) {
            auto label = parts[i].first;
            if (i == 0 && !label.empty()) label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
            if (i) out += ", ";
            out += label + ": " + parts[i].second;
        }
        return out;
    }
}
