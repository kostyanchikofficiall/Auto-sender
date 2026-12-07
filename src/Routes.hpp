#pragma once

// Routing of runs to different channels (v7.0.0 alpha). Pure logic: no Geode includes here.
#include <algorithm>
#include <cctype>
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
        bool byLength = false;  // the range is the length of the run instead of its end percent
        int quiet = 0;          // in quiet hours: 0 as the global setting, 1 send normally, 2 skip small runs, 3 save them for later, 4 send silently
        std::string label;      // a name for the target (only shown in the window)
        std::string target;     // Telegram: "chatId" or "chatId#topicId"; Discord: channel id
        bool folded = false;    // window only: shown as one line (not saved)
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
        int value = rule.byLength ? run.length : run.end;
        return value >= rule.min && value <= rule.max;
    }

    struct Hit {
        bool telegram;
        std::string target;
        int quiet = 0;
        size_t rule = 0; // index of the rule in the list
    };

    // The channels a run goes to: the first matching rule, plus the next ones while `more` is set.
    inline std::vector<Hit> match(std::vector<Rule> const& rules, Run const& run) {
        std::vector<Hit> out;
        for (auto const& rule : rules) {
            if (!matches(rule, run)) continue;
            Hit hit{ rule.telegram, rule.target, rule.quiet, static_cast<size_t>(&rule - rules.data()) };
            bool dup = std::any_of(out.begin(), out.end(), [&](Hit const& h) {
                return h.telegram == hit.telegram && h.target == hit.target;
            });
            if (!dup) out.push_back(std::move(hit));
            if (!rule.more) break;
        }
        return out;
    }

    // One rule per line: on|service|kind|origin|min|max|more|byLength|quiet|label|target
    // (service: t / d). Older saves have 7 or 8 fields before the target.
    inline std::string cleanLabel(std::string text) {
        for (auto& c : text) {
            if (c == '|' || c == ';' || c == '\n' || c == '\r') c = ' ';
        }
        return text;
    }

    inline std::string serializeRule(Rule const& r) {
        return std::to_string(r.on) + '|' + (r.telegram ? "t" : "d") + '|' + std::to_string(r.kind) + '|'
            + std::to_string(r.origin) + '|' + std::to_string(r.min) + '|' + std::to_string(r.max) + '|'
            + std::to_string(r.more) + '|' + std::to_string(r.byLength) + '|' + std::to_string(r.quiet) + '|'
            + cleanLabel(r.label) + '|' + r.target;
    }

    inline std::string serialize(std::vector<Rule> const& rules) {
        std::string out;
        for (auto const& r : rules) {
            if (!out.empty()) out += ';';
            out += serializeRule(r);
        }
        return out;
    }

    // Text for export: one rule per line.
    inline std::string exportText(std::vector<Rule> const& rules) {
        std::string out;
        for (auto const& r : rules) out += serializeRule(r) + "\n";
        return out;
    }

    // Rules separated by ';' or new lines. Empty lines and lines starting with "//" are ignored.
    inline std::vector<Rule> parse(std::string const& text) {
        std::vector<Rule> out;
        size_t pos = 0;
        while (pos <= text.size()) {
            auto end = text.find_first_of(";\n", pos);
            if (end == std::string::npos) end = text.size();
            auto line = text.substr(pos, end - pos);
            pos = end + 1;
            while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
            size_t first = 0;
            while (first < line.size() && std::isspace(static_cast<unsigned char>(line[first]))) first++;
            line = line.substr(first);
            if (line.empty() || line.rfind("//", 0) == 0) continue;

            auto bars = static_cast<int>(std::count(line.begin(), line.end(), '|'));
            if (bars != 7 && bars != 8 && bars != 10) continue;
            int headerFields = bars; // 7 and 8: old formats, 10: with quiet and label
            std::vector<std::string> parts;
            size_t p = 0;
            for (int i = 0; i < headerFields; i++) {
                auto bar = line.find('|', p);
                parts.push_back(line.substr(p, bar - p));
                p = bar + 1;
            }
            auto target = line.substr(p);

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
            r.byLength = headerFields >= 8 && num(parts[7], 0) != 0;
            if (headerFields == 10) {
                r.quiet = std::clamp(num(parts[8], 0), 0, 4);
                r.label = parts[9];
            }
            while (!target.empty() && std::isspace(static_cast<unsigned char>(target.back()))) target.pop_back();
            r.target = target;
            out.push_back(std::move(r));
        }
        return out;
    }

    // ---- glue (Routes.cpp) ----
    std::vector<Rule> load(std::string const& levelKey);
    void save(std::string const& levelKey, std::vector<Rule> const& rules);
    // Routing on/off for one level (the mod setting is the default for levels without their own choice).
    bool enabled(std::string const& levelKey);
    // Rules shared by all levels. They are checked after the rules of the level,
    // for levels that did not switch them off.
    std::vector<Rule> loadGlobal();
    void saveGlobal(std::vector<Rule> const& rules);
    bool useGlobal(std::string const& levelKey);
    void setUseGlobal(std::string const& levelKey, bool on);
    // Levels that have rules of their own: (level key, level name or empty)
    std::vector<std::pair<std::string, std::string>> levelsWithRules();
    void setEnabled(std::string const& levelKey, bool on);
    // The channels one run is sent to (empty = nowhere). Needs Notify.hpp.
    // `mainFallback`: runs that match no rule go to the main chats when no "other runs" target is set.
    std::vector<notify::Target> resolve(std::string const& levelKey, Run const& run, bool mainFallback = true);
}
