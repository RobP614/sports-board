# ESPN field notes (captured 2026-12-03, week 13)

Real captures in this folder (`*-raw.json`, unmodified):

| File | What |
|---|---|
| `espn-scoreboard-raw.json` | Week 13 scoreboard. KC @ LAR **live** (start of Q4) — real `situation` shape. BUF @ NE `pre` (Sun 12/6 4:25 PM, CBS). |
| `espn-summary-live-401873096-raw.json` | Summary for the live KC @ LAR game (scoringPlays, drives). |
| `espn-team-buf-raw.json` | `/teams/buf` incl. `nextEvent` (BUF @ NE). |
| `espn-schedule-buf-raw.json` | `/teams/buf/schedule` (season 2026, `byeWeek: 5`). |
| `espn-summary-buf-hou-401872660-raw.json` | Past BUF win @ HOU: real Bills TD, FG, sack-fumble takeaway plays. |
| `espn-summary-ne-buf-401872971-raw.json` | Past BUF loss vs NE. |
| `espn-scoreboard-20261004-loss-raw.json` | Scoreboard in `post` state, NE 29 @ BUF 26. |
| `espn-scoreboard-20261126-win-raw.json` | Scoreboard in `post` state, KC 10 @ BUF 13. |

## Differences from SPEC §3 (mapping changes, contract unchanged)

1. **Scores have two shapes.** Scoreboard: `competitors[].score` is a string (`"14"`).
   Team/schedule: `score` is `{value, displayValue}` or absent before kickoff. Parse both.
2. **Records:** `records[]` holds overall/home/road. Pick `type == "total"` (or `name == "overall"`),
   fall back to `records[0].summary`, then `team.record.items[0].summary` from `/teams/buf`.
   Post-game, the record is the *current* record (includes that game).
3. **Spot** is `situation.possessionText` (e.g. `"LAR 42"`). `downDistanceText` is the long form.
4. **Possession** `situation.possession` is a team **id** string (`"12"`). BUF id = `"2"`.
   Compare to the BUF competitor's `id`, never hard-code only the abbreviation.
5. **`situation` is absent/null** when not live (pre, post, and possibly halftime/breaks).
6. **`lastPlay` has no wallclock** in the scoreboard, but has `team.id`, `start.team.id`, `end.team.id`,
   `type.text`, `scoreValue`.
7. **The summary endpoint is needed for reliable events**:
   `.../summary?event=<id>` → `scoringPlays[]` (`id`, `type.text`, `team.id` = scoring team,
   `scoringType.name` = `touchdown|field-goal|…`) and `drives.current/previous[].plays[]`
   (`id`, `sequenceNumber`, `type.text`, `scoringPlay`, `start.team.id` = offense, `end.team.id` =
   team with the ball after, **`wallclock`** ISO time). `situation` is NOT in the summary.
8. **Play ids** = game id + sequence (`"401872660449"`, `"4018726601885"`); lengths vary, so order by
   `sequenceNumber` (or the numeric suffix after the game id), never by string compare.
9. **PAT is inside the TD play text** ("…TOUCHDOWN. T.Bass extra point is GOOD…"), not a separate play.
10. **Real play type texts seen:** `Passing Touchdown`, `Rushing Touchdown`, `Field Goal Good`,
    `Field Goal Missed`, `Blocked Field Goal`, `Pass Interception Return`,
    `Fumble Recovery (Opponent)`, `Sack Opp Fumble Recovery`, `Fumble Recovery (Own)`, `Kickoff`,
    `Punt`, `End Period`, `End of Half`, `End of Game`, `Timeout`, `Two-minute warning`.
    No safety seen this season: match `/safety/i`.
11. **TV**: scoreboard `competitions[0].broadcasts[].names[]` (`["CBS"]`, `["Prime Video"]`);
    team `nextEvent` uses `broadcasts[].media.shortName`. Shorten `Prime Video` → `PRIME`.
12. **Colors** are hex without `#`. NE: `color 002a5c` (dark), `alternateColor c60c30` → matches the
    SPEC example `C60C30`.
13. **Halftime**: check `status.type.name == "STATUS_HALFTIME"` or `shortDetail` matching `/half/i`.
    Not observed live yet.
14. **Bye week**: the scoreboard simply has no BUF event (teams on bye are in `week.teamsOnBye`).
15. **End time (`endTs`, SPEC §7.1; checked 2026-12-06).** The post scoreboard has no end time (no `situation`, status
    has only clock/period). The summary's last play is `End of Game` ("END GAME") with a `wallclock`: HOU win
    2026-09-13T20:18:13Z (kickoff 17:00Z, 3 h 18 min; same wallclock as the final kneel), NE loss 2026-10-04T20:11:48Z
    (3 h 12 min); `meta.lastPlayWallClock` holds the same time (next fallback). So the relay fetches the summary in `post`
    too (until 6 h after kickoff) and falls back to kickoff + 3 h 15 min.

## Hockey end times (`endTs`, checked 2026-12-06)
- **NHL api-web:** no wallclock anywhere for a final. `landing` (OFF: `gameState`, `periodDescriptor`, `clock.timeRemaining`
  "00:00", `startTimeUTC`), `club-schedule-season` (`gameOutcome.lastPeriodType`, `startTimeUTC`), `score/now` and
  `play-by-play` (plays carry `timeInPeriod` / `timeRemaining` only) were all checked: fallback start + 2 h 40 min.
- **ESPN NHL:** the scoreboard has no end time. The summary (`nhl-espn/summary-401892857.json`) does: top-level
  `plays[]` end with "Period End" and "End of Game" ("Game End") carrying `wallclock` 2026-12-05T04:36:15Z (start 02:00Z,
  2 h 36 min, inside 4 min of the fallback). The relay does not fetch it (an extra call per poll); a later option.
- **HockeyTech:** see `ahl/FIELD_NOTES.md` 3b (`details.endTime`).

## Worker CPU (`wrangler tail` cpuTime, checked 2026-12-06)
- Post-game /board requests (Bills final, Sabres live into final, Amerks): 8-40 ms CPU, average 19.5 ms, every outcome ok,
  wall time 52-350 ms. Well inside the Workers Paid limits. A full live-game sample with all three blocks live is still to take.

## Playoff games (2025 postseason, captured 2027-01-01)

`espn-scoreboard-20260111-wildcard.json`, `-20260117-divisional.json`, `-20260125-championship.json`,
`-20260208-superbowl.json`, `espn-schedule-buf-2025-postseason.json` (`/schedule?seasontype=3`) and
`espn-scoreboard-20270101-flex.json` (a regular-season note) are trimmed: only the fields read, real shape, all final.

- The round is in `competitions[0].notes[].headline`: "AFC Wild Card Playoffs", "NFC Divisional Playoffs", "AFC
  Championship", "Super Bowl LX".
- Season type: `event.season.type` on the scoreboard, `event.seasonType.type` on `/schedule` (and `team.nextEvent`);
  3 = postseason. `week.number`: 1 wild card, 2 divisional, 3 conference title, 5 Super Bowl.

