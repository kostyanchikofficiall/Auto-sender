#include "Report.hpp"
#include "Chain.hpp"
#include "Config.hpp"
#include "History.hpp"
#include "Message.hpp"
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

        // where the level was lost: the end percent of every recorded run from 0% that did not finish it
        std::map<int, int> deathsAt;
        int deaths = 0;
        for (auto const& run : history::list(key)) {
            if (run.start != 0 || run.end >= 100) continue;
            deathsAt[run.end] += run.count;
            deaths += run.count;
        }

        if (cfg::setting<bool>("summary-records") && bestBefore > 0) {
            out += fmt::format("\nBest from 0% before the win: {}%", bestBefore);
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
            out += fmt::format("\nAttempts from 0%: {}\nMost often at: {}", deaths, list);
        }

        auto tags = cfg::setting<std::string>("hashtag");
        while (!tags.empty() && std::isspace(static_cast<unsigned char>(tags.back()))) tags.pop_back();
        if (!tags.empty()) out += "\n\n" + esc(tags);
        return out;
    }

    BeatInfo beatInfo(std::string const& key) {
        chain::History all;
        for (auto const& e : history::list(key)) all[{ e.start, e.end }] = e.count;
        auto minLength = static_cast<int>(cfg::setting<int64_t>("history-min-length"));
        auto beat = chain::beat(all, minLength);

        BeatInfo info;
        info.beaten = beat.beaten;
        info.count = static_cast<int>(beat.runs.size());
        info.runs = chain::describe(beat.runs);
        if (beat.beaten) {
            info.text = fmt::format("Beaten in {} run{}: {}", info.count, info.count == 1 ? "" : "s", info.runs);
        }
        else if (beat.anyFinish) {
            info.text = fmt::format(
                "A run to 100% is recorded, but the chain from 0% breaks after {}%. "
                "Add the missing run in the Progs tab.", beat.stuckAt
            );
        }
        else {
            info.text = "No run reaching 100% is recorded for this level yet.";
        }
        return info;
    }

    void sendBeat(
        std::string const& key, std::string const& levelName, int attemptsReal,
        Function<void(bool, std::string)> callback
    ) {
        auto beat = beatInfo(key);
        if (!beat.beaten) {
            callback(false, beat.text);
            return;
        }
        message::Info in;
        in.key = key;
        in.level = levelName;
        in.startInt = 0;
        in.endInt = 100;
        in.startText = "0";
        in.endText = "100";
        in.completed = true;
        in.fromZero = beat.count == 1;
        in.isProg = beat.count > 1;
        in.runsText = beat.runs;
        in.progCount = beat.count;
        in.attemptsReal = attemptsReal;
        auto text = message::build(in);
        notify::sendText(notify::escapeHtml(text), text, std::move(callback));
    }
}
