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

    // Summary after a completion (attempts, time, records, furthest percent, deaths). `html` = Telegram.
    std::string summary(
        std::string const& key, std::string const& levelName, int attemptsReal, int bestBefore, bool html
    );
}
