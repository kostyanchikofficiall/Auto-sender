#pragma once

// Pure logic for "runs of this session" reports and "25%+ x3" counters.
// No Geode dependencies, so it can be unit-tested.

#include "History.hpp"

#include <algorithm>
#include <charconv>
#include <map>
#include <string>
#include <vector>

namespace today {
    enum class Style { Plain, Telegram, Discord };

    // "25, 50 75;100" -> {25, 50, 75, 100}: sorted, unique, 1..100
    inline std::vector<int> parseThresholds(std::string const& text) {
        std::vector<int> out;
        size_t i = 0;
        while (i < text.size()) {
            if (text[i] < '0' || text[i] > '9') { i++; continue; }
            size_t j = i;
            while (j < text.size() && text[j] >= '0' && text[j] <= '9') j++;
            int value = 0;
            auto r = std::from_chars(text.data() + i, text.data() + j, value);
            if (r.ec == std::errc() && value >= 1 && value <= 100) out.push_back(value);
            i = j;
        }
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }

    inline std::string joinThresholds(std::vector<int> const& values) {
        std::string out;
        for (auto v : values) {
            if (!out.empty()) out += ", ";
            out += std::to_string(v);
        }
        return out;
    }

    // "25%+ x3, 50%+ x1": how many runs from 0% reached each threshold.
    // Only thresholds that the current run (`currentEnd`) reached are listed.
    inline std::string thresholdLine(
        std::vector<history::Entry> const& runs, std::vector<int> const& thresholds, int currentEnd
    ) {
        std::string out;
        for (int t : thresholds) {
            if (currentEnd < t) continue;
            int count = 0;
            for (auto const& r : runs) {
                if (r.start == 0 && r.end >= t) count += r.count;
            }
            if (count <= 0) continue;
            if (!out.empty()) out += ", ";
            out += std::to_string(t) + "%+ x" + std::to_string(count);
        }
        return out;
    }

    inline std::string underline(std::string const& text, Style style) {
        switch (style) {
            case Style::Telegram: return "<u>" + text + "</u>";
            case Style::Discord: return "__" + text + "__";
            default: return text;
        }
    }

    // Runs grouped by start, the longest (highest end) run of each group underlined:
    //   From 0
    //   6%, 27%, 29% x2, 72%
    //   From 10%
    //   10-82, 10-97
    // Runs shorter than `minLength` percent are left out. Empty string if nothing is left.
    inline std::string format(std::vector<history::Entry> const& runs, int minLength, Style style) {
        std::map<int, std::vector<history::Entry>> groups;
        for (auto const& r : runs) {
            if (r.count <= 0 || r.end - r.start < minLength) continue;
            groups[r.start].push_back(r);
        }

        std::string out;
        for (auto& [start, list] : groups) {
            std::sort(list.begin(), list.end(), [](auto const& a, auto const& b) { return a.end < b.end; });
            if (!out.empty()) out += "\n";
            out += start == 0 ? "From 0" : "From " + std::to_string(start) + "%";
            out += "\n";
            for (size_t i = 0; i < list.size(); i++) {
                auto const& r = list[i];
                std::string item = start == 0
                    ? std::to_string(r.end) + "%"
                    : std::to_string(r.start) + "-" + std::to_string(r.end);
                if (r.count > 1) item += " x" + std::to_string(r.count);
                if (i + 1 == list.size()) item = underline(item, style); // best run of the group
                if (i) out += ", ";
                out += item;
            }
        }
        return out;
    }
}
