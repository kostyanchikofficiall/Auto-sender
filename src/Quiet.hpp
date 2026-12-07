#pragma once

// Quiet hours: at the chosen time of day small runs can be skipped, saved for later or sent
// without a notification sound. Wins, progs and new bests are never skipped.
#include "Notify.hpp"

namespace quiet {
    // Is it quiet time right now (the setting is on and the time of day is inside the interval)?
    bool active();

    enum class Action { Send, Silent, Skip, Save };

    // What to do with one destination. `ruleQuiet`: the choice of the rule (0 = the global mode),
    // `plainRun`: a plain death / run, not a win, prog or new best.
    Action decide(int ruleQuiet, bool plainRun);

    // Remembers a small run for a destination until the quiet time is over (kept in memory only).
    void save(notify::Target const& target, int start, int end);

    // Call about once a second: sends the saved runs when the quiet time is over.
    void tick();
}
