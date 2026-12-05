#include "Report.hpp"
#include "Config.hpp"
#include "History.hpp"
#include "Notify.hpp"
#include "Stats.hpp"
#include "Today.hpp"

#include <Geode/Geode.hpp>

#include <algorithm>
#include <cctype>
#include <map>

using namespace geode::prelude;

namespace report {
    bool sendToday(
        std::string const& key, std::string const& levelName, int minLength,
        Function<void(bool, std::string)> callback
    ) {
        auto runs = history::sessionRuns(key);
        minLength = std::clamp(minLength, 0, 100);
        if (today::format(runs, minLength, today::Style::Plain).empty()) return false;

        auto header = [&](bool html) {
            auto text = cfg::fillTemplate(cfg::setting<std::string>("text-today"), {
                { "player", cfg::playerName() },
                { "level", levelName },
            });
            return html ? notify::escapeHtml(text) : text;
        };
        auto telegram = header(true) + "\n" + today::format(runs, minLength, today::Style::Telegram);
        auto discord = header(false) + "\n" + today::format(runs, minLength, today::Style::Discord);

        auto hashtag = cfg::setting<std::string>("hashtag");
        while (!hashtag.empty() && std::isspace(static_cast<unsigned char>(hashtag.back()))) hashtag.pop_back();
        if (!hashtag.empty()) {
            telegram += "\n\n" + notify::escapeHtml(hashtag);
            discord += "\n\n" + hashtag;
        }

        notify::sendText(std::move(telegram), std::move(discord), std::move(callback));
        return true;
    }

    std::string summary(
        std::string const& key, std::string const& levelName, int attemptsReal, int bestBefore, bool html
    ) {
        auto esc = [&](std::string const& text) { return html ? notify::escapeHtml(text) : text; };

        std::string out = esc(cfg::fillTemplate(cfg::setting<std::string>("text-summary"), {
            { "player", cfg::playerName() },
            { "level", levelName },
        }));

        if (cfg::setting<bool>("summary-attempts-time")) {
            auto snap = stats::snapshot(key, attemptsReal);
            out += fmt::format("\nAttempts: {} (+{} today)", snap.attemptsTotal, snap.attemptsToday);
            out += fmt::format("\nPlaytime: {} (+{} today)", stats::duration(snap.playtime), stats::duration(snap.playtimeToday));
            out += fmt::format("\nSession: {}", stats::duration(snap.session));
        }

        // where the level was lost: the end percent of every recorded run that did not finish it
        std::map<int, int> deathsAt;
        int deaths = 0, furthest = 0;
        for (auto const& run : history::list(key)) {
            if (run.end >= 100) continue;
            deathsAt[run.end] += run.count;
            deaths += run.count;
            furthest = std::max(furthest, run.end);
        }

        if (cfg::setting<bool>("summary-records") && bestBefore > 0) {
            out += fmt::format("\nBest from 0% before the win: {}%", bestBefore);
        }
        if (cfg::setting<bool>("summary-furthest") && furthest > 0) {
            out += fmt::format("\nFurthest before the win: {}%", furthest);
        }
        if (cfg::setting<bool>("summary-deaths") && deaths > 0) {
            std::vector<std::pair<int, int>> top(deathsAt.begin(), deathsAt.end()); // percent, count
            std::stable_sort(top.begin(), top.end(), [](auto const& a, auto const& b) { return a.second > b.second; });
            if (top.size() > 5) top.resize(5);
            std::string list;
            for (auto const& [percent, count] : top) {
                if (!list.empty()) list += ", ";
                list += fmt::format("{}% x{}", percent, count);
            }
            out += fmt::format("\nRuns that ended before 100%: {}\nMost often at: {}", deaths, list);
        }

        auto tags = cfg::setting<std::string>("hashtag");
        while (!tags.empty() && std::isspace(static_cast<unsigned char>(tags.back()))) tags.pop_back();
        if (!tags.empty()) out += "\n\n" + esc(tags);
        return out;
    }
}
