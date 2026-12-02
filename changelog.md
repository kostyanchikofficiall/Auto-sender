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
