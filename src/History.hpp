#pragma once

#include "Chain.hpp"

#include <string>
#include <vector>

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

    struct Entry {
        int start = 0;
        int end = 0;
        int count = 0;
    };

    // All recorded runs of the level (all time), sorted by start, then end.
    std::vector<Entry> list(std::string const& levelKey);

    // Runs recorded since the game was launched (this session), sorted by start, then end.
    std::vector<Entry> sessionRuns(std::string const& levelKey);

    // Replaces the run history of the level. Invalid rows (not 0 <= start < end <= 100,
    // or count <= 0) are dropped, equal runs are merged. Session counters are trimmed to match.
    void replace(std::string const& levelKey, std::vector<Entry> const& entries);

    // Forgets all recorded runs of the level (session counters too).
    void reset(std::string const& levelKey);
}
