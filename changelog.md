# v7.0.0
- **Backups of all data.** One backup file holds everything the mod stores: the data of every level (settings, start positions, progs, attempts / playtime, routes, hashtag, name), the tokens and all the mod settings
  - made **automatically** after an update of the mod and once a day (the newest 15 are kept, see the settings)
  - pause menu -> S button (left column) -> Settings -> **Backups** (Settings tab, the Backups section at the bottom): New backup, Restore, Del, Open folder
  - a restore first saves the current data as a "before restore" backup, so it can be undone
  - files are in the save folder of the mod, `backups/`: copy them to move your data to a copy of the mod with another ID
  - **Import** in the same window finds other copies of the mod on this PC (another ID) and copies their data
  - settings: "Automatic backups to keep", "Put tokens into backups"
- Added tags and a full description (about.md)
- Release version (the beta is over)
- The pause menu button moved to the left column (with the other buttons) and has a new icon
- Removed the bouncing cat easter egg (and its picture and sound)

# v7.0.0 beta 5
- Fix: buttons of a rule no longer overlap (smaller, re-spaced); switching between "This level" and "All levels" keeps the scroll position
- Routes: **Test run** (shows where a run would go), **Presets**, **Copy from level**, **Up / Dn / Copy / Fold** for each rule, a name for each rule, red warnings for rules without a target, with min above max or duplicated
- Routes: **global rules** for all levels (checked after the rules of the level; "Use the global rules on this level too")
- Routes: the list no longer jumps to the top when you add, move or delete a rule
- **Quiet hours** (Settings): from / to time and what to do with small runs: send silently, skip, or save and send later as one list. Per rule override with the **Quiet** button. Wins, progs and new bests are never skipped
- **Send screenshots** switch (Settings): off = every message is text only (on by default)
- Statistics (auto-send, Today, "beaten in N runs") can go to their own topic / channel (Routes → Statistics)
- GUIDE.md added (usage guide)

# v7.0.0 beta 4
- Routing is switched on / off **per level** (checkbox "Use routing on this level" in the Routes tab). The mod setting is only the default for levels without their own choice

# v7.0.0 beta 3
- Topics everywhere: the main Telegram chat of the Services tab can be a forum topic too (`-1001234567890#5`), and text-only messages (stats, auto-send, "beaten in N runs", the Test button) are sent into the topic instead of ignoring it
- Routes: a Telegram target can be `@channel` too (not only numbers)

# v7.0.0 beta 2
- Easter egg: "Bouncing cat" setting (off by default) in the mod settings in Geode

# v7.0.0 beta 1
- Routes is a beta now (still off by default)
- New switch "Also send by the Settings rules (main chats)": with routing on, runs that pass the run filters of the Settings tab are also sent to the main chat / channel of the Services tab. A target that already got the run by a rule is not sent to twice. Text stats still go to the main chat

# v7.0.0 alpha 3
- Routes: the name suggested by "New" is now readable: "25%+ с нуля", "Ран 33%+", "Новые бесты" (Discord: "25-с-нуля", "ран-33", "новые-бесты")
- **Hashtag is now per level**: the field in the Extra section of Settings belongs to the level you are in. Levels without their own hashtag use the old global one (from the mod settings) until you save one
- Routes: **Export / Import** of the rules of a level (clipboard; also routes-export.txt / routes-import.txt in the mod's save folder). One rule per line, lines starting with `//` are comments
- Routes: a rule can match the **length** of a run ("len") instead of its end percent ("end"), e.g. runs of 20%+ not from 0%
- `gd-routes.txt`: ready-made rules (from 0%: 10+, 22+, 39+, 49+, 61+; a new-best rule; not from 0%: length 20, 33, 50), all with "+next"

# v7.0.0 alpha 2
- Routes: the **New** button of a rule makes the bot create a Telegram forum topic (in the chat written in the target, else the main chat) or a Discord text channel (in the server of the main channel) and writes its id into the target. Needs the "Manage topics" / "Manage channels" right
- Routes: removing a rule (X) whose topic / channel is used by no other rule asks what to do with it: remove the rule only, **close the topic** (Telegram) or **delete the topic / channel** (with a "Delete forever?" confirmation). The bot needs the "Manage topics" / "Manage channels" right. The main chat, the General topic and targets used by other rules are never touched
- Routes: the box next to a rule switches it off temporarily (its #N turns gray); a note in the tab explains it

# v7.0.0 alpha 1
- **Routing (EXPERIMENTAL)**: new Routes tab. Send runs to different Telegram forum topics / Discord channels by rules. Off by default; turning it on shows a warning. While it is on, the run filters of the Settings tab are ignored and the rules decide
- Each level has its own list of rules (as many as you like). A rule: on/off, Telegram or Discord, target (Telegram `chatId#topicId`, Discord channel id), type (any / death / win / prog / new best), start (any / from 0% / not from 0%), end percent range, and "+next" (keep checking the rules below, so a run can go to several channels)
- Runs that match no rule go to the "other runs" channel (empty = the main chat / channel) if they are at least N% long
- Wins and progs are routed too (the screenshot and the summary go to the same channels)

# v6.1.2
- Fix: runs that reach 100% in practice or from a start position are saved in the history again

# v6.1.1

# v6.1.0
- Fix: reaching 100% in practice mode or from a start position was treated as beating the level. It is now an ordinary run (no "beat" message, no summary; it is still saved in the history)
- **New best message**: a run from 0% that beats your best uses its own template (`New best message` in settings): "Player just got new best on Level! 71%! (Old record 35%)" followed by the usual stats, thresholds and hashtag. New placeholder `{oldBest}`
- **Summary**: removed "Furthest before the win". "Attempts from 0%: N" and "Most often at" now count only runs that started at 0%
- **Screenshot delay**: Settings -> Screenshots, in ms (0 = off, default 100) for every screenshot, so hitboxes drawn on death by other mods appear
- **Beaten in how many runs?** button (Settings): shows the chain of runs in a window with a Send button; if the history has a gap it says where the chain breaks
- Fix: the screenshot of a completed level could be lost while the text still arrived (encoder busy / capture failed). Now it waits for the encoder and retries the capture; if the picture is impossible, the text is still sent

# v6.0.0
- **Summary after beating a level**: right after the completion screenshot a text message follows with attempts and time, best from 0%, the furthest percent reached before the win, and where you died most often (top 5). Each part can be switched off in Settings
- **New best**: a run from 0% that beats your best percent gets a line "New best: 54% (was 49%)" (`{record}` placeholder, switch in Settings)
- **Preview**: Settings -> Preview shows how every message type looks with your current settings (unsaved changes are saved first)
- **Auto-send**: "Auto-send every N minutes" sends the runs of this session (same as the Today button) while you play, only if there are new runs
- Code: message building moved to `Message.cpp`, reports to `Report.cpp`
- Different channels for different messages: postponed

# v5.0.3
- Fix: the completion message (including "beat in N runs") could be lost when the end screen never appeared (practice / start position runs). It is now sent 4 seconds later if the end screen did not send it
- The Geode log now says why a run was not sent ("Notifier: run 89-100 (completed) not sent: ...") and when a completion message is ready

# v5.0.2
- Progs tab layout fixed: columns are centered (the delete buttons no longer touch the window edge), the "Go" button and the filter no longer overlap, rows and the pager have more room

# v5.0.1
- Fix: **playtime was never counted** (the per-frame hook was attached to a function that PlayLayer does not have). Now it ticks every frame while you play (not in pause, not on the end screen)
- Fix: the Settings tab content was drawn in the wrong place (outside the window)
- Times under a minute are shown in seconds ("45s")

# v5.0.0
- The window now has **3 tabs**: **Settings**, **Services**, **Progs**. Runs, Extra, Stats and Today were merged into one scrolling Settings tab with sections (Runs, Messages, Attempts and playtime, Runs of this session). Start positions are a plain list now - no more paging
- **Progs editor** rebuilt: two columns with 10 runs per page, a **page box + Go** button to jump to any page, and a **"Show runs from length"** filter that hides short runs (0-1, 0-2, ...) from the list
- Reset runs moved to the Runs section of Settings

# v4.0.0
- **Today tab**: the "Send today's runs" button sends one text message (Telegram and Discord) with all runs of this level since the game was launched, grouped by start ("From 0", "From 10%", ...). The best run of each group is underlined. Runs shorter than the minimum length (default 5%) are left out, so 17-18 x102 does not clutter the list
- **Counters**: write percents (e.g. `25, 50, 75`) and every post gets a line like `25%+ x3` = how many runs from 0% reached 25% or more this session. Only the percents that the current run reached are shown
- Telegram and Discord are now one **Services** tab, side by side
- **Several channels**: in the Services tab (or settings) write several channels separated by commas - `@one, @two, -100123...`. Screenshots, today's runs and the test message go to every one of them (Discord too: `id1, id2`)
- The mod window is wider (460 px) with larger tab buttons
- New settings: `thresholds`, `today-min-length`, `text-today` (header of the list)

# v3.0.1
- New: hashtag. One hashtag that you type yourself (Extra tab of the mod window or mod settings). It is added on the last line of every post, exactly as typed. Empty = nothing.
- Fix: message texts from older versions were kept in saved settings, so new stats (`{statsText}`) never appeared. The text settings were renamed (`text-*`), so the new defaults apply.
- Fix: placeholder values containing `{...}` (e.g. a nickname) are no longer substituted a second time.
- Fix: long messages are shortened before the hashtags so they are never cut off.
- Fix: run history parsing no longer uses `sscanf` (MSVC warning).

# v3.0.0
- Attempts: enter the attempts from an old copy of the level (Stats tab), they are added to the new ones. Messages show the sum, e.g. "Attempts: 29018 (+391 today)"
- Playtime per level (only while you play: pause menu and end screen are not counted), "+ today" at local midnight, optional starting playtime from an old copy (hours / minutes)
- Session time: from the game launch or from entering the level (switch in the Stats tab), optional in the message
- New tabs: **Stats** and **Progs**. Progs is an editor of the recorded runs of the current level: add, change start / end / count, delete
- Messages now have a second line with the stats. New placeholders: {statsText}, {stats}, {attemptsReal}, {attemptsToday}, {playtime}, {playtimeToday}, {sessionTime}
- Message settings were renamed (msg-death, msg-run, msg-beat, msg-prog), so the new default texts apply. Re-enter your custom texts if you had any
- Tracked time is also written to disk every 30 seconds, so a crash does not lose it

# v2.3.0
- New "Extra" tab in the mod window: nickname (empty = GD username), switches for attempts / run count (session, all time) / progs, and the minimum and maximum number of runs for a prog
- The nickname switch was removed from the settings: just fill in the nickname or leave it empty

# v2.2.0
- Message settings were renamed, so the new default texts (with the run counters) apply instead of the old saved ones
- New switches: run count for this session, run count for all time, attempts, progs
- Progs: up to 8 runs by default (adjustable up to 20)
- Gray settings window
- New placeholders: {counts}, {attemptsText}

# v2.1.0
- Discord support: the same screenshot and caption go to Telegram and/or Discord (bot token + channel ID, separate on/off switches)
- Run counters: `x{count}` (this session) and `x{total}` (all time) for the same run, e.g. "18-54% x2 (total x19)"
- Progs: when a level is beaten by combining 2-5 runs (e.g. 0-34, 25-76, 50-100) the message lists them
- New placeholders: {count}, {total}, {attempts}, {runs}, {progcount}
- Fixed the settings window layout (page counter, arrows and status line no longer overlap); no false "Unsaved changes" on open
- "Reset runs" button clears the run history of a level

# v2.0.0
- Rewritten for Geometry Dash 2.2091 and Geode v6
