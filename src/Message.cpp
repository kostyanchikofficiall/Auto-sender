#include "Message.hpp"
#include "Config.hpp"
#include "History.hpp"
#include "Stats.hpp"
#include "Today.hpp"

#include <Geode/Geode.hpp>

#include <cctype>

using namespace geode::prelude;

namespace message {
    std::string build(Info const& in) {
        std::string templ;
        if (in.completed && in.isProg) templ = cfg::setting<std::string>("text-prog");
        else if (in.completed && in.fromZero) templ = cfg::setting<std::string>("text-beat");
        else if (in.fromZero) templ = cfg::setting<std::string>("text-death");
        else templ = cfg::setting<std::string>("text-run");

        bool showSession = cfg::setting<bool>("show-count-session");
        bool showTotal = cfg::setting<bool>("show-count-total");
        std::string countsText;
        if (showSession && showTotal) countsText = fmt::format(" x{} (total x{})", in.countSession, in.countTotal);
        else if (showSession) countsText = fmt::format(" x{}", in.countSession);
        else if (showTotal) countsText = fmt::format(" (total x{})", in.countTotal);

        auto snap = stats::snapshot(in.key, in.attemptsReal);

        // old-style placeholder, includes the manual bonus
        std::string attemptsText = cfg::setting<bool>("show-attempts")
            ? fmt::format(" Attempts: {}", snap.attemptsTotal) : std::string();
        // "Attempts: 9182 (+391 today), playtime: 29h 05m (+3h 39m today)"
        std::string statsLine = stats::line(snap);
        std::string statsText = statsLine.empty() ? std::string() : "\n" + statsLine;

        // one hashtag, exactly as typed; goes last on its own line
        auto tags = cfg::setting<std::string>("hashtag");
        while (!tags.empty() && std::isspace(static_cast<unsigned char>(tags.back()))) tags.pop_back();
        size_t tagStart = 0;
        while (tagStart < tags.size() && std::isspace(static_cast<unsigned char>(tags[tagStart]))) tagStart++;
        tags.erase(0, tagStart);

        // "25%+ x3": runs from 0% of this session that reached the configured percents
        std::string thresholdsText;
        if (in.startInt == 0) {
            auto thresholds = today::parseThresholds(cfg::setting<std::string>("thresholds"));
            thresholdsText = today::thresholdLine(history::sessionRuns(in.key), thresholds, in.endInt);
        }

        // "New best: 54% (was 49%)": only for runs from 0% that beat the best percent
        std::string recordText;
        if (cfg::setting<bool>("show-record") && in.fromZero && !in.completed
            && in.previousBest >= 0 && in.endInt > in.previousBest) {
            recordText = in.previousBest > 0
                ? fmt::format("New best: {}% (was {}%)", in.endInt, in.previousBest)
                : fmt::format("New best: {}%", in.endInt);
        }

        bool thresholdsInTemplate = templ.find("{thresholds}") != std::string::npos;
        bool recordInTemplate = templ.find("{record}") != std::string::npos;

        auto caption = cfg::fillTemplate(templ, {
            { "thresholds", thresholdsText },
            { "record", recordText },
            { "player", cfg::playerName() },
            { "level", in.level },
            { "percent", in.endText },
            { "start", in.startText },
            { "end", in.endText },
            { "count", std::to_string(in.countSession) },
            { "total", std::to_string(in.countTotal) },
            { "attempts", std::to_string(snap.attemptsTotal) },
            { "attemptsReal", std::to_string(snap.attemptsReal) },
            { "attemptsToday", std::to_string(snap.attemptsToday) },
            { "attemptsText", attemptsText },
            { "playtime", stats::duration(snap.playtime) },
            { "playtimeToday", stats::duration(snap.playtimeToday) },
            { "sessionTime", stats::duration(snap.session) },
            { "stats", statsLine },
            { "statsText", statsText },
            { "counts", countsText },
            { "runs", in.runsText },
            { "progcount", std::to_string(in.progCount) },
        });

        if (!thresholdsText.empty() && !thresholdsInTemplate) caption += "\n" + thresholdsText;
        if (!recordText.empty() && !recordInTemplate) caption += "\n" + recordText;

        // hashtags go last; the text is shortened first so they are never cut off
        if (!tags.empty()) {
            constexpr size_t LIMIT = 1000; // Telegram caption limit is 1024
            if (caption.size() + tags.size() + 1 > LIMIT && tags.size() + 1 < LIMIT) {
                size_t cut = LIMIT - tags.size() - 1;
                while (cut > 0 && (static_cast<unsigned char>(caption[cut]) & 0xC0) == 0x80) cut--;
                caption.resize(cut);
            }
            caption += "\n" + tags;
        }
        return caption;
    }
}
