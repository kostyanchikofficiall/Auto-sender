#pragma once

#include "Chain.hpp"

#include <string>
#include <utility>
#include <vector>

namespace history {
    struct Counts {
        int session = 0;
        int total = 0;
    };

    Counts record(std::string const& levelKey, int start, int end);

    std::optional<std::vector<chain::Run>> cover(std::string const& levelKey, int minLength, int target);

    void reset(std::string const& levelKey);

    // ---- Editor ----
    std::vector<std::pair<chain::Run, int>> list(std::string const& levelKey);
    void addRun(std::string const& levelKey, int start, int end, int count = 1);
    void removeRun(std::string const& levelKey, int start, int end);
}