# Telegram Death Notifier

Sends a screenshot to your **Telegram channel and/or Discord channel** when you die, get a good run or beat a level.

## Setup
1. Create a bot with @BotFather and copy its token.
2. Add the bot to your channel as an admin.
3. Pause a level, press the Telegram button, open the **Telegram** tab, enter the token and channel, press **Send test**, then **Save**.
4. In the **Runs** tab, enable the level and pick a mode.

## Modes
- **Start positions:** pick which start positions notify and the % you need to reach.
- **Minimum progress:** notify when a run is long enough. 4% -> 54% counts as a 50% run.

## Placeholders
{player}, {level}, {percent}, {start}, {end}

## Progs and counters
Every run is remembered per level. `{count}` is how many times the same run (same start and end %) happened this session, `{total}` how many times in total. If you beat a level by combining 2-5 runs, `{runs}` lists them (e.g. `0-34, 25-76, 50-100`).

## Attempts and playtime (v3)
Per level: attempts from an old copy of the level are added to the new ones, playtime and "+ today" are tracked, session time is optional. Placeholders: {statsText}, {attempts}, {attemptsToday}, {playtime}, {playtimeToday}, {sessionTime}. The **Progs** tab edits the recorded runs of the current level.
