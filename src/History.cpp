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

    void reset(std::string const& levelKey) {
        Mod::get()->setSavedValue<std::string>(storageKey(levelKey), "");
        s_session.erase(levelKey);
    }
}
