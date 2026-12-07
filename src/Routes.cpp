#include "Routes.hpp"
#include "Config.hpp"
#include "Notify.hpp"

#include <Geode/Geode.hpp>

using namespace geode::prelude;
using cfg::Service;

namespace routes {
    std::string saveKey(std::string const& levelKey) {
        return "lvl-" + levelKey + "-routes";
    }

    std::vector<Rule> load(std::string const& levelKey) {
        return parse(Mod::get()->getSavedValue<std::string>(saveKey(levelKey), ""));
    }

    void save(std::string const& levelKey, std::vector<Rule> const& rules) {
        Mod::get()->setSavedValue<std::string>(saveKey(levelKey), serialize(rules));
    }

    bool enabled(std::string const& levelKey) {
        auto mod = Mod::get();
        auto key = "lvl-" + levelKey + "-routing";
        if (mod->hasSavedValue(key)) return mod->getSavedValue<bool>(key);
        return cfg::setting<bool>("routing-enabled");
    }

    void setEnabled(std::string const& levelKey, bool on) {
        Mod::get()->setSavedValue<bool>("lvl-" + levelKey + "-routing", on);
    }

    std::vector<notify::Target> resolve(std::string const& levelKey, Run const& run, bool mainFallback) {
        auto usable = [](Service service) {
            return cfg::serviceEnabled(service) && !cfg::token(service).empty();
        };

        std::vector<notify::Target> out;
        auto add = [&](Service service, std::string const& chat) {
            if (chat.empty() || !usable(service)) return;
            for (auto const& t : out) {
                if (t.service == service && t.chat == chat) return;
            }
            out.push_back({ service, chat });
        };

        auto hits = match(load(levelKey), run);
        for (auto const& hit : hits) {
            add(hit.telegram ? Service::Telegram : Service::Discord, hit.target);
        }
        if (!hits.empty()) return out;

        // no rule matched: the "other runs" channels, only for runs that are long enough
        if (run.length < cfg::setting<int64_t>("route-fallback-min")) return out;
        auto telegram = cfg::splitChats(cfg::setting<std::string>("route-fallback-telegram"));
        auto discord = cfg::splitChats(cfg::setting<std::string>("route-fallback-discord"));
        if (telegram.empty() && discord.empty() && mainFallback) {
            // not set: the main channels of the Services tab
            telegram = cfg::chatIDs(Service::Telegram);
            discord = cfg::chatIDs(Service::Discord);
        }
        for (auto const& chat : telegram) add(Service::Telegram, chat);
        for (auto const& chat : discord) add(Service::Discord, chat);
        return out;
    }
}
