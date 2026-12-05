#pragma once

// Pure logic for run history ("progs"). No Geode dependencies, so it can be unit-tested.

#include <algorithm>
#include <cstdio>
#include <charconv>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace chain {
    struct Run {
        int start = 0;
        int end = 0;
    };

    // (start %, end %) -> how many times that run was recorded
    using History = std::map<std::pair<int, int>, int>;

    // Format: "start-end:count;start-end:count;..."
    inline History parse(std::string const& text) {
        History history;
        size_t pos = 0;
        while (pos < text.size()) {
            size_t next = text.find(';', pos);
            if (next == std::string::npos) next = text.size();
            auto part = text.substr(pos, next - pos);
            pos = next + 1;

            // "start-end:count"
            int s = 0, e = 0, c = 0;
            auto const* it = part.data();
            auto const* end = part.data() + part.size();
            auto r1 = std::from_chars(it, end, s);
            if (r1.ec != std::errc() || r1.ptr == end || *r1.ptr != '-') continue;
            auto r2 = std::from_chars(r1.ptr + 1, end, e);
            if (r2.ec != std::errc() || r2.ptr == end || *r2.ptr != ':') continue;
            auto r3 = std::from_chars(r2.ptr + 1, end, c);
            if (r3.ec != std::errc()) continue;
            if (c > 0 && s >= 0 && e <= 100 && s < e) {
                history[{ s, e }] += c;
            }
        }
        return history;
    }

    inline std::string serialize(History const& history) {
        std::string out;
        for (auto const& [run, count] : history) {
            out += std::to_string(run.first) + "-" + std::to_string(run.second) + ":" + std::to_string(count) + ";";
        }
        return out;
    }

    // Shortest chain of recorded runs that covers 0% up to at least `target`%
    // (runs may overlap or touch). Runs reaching 100% are not used here: the run
    // that completed the level is added by the caller. Runs shorter than `minLength`
    // are ignored. Returns nullopt if there is no such chain. target 0 -> empty chain.
    inline std::optional<std::vector<Run>> cover(History const& history, int minLength, int target) {
        std::vector<Run> result;
        int reached = 0;
        while (reached < target) {
            int bestEnd = reached;
            Run best;
            for (auto const& [run, count] : history) {
                int s = run.first, e = run.second;
                if (e >= 100 || e - s < minLength) continue;
                if (s <= reached && e > bestEnd) {
                    bestEnd = e;
                    best = { s, e };
                }
            }
            if (bestEnd <= reached) return std::nullopt;
            result.push_back(best);
            reached = bestEnd;
        }
        return result;
    }

    // How the level was beaten: the fewest recorded runs that lead from 0% to a run ending at 100%.
    // `runs` includes the final run. If there is no such chain, `stuckAt` is the furthest percent
    // that can be reached from 0% with the recorded runs (the gap starts there).
    struct Beat {
        bool beaten = false;
        bool anyFinish = false; // some run ending at 100% is recorded
        std::vector<Run> runs;
        int stuckAt = 0;
    };

    inline Beat beat(History const& history, int minLength) {
        Beat out;
        int lowestFinishStart = 101;
        for (auto const& [run, count] : history) {
            if (run.second < 100) continue;
            out.anyFinish = true;
            lowestFinishStart = std::min(lowestFinishStart, run.first);
            auto chain = cover(history, minLength, run.first);
            if (!chain) continue;
            if (!out.beaten || chain->size() + 1 < out.runs.size()) {
                out.beaten = true;
                out.runs = *chain;
                out.runs.push_back({ run.first, run.second });
            }
        }
        if (!out.beaten && out.anyFinish) {
            int reached = 0;
            while (true) {
                int bestEnd = reached;
                for (auto const& [run, count] : history) {
                    int s = run.first, e = run.second;
                    if (e >= 100 || e - s < minLength) continue;
                    if (s <= reached && e > bestEnd) bestEnd = e;
                }
                if (bestEnd <= reached) break;
                reached = bestEnd;
            }
            out.stuckAt = reached;
        }
        return out;
    }

    inline std::string describe(std::vector<Run> const& runs) {
        std::string out;
        for (size_t i = 0; i < runs.size(); i++) {
            if (i) out += ", ";
            out += std::to_string(runs[i].start) + "-" + std::to_string(runs[i].end);
        }
        return out;
    }
}
