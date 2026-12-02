#pragma once

#include "Chain.hpp"

#include <string>

namespace history {
    struct Counts {
        int session = 0; // since the game was launched
        int total = 0;   // all time, this level
    };

    // Records a run (whole percents) and returns how many times this exact run
    // has been recorded: this session and in total.
    Counts record(std::string const& levelKey, int start, int end);

    // Shortest chain of recorded runs covering 0% .. `target`%.
    std::optional<std::vector<chain::Run>> cover(std::string const& levelKey, int minLength, int target);

    // Forgets all recorded runs of the level (session counters too).
    void reset(std::string const& levelKey);
}
