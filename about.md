# Auto Sender to Socials

Sends a **screenshot and a caption to your Telegram and/or Discord channels** when you die, get a good run or beat a level. Everything is set up inside the game: pause a level and press the **Telegram** button.

## Setup
1. Create a bot with @BotFather (Telegram) and/or in the Discord Developer Portal, and copy its token.
2. Add the bot to your channel (Telegram: as an admin; Discord: Send Messages + Attach Files).
3. Pause a level → S button (left column) → **Services** tab: enter the token and the channel, press **Send test**, then **Save**.
4. **Settings** tab → *Runs*: enable the level and pick a mode.

## What it can do
- **Deaths, runs and completions** with a screenshot (or text only, if you switch screenshots off).
- **Two ways to choose which runs are sent:** by start positions (each one has its own minimum percent) or by minimum run length (4% → 54% counts as a 50% run).
- **Progs:** every run is remembered per level. `{count}`, `{total}` and `{runs}` show how many times a run happened and which runs a completion was made of. The **Progs** tab edits the history.
- **Attempts and playtime** per level (with "today" values and session time), and a **summary** after you beat a level.
- **Routes (beta):** send different runs to different Telegram channels / forum topics and Discord channels by rules, create topics from the game.
- **Quiet hours:** send silently, skip small runs or collect them and send later as one list.
- **Your own message texts** with placeholders (`{player}`, `{level}`, `{percent}`, `{start}`, `{end}`, `{counts}`, `{attempts}`, `{playtime}`, ...), a nickname and a hashtag for each level.
- **Several channels** at once, auto-send of the session's runs every N minutes, fractional percents, new-best messages.

## Backups
All data of every level (settings, progs, statistics, routes, tokens) and the mod settings are saved in backup files **automatically** after an update of the mod and once a day. Make, restore or delete backups in the pause menu: S button (left column) → Settings → **Backups**. A backup can also be restored by a copy of the mod with another ID, and the data of an older copy can be imported there.

## Notes
- Tokens are stored on your PC in the save folder of the mod. Do not share your save files or backups.
- The mod sends your screenshots and texts only to the channels you set up.
- Parts of this mod were written with the help of AI.

See `GUIDE.md` in the source for the full guide.
