#pragma once

#include <Geode/utils/function.hpp>
#include <string>

// Text reports (no screenshot): runs of this session, and the summary after beating a level.
namespace report {
    // Runs of this level since the game was launched, grouped by start, best run underlined.
    // Returns false (and sends nothing) if no run is long enough. The callback runs when sent.
    bool sendToday(
        std::string const& key, std::string const& levelName, int minLength,
        geode::Function<void(bool, std::string)> callback
    );

    // Summary after a completion (attempts, time, records, deaths from 0%). `html` = Telegram.
    std::string summary(
        std::string const& key, std::string const& levelName, int attemptsReal, int bestBefore, bool html
    );

    struct BeatInfo {
        bool beaten = false;
        int count = 0;
        std::string runs; // "0-27, 24-46, ..."
        std::string text; // one line for the window
    };
    // How many runs it took to beat the level (from the recorded runs).
    BeatInfo beatInfo(std::string const& key);
    // Sends the "beat in N runs" message (no screenshot). Calls back with an error if not beaten.
    void sendBeat(
        std::string const& key, std::string const& levelName, int attemptsReal,
        geode::Function<void(bool, std::string)> callback
    );
}
