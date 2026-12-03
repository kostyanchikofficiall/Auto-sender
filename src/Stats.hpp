#pragma once

#include <cstdint>
#include <string>

// Per-level attempts and playtime: manual bonuses (old copy of the level),
// "today" counters (local midnight) and session time.
namespace stats {
    struct Snapshot {
        int64_t attemptsReal = 0;   // what the game reports for this level
        int64_t attemptsBonus = 0;  // entered by hand (attempts from an old copy)
        int64_t attemptsTotal = 0;  // real + bonus
        int64_t attemptsToday = 0;
        int64_t playtime = 0;       // seconds, tracked + bonus
        int64_t playtimeToday = 0;  // seconds
        int64_t session = 0;        // seconds
    };

    // manual bonuses (stored per level)
    int bonusAttempts(std::string const& levelKey);
    void setBonusAttempts(std::string const& levelKey, int value);
    int64_t bonusPlaytime(std::string const& levelKey); // seconds
    void setBonusPlaytime(std::string const& levelKey, int64_t seconds);

    // Called once when a level is entered (before the first attempt is counted).
    void enter(std::string const& levelKey, int realAttempts);
    // Called every frame from PlayLayer::update. Time is added only when `counting` is true.
    void tick(std::string const& levelKey, bool counting);
    // Writes the tracked time to disk (level exit).
    void flush();

    Snapshot snapshot(std::string const& levelKey, int realAttempts);

    // "29h 05m" / "12m"
    std::string duration(int64_t seconds);
    // "Attempts: 9182 (+391 today), playtime: 29h 05m (+3h 39m today)" or "" if everything is off
    std::string line(Snapshot const& snapshot);
}
