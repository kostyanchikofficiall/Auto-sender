#include "Routes.hpp"
#include "Config.hpp"
#include "Notify.hpp"

#include <string_view>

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

    std::vector<Rule> loadGlobal() {
        return parse(Mod::get()->getSavedValue<std::string>("routes-global", ""));
    }

    void saveGlobal(std::vector<Rule> const& rules) {
        Mod::get()->setSavedValue<std::string>("routes-global", serialize(rules));
    }

    bool useGlobal(std::string const& levelKey) {
        auto mod = Mod::get();
        auto key = "lvl-" + levelKey + "-useglobal";
        return mod->hasSavedValue(key) ? mod->getSavedValue<bool>(key) : true;
    }

    void setUseGlobal(std::string const& levelKey, bool on) {
        Mod::get()->setSavedValue<bool>("lvl-" + levelKey + "-useglobal", on);
    }

    std::vector<std::pair<std::string, std::string>> levelsWithRules() {
        std::vector<std::pair<std::string, std::string>> out;
        auto& saved = Mod::get()->getSaveContainer();
        if (!saved.isObject()) return out;
        for (auto& [name, value] : saved) {
            constexpr std::string_view prefix = "lvl-";
            constexpr std::string_view suffix = "-routes";
            if (name.size() <= prefix.size() + suffix.size()) continue;
            if (name.compare(0, prefix.size(), prefix) != 0) continue;
            if (name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) continue;
            auto levelKey = name.substr(prefix.size(), name.size() - prefix.size() - suffix.size());
            if (parse(Mod::get()->getSavedValue<std::string>(name, "")).empty()) continue;
            out.emplace_back(levelKey, Mod::get()->getSavedValue<std::string>("lvl-" + levelKey + "-name", ""));
        }
        return out;
    }

    std::vector<notify::Target> resolve(std::string const& levelKey, Run const& run, bool mainFallback) {
        auto usable = [](Service service) {
            return cfg::serviceEnabled(service) && !cfg::token(service).empty();
        };

        std::vector<notify::Target> out;
        auto add = [&](Service service, std::string const& chat) {
            if (chat.empty() || !usable(service)) return false;
            for (auto const& t : out) {
                if (t.service == service && t.chat == chat) return false;
            }
            out.push_back({ service, chat });
            return true;
        };

        auto rules = load(levelKey);
        if (useGlobal(levelKey)) {
            for (auto& rule : loadGlobal()) rules.push_back(std::move(rule));
        }
        auto hits = match(rules, run);
        for (auto const& hit : hits) {
            if (add(hit.telegram ? Service::Telegram : Service::Discord, hit.target)) out.back().quiet = hit.quiet;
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
