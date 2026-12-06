#pragma once

// Routing of runs to different channels (v7.0.0 alpha). Pure logic: no Geode includes here.
#include <algorithm>
#include <charconv>
#include <string>
#include <vector>

namespace notify { struct Target; }

namespace routes {
    enum Kind { AnyKind = 0, Death = 1, Beat = 2, Prog = 3, Record = 4 };
    enum Origin { AnyOrigin = 0, FromZero = 1, NotFromZero = 2 };

    struct Rule {
        bool on = true;
        bool telegram = true;   // false = Discord
        int kind = AnyKind;
        int origin = FromZero;
        int min = 25;           // end percent, inclusive
        int max = 100;
        bool more = false;      // also keep checking the next rules after this one matched
        std::string target;     // Telegram: "chatId" or "chatId#topicId"; Discord: channel id
    };

    struct Run {
        int kind = Death;
        bool fromZero = true;
        int end = 0;
        int length = 0;
    };

    inline bool matches(Rule const& rule, Run const& run) {
        if (!rule.on || rule.target.empty()) return false;
        if (rule.kind != AnyKind && rule.kind != run.kind) return false;
        if (rule.origin == FromZero && !run.fromZero) return false;
        if (rule.origin == NotFromZero && run.fromZero) return false;
        return run.end >= rule.min && run.end <= rule.max;
    }

    struct Hit {
        bool telegram;
        std::string target;
    };

    // The channels a run goes to: the first matching rule, plus the next ones while `more` is set.
    inline std::vector<Hit> match(std::vector<Rule> const& rules, Run const& run) {
        std::vector<Hit> out;
        for (auto const& rule : rules) {
            if (!matches(rule, run)) continue;
            Hit hit{ rule.telegram, rule.target };
            bool dup = std::any_of(out.begin(), out.end(), [&](Hit const& h) {
                return h.telegram == hit.telegram && h.target == hit.target;
            });
            if (!dup) out.push_back(std::move(hit));
            if (!rule.more) break;
        }
        return out;
    }

    // "on|service|kind|origin|min|max|more|target" rules joined with ';'
    inline std::string serialize(std::vector<Rule> const& rules) {
        std::string out;
        for (auto const& r : rules) {
            if (!out.empty()) out += ';';
            out += std::to_string(r.on) + '|' + (r.telegram ? "t" : "d") + '|' + std::to_string(r.kind) + '|'
                + std::to_string(r.origin) + '|' + std::to_string(r.min) + '|' + std::to_string(r.max) + '|'
                + std::to_string(r.more) + '|' + r.target;
        }
        return out;
    }

    inline std::vector<Rule> parse(std::string const& text) {
        std::vector<Rule> out;
        size_t pos = 0;
        while (pos <= text.size()) {
            auto end = text.find(';', pos);
            if (end == std::string::npos) end = text.size();
            auto line = text.substr(pos, end - pos);
            pos = end + 1;
            if (line.empty()) continue;

            std::vector<std::string> parts;
            size_t p = 0;
            for (int i = 0; i < 7; i++) {
                auto bar = line.find('|', p);
                if (bar == std::string::npos) break;
                parts.push_back(line.substr(p, bar - p));
                p = bar + 1;
            }
            if (parts.size() != 7) continue;
            parts.push_back(line.substr(p));

            auto num = [](std::string const& s, int fallback) {
                int v = fallback;
                std::from_chars(s.data(), s.data() + s.size(), v);
                return v;
            };
            Rule r;
            r.on = num(parts[0], 1) != 0;
            r.telegram = parts[1] != "d";
            r.kind = std::clamp(num(parts[2], 0), 0, 4);
            r.origin = std::clamp(num(parts[3], 1), 0, 2);
            r.min = std::clamp(num(parts[4], 0), 0, 100);
            r.max = std::clamp(num(parts[5], 100), 0, 100);
            r.more = num(parts[6], 0) != 0;
            r.target = parts[7];
            out.push_back(std::move(r));
        }
        return out;
    }

    // ---- glue (Routes.cpp) ----
    std::vector<Rule> load(std::string const& levelKey);
    void save(std::string const& levelKey, std::vector<Rule> const& rules);
    bool enabled();
    // The channels one run is sent to (empty = nowhere). Needs Notify.hpp.
    std::vector<notify::Target> resolve(std::string const& levelKey, Run const& run);
}
