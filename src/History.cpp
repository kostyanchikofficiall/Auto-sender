#include "History.hpp"

#include <Geode/Geode.hpp>

#include <algorithm>
#include <map>

using namespace geode::prelude;

namespace {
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

    void store(std::string const& levelKey, chain::History const& h) {
        Mod::get()->setSavedValue<std::string>(storageKey(levelKey), chain::serialize(h));
    }
}

namespace history {
    Counts record(std::string const& levelKey, int start, int end) {
        start = std::clamp(start, 0, 100);
        end = std::clamp(end, 0, 100);
        if (end <= start) return {};

        auto all = load(levelKey);
        int total = ++all[{ start, end }];
        store(levelKey, all);

        int session = ++s_session[levelKey][{ start, end }];
        return { session, total };
    }

    std::optional<std::vector<chain::Run>> cover(std::string const& levelKey, int minLength, int target) {
        return chain::cover(load(levelKey), minLength, target);
    }

    void reset(std::string const& levelKey) {
        Mod::get()->setSavedValue<std::string>(storageKey(levelKey), "");
        s_session.erase(levelKey);
    }

    std::vector<std::pair<chain::Run, int>> list(std::string const& levelKey) {
        auto h = load(levelKey);
        std::vector<std::pair<chain::Run, int>> out;
        out.reserve(h.size());
        for (auto const& [run, count] : h) {
            out.push_back({ { run.first, run.second }, count });
        }
        return out;
    }

    void addRun(std::string const& levelKey, int start, int end, int count) {
        if (count <= 0) return;
        start = std::clamp(start, 0, 100);
        end = std::clamp(end, 0, 100);
        if (end <= start) return;
        auto h = load(levelKey);
        h[{ start, end }] += count;
        store(levelKey, h);
    }

    void removeRun(std::string const& levelKey, int start, int end) {
        auto h = load(levelKey);
        h.erase({ start, end });
        store(levelKey, h);
    }
}