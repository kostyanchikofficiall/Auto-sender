#include "History.hpp"

#include <Geode/Geode.hpp>

using namespace geode::prelude;

namespace {
    // Session counters live in memory only: they reset when the game restarts.
    std::map<std::string, chain::History> s_session;

    std::string storageKey(std::string const& levelKey) {
        return "lvl-" + levelKey + "-runs";
    }

    chain::History load(std::string const& levelKey) {
        auto mod = Mod::get();
        auto key = storageKey(levelKey);
        if (!mod->hasSavedValue(key)) return {};
        return chain::parse(mod->getSavedValue<std::string>(key));
    }
}

namespace history {
    Counts record(std::string const& levelKey, int start, int end) {
        start = std::clamp(start, 0, 100);
        end = std::clamp(end, 0, 100);
        if (end <= start) return {};

        auto all = load(levelKey);
        int total = ++all[{ start, end }];
        Mod::get()->setSavedValue<std::string>(storageKey(levelKey), chain::serialize(all));

        int session = ++s_session[levelKey][{ start, end }];
        return { session, total };
    }

    std::optional<std::vector<chain::Run>> cover(std::string const& levelKey, int minLength, int target) {
        return chain::cover(load(levelKey), minLength, target);
    }

    std::vector<Entry> list(std::string const& levelKey) {
        std::vector<Entry> out;
        for (auto const& [run, count] : load(levelKey)) {
            out.push_back({ run.first, run.second, count });
        }
        return out;
    }

    std::vector<Entry> sessionRuns(std::string const& levelKey) {
        std::vector<Entry> out;
        auto it = s_session.find(levelKey);
        if (it == s_session.end()) return out;
        for (auto const& [run, count] : it->second) {
            if (count > 0) out.push_back({ run.first, run.second, count });
        }
        return out;
    }

    void replace(std::string const& levelKey, std::vector<Entry> const& entries) {
        chain::History all;
        for (auto const& e : entries) {
            if (e.count <= 0 || e.start < 0 || e.end > 100 || e.start >= e.end) continue;
            all[{ e.start, e.end }] += e.count;
        }
        Mod::get()->setSavedValue<std::string>(storageKey(levelKey), chain::serialize(all));

        auto it = s_session.find(levelKey);
        if (it == s_session.end()) return;
        for (auto run = it->second.begin(); run != it->second.end();) {
            auto found = all.find(run->first);
            if (found == all.end()) {
                run = it->second.erase(run);
            }
            else {
                run->second = std::min(run->second, found->second);
                ++run;
            }
        }
    }

    void reset(std::string const& levelKey) {
        Mod::get()->setSavedValue<std::string>(storageKey(levelKey), "");
        s_session.erase(levelKey);
    }
}
