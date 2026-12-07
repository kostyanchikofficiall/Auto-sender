#include "Quiet.hpp"
#include "Config.hpp"
#include "History.hpp"
#include "Today.hpp"

#include <Geode/Geode.hpp>

#include <chrono>
#include <ctime>
#include <map>

using namespace geode::prelude;

namespace {
    struct Saved {
        notify::Target target;
        int start;
        int end;
    };
    std::vector<Saved> s_saved;
    constexpr size_t MAX_SAVED = 500;

    int minutesNow() {
        auto t = std::time(nullptr);
        std::tm local{};
#ifdef GEODE_IS_WINDOWS
        localtime_s(&local, &t);
#else
        localtime_r(&t, &local);
#endif
        return local.tm_hour * 60 + local.tm_min;
    }
}

namespace quiet {
    bool active() {
        if (!cfg::setting<bool>("quiet-enabled")) return false;
        int start = static_cast<int>(cfg::setting<int64_t>("quiet-start"));
        int end = static_cast<int>(cfg::setting<int64_t>("quiet-end"));
        if (start == end) return false;
        int now = minutesNow();
        return start < end ? (now >= start && now < end) : (now >= start || now < end);
    }

    Action decide(int ruleQuiet, bool plainRun) {
        if (!active()) return Action::Send;

        // 0 send silently, 1 skip small runs, 2 save small runs, 3 send normally
        int mode;
        switch (ruleQuiet) {
            case 1: mode = 3; break;
            case 2: mode = 1; break;
            case 3: mode = 2; break;
            case 4: mode = 0; break;
            default: mode = static_cast<int>(cfg::setting<int64_t>("quiet-mode")); break;
        }
        if (mode == 3) return Action::Send;
        if (!plainRun) return Action::Silent; // events are never skipped, only made quiet
        if (mode == 1) return Action::Skip;
        if (mode == 2) return Action::Save;
        return Action::Silent;
    }

    void save(notify::Target const& target, int start, int end) {
        if (s_saved.size() >= MAX_SAVED) return;
        s_saved.push_back({ target, start, end });
    }

    void tick() {
        using Clock = std::chrono::steady_clock;
        static Clock::time_point last = Clock::now();
        auto now = Clock::now();
        if (now - last < std::chrono::seconds(1)) return;
        last = now;

        if (s_saved.empty() || active()) return;

        // one message per destination
        std::map<std::pair<int, std::string>, std::map<std::pair<int, int>, int>> grouped;
        std::map<std::pair<int, std::string>, notify::Target> targets;
        for (auto const& item : s_saved) {
            auto id = std::make_pair(static_cast<int>(item.target.service), item.target.chat);
            grouped[id][{ item.start, item.end }]++;
            auto target = item.target;
            target.silent = false;
            targets[id] = target;
        }
        s_saved.clear();

        for (auto const& [id, runs] : grouped) {
            std::vector<history::Entry> entries;
            for (auto const& [run, count] : runs) entries.push_back({ run.first, run.second, count });
            auto telegram = notify::escapeHtml("Runs saved during quiet hours:") + "\n"
                + today::format(entries, 0, today::Style::Telegram);
            auto discord = std::string("Runs saved during quiet hours:\n")
                + today::format(entries, 0, today::Style::Discord);
            notify::sendTextTo({ targets[id] }, std::move(telegram), std::move(discord), [](bool ok, std::string error) {
                if (!ok) log::warn("Notifier: sending the saved quiet-hours runs failed: {}", error);
            });
        }
    }
}
