#pragma once

#include <string>

// Builds the caption of a run / death / completion message from the user's templates.
// Used by the game hooks and by the preview in the mod window.
namespace message {
    struct Info {
        std::string key;       // level key (history, stats)
        std::string level;     // level name
        int startInt = 0;
        int endInt = 0;
        std::string startText; // as displayed (decimals setting)
        std::string endText;
        bool completed = false;
        bool fromZero = false; // normal mode, no start position
        bool isProg = false;   // completed in several runs (see runsText / progCount)
        std::string runsText;  // "0-34, 25-76, 50-100" (or just "start-end")
        int progCount = 1;
        int countSession = 1;  // how many times this exact run happened this session / all time
        int countTotal = 1;
        int attemptsReal = 0;  // attempts reported by the game
        int previousBest = -1; // best percent from 0% before this run (-1 = unknown)
    };

    std::string build(Info const& info);
}
