# HockeyTech AHL field notes (captured 2026-12-05, season_id 94, league_id 4, ROC team_id 323)

SEEN = present in these fixtures. INFERRED = deduced from SEEN data. UNVERIFIED = no evidence in fixtures.
All numeric-looking values are JSON **strings** unless marked (number). Base: client_code=ahl, feed=modulekit / gc / statviewfeed, key=REDACTED.

## 1. Scorebar  (scorebar.json; 316 KB, 130 games, 7 days back/ahead, ALL teams)
Path: `.SiteKit.Scorebar[]` (note capital `ID`). 130 games league-wide.
| Field | Example | Notes |
|---|---|---|
| `ID` | "1029448" | game id (string) |
| `Date` | "2026-12-05" | local date of venue (tz below) |
| `GameDateISO8601` | "2026-12-05T17:05:00-05:00" | **start time with offset** -> epoch via Date.parse. SEEN on all 130 rows incl. other time zones (CHI -06:00, SD -08:00). Best source for `next.start`. |
| `ScheduledTime` / `ScheduledFormattedTime` | "17:05:00" / "5:05 pm" | local venue time |
| `Timezone` / `TimezoneShort` | "America/Toronto" / "EST" | venue tz (home-arena tz), not always ET |
| `TimeTbd` / `DateTbd` | "0" | flags; all "0" seen |
| `HomeID` `HomeCode` `HomeGoals` | "323" "ROC" "3" | goals are strings. `VisitorID/VisitorCode/VisitorGoals` same |
| Names | `HomeCity` "Rochester", `HomeNickname`, `HomeLongName`, `HomeLogo` (url) | logos are trademarked: do not use |
| `Period` / `PeriodNameShort` / `PeriodNameLong` | "3"/"3"/"3rd"; OT: "4"/"OT"/"OT"; SO: "4"/"SO"/"SO" | Period 1..3 = regulation, 4 = OT. **Quirk**: some SO finals show PeriodNameShort "OT" (1029416, 1029407, 1029433). Do NOT rely on period for SO; use GameStatusStringLong. |
| `GameClock` | "08:05", "00:00" | mm:ss. Zero for pre/regulation-final. |
| `GameStatus` | "1" pre, "2" live, "4" final | SEEN values exactly 1, 2, 4. (3 = probably intermission/unofficial final, UNVERIFIED; not seen.) |
| `GameStatusString` | pre "7:00PM" (no space, 12h, ET-converted-ish, e.g. "10:30AM"); live "08:05 3rd", "03:03 2nd", "09:27 1st"; final "Final" | SEEN |
| `GameStatusStringLong` | pre "7:00 PM EST"; live same as short; final "Final", **"Final OT"**, **"Final SO"** | SEEN: use this for fin ""|OT|SO. Counts among 73 finals: 59 "Final", 11 "Final OT", 3 "Final SO" (Period "4"). |
| `Intermission` | "0" | only "0" seen on all 130 rows (live games were all mid-period). Intermission = "1" is INFERRED. |
| Records | `HomeWins`, `HomeRegulationLosses`, `HomeOTLosses`, `HomeShootoutLosses`, `Visitor*` same | W / L / OTL / SOL, **current as of capture, not as of game date** (ROC shows 14-8-0-1 on every ROC row; equals standings). `rec` = `${W}-${RegL}-${OTL}-${SOL}` |
| Colours | NONE | no colour field anywhere |
| Other | `FloHockeyUrl`, `TicketUrl`, `venue_name`, `game_number`, `GameSummaryUrl` (= id) | ignore |

Live evidence IS in the scorebar: 4 live games seen (status 2, e.g. 1029443 CHI 3-2 CLE "08:05 3rd"). Live clock is **time remaining** in period (INFERRED: regulation finals read "00:00"; OT finals read e.g. "04:40"/"01:40" = remaining; gc-clock `game_clock` for finals "00:00:00").
Live status string is "mm:ss Nth" (1st/2nd/3rd, OT presumably "mm:ss OT" INFERRED, SO UNVERIFIED).
**One scorebar call (league-wide, ~316 KB, but it has everything) yields state+score+period+clock+brk+records+start time for any game** - only goals/ids/scorer/PP need a second call. Size is big; consider `numberofdaysback=1&numberofdaysahead=1`-style params (UNVERIFIED that the param narrows it) or a team filter (UNVERIFIED).

Amerks rows (SEEN): 1029394 11/27 ROC 3 SYR 1 Final home; 1029409 TOR 7 ROC 2 Final; 1029416 TOR 2 ROC 3 "Final SO" (ROC won SO, Period "4", PeriodNameShort "OT"); 1029424 CLE 2 ROC 4 Final; **1029448 12/5 ROC 3 BEL 4 "Final", Period "3" = regulation loss (NOT OT/SO)**; 1029477 12/11 @HFD "7:00 PM EST", 1029494 12/12 @SPR "6:05 PM EST", 1029503 12/13 @PRO "3:05 PM EST" (all GameStatus 1, goals "0").
Mapping: state = GameStatus 1->pre, 2->in, 4->post (3: treat as in/post per Intermission+Final text, UNVERIFIED). `us` = side whose code is ROC.

## 2. Team schedule  (schedule-323.json; 110 KB; statviewfeed)
Path: `[0].sections[0].data[]` (array root, 1 section, 72 rows). Each row = `{prop, row}`.
- `row.game_id` "1029077"; `row.date_with_day` "Fri, Oct 2" (**no year**); `row.home_team_city` "Rochester", `row.visiting_team_city` "Toronto" (CITY names, not codes); `row.home_goal_count` / `row.visiting_goal_count` "3" or "-" for unplayed; `row.game_status`.
- `row.game_status`: finals "Final" (19), "Final OT" (2), "Final SO" (2); unplayed = "7:05 pm EST" / "3:05 pm EDT" (lowercase pm, tz abbreviation EST/EDT). No live strings seen in this file (capture had no live ROC game).
- `prop.home_team_city.teamLink` / `prop.visiting_team_city.teamLink` = **team ids** ("323", "335") - use these for home/away and opponent id; map id->code via teams.json.
- Other: `prop.game_center.gameLink` = game id; `prop.tickets_url`, `prop.mobile_calendar.link`, flohockey link.
- Coverage: whole regular season. 72 games; first 1029077 (Oct 2) ... last 1030214 (Apr 10 2027); 23 finals + 49 unplayed (36 home rows count includes both home games). **Rows are chronological**.
- Time is local venue **display** time with EST/EDT, no date year, no epoch. To compute epoch you must parse date_with_day + year inference + time + tz (EST/EDT abbreviation tells offset, but venue tz may differ from ET for non-ET arenas?? row shows ET label even for west games - UNVERIFIED which tz). Scorebar `GameDateISO8601` is exact; use it when the game is within +-7 days, else schedule-only with tz parse. gc-clock `game_date_iso_8601` also gives exact ISO per game (1 call per game).
- Next not-started: first row where `home_goal_count === "-"` (or game_status matches /\d:\d\d [ap]m/i). Last/current: last row whose status starts with "Final", or the scorebar row for a game today. A live game appears in schedule only as ... UNVERIFIED (probably a status like "02:10 2nd" and live score; not seen).
- Sufficient alone for `next` (with tz parse) and for post (final + score + OT/SO via "Final OT"/"Final SO"), and for "none"/pre detection by date. **Not** enough for live (no period/clock) and has no records. Recommend: scorebar primary (exact times+live+records), schedule for `next` beyond the 7-day window.

## 3. gc gamesummary / statview gameSummary / pxpverbose
### 3a. gc-gamesummary (`.GC.Gamesummary`, 62-77 KB for played; **6.6 KB for future games**)
- Status: `meta.status` "4"/"1", `meta.started`, `meta.final`, `meta.period` "3", `meta.game_clock` "00:00:00", `meta.pending_final`, `meta.shootout` ("0" / "2" in 1029416; semantics of 2 unknown), `status_value` "Final" / "Final SO" (SEEN) / " 7:00 PM" pre; `status_title` "End" (final) / "Game Status" (pre). Live strings UNVERIFIED.
- Teams: `home`/`visitor` objects `{id:"323", code, team_code, name, nickname, city...}`; **no record**, **no colours**.
- Goals: `.GC.Gamesummary.goals[]` (excludes shootout). Per goal: `period_id` "1", `time` "12:37" (**elapsed** in period), `s` (number; elapsed seconds **within the period**, e.g. P2 2:06 -> 126), `team_id` "323", `home` "1"/"0", flags as "0"/"1" strings: `power_play`, `short_handed`, `empty_net`, `penalty_shot`, `insurance_goal`, `game_winning`, `game_tieing`; `goal_type`; scorer: `goal_scorer{player_id,jersey_number,team_id,team_code,first_name,last_name}` (**last name separate, plain ASCII in all samples; no hyphens/accents seen in the 7 games**); `assist1_player`, `assist2_player`.
- **NO goal/event id in gc-gamesummary goals.** Ids exist only in pxpverbose (`id`) and statview (`game_goal_id`) - they match (e.g. "155709").
- Penalties: `.penalties[]`: `period_id` "1", `time_off_formatted` "18:25" (**misnomer: elapsed time the penalty was taken**), `s` (number, elapsed in period), `team_id` (team penalised), `home`, `minutes` (number 2/10), `minutes_formatted` "2:00", `penalty_class` Minor/Major/Misconduct, `pp` "1"/"0" (1 for minors/majors; 0 for misconduct), `bench` "0", `penalty_shot`, `lang_penalty_description`, `player_penalized_info`, `player_served_info`. **No served/ended flag, no end time.**
- Shootout: `shootoutDetail[]` (1029416: 6 rows): `home` "1"/"0", `shot_order`, `goal` "1"/"0", `winning_goal`, shooter names. `homeShootout`/`visitorShootout` (numbers) were **wrong/unreliable** in 1029416 (0 and 1 while detail shows home 1 goal, visitor 2 goals - ROC visitor won 3-2 incl. SO winner). **Compute so{us,opp} by summing shootoutDetail goal=="1" per `home`.** Final scores (HomeGoals etc.) include the +1 SO winner goal; `goals[]` does not list it (ROC 3-2 final, 2 goals each in goals[]).
- OT/SO final: `status_value` "Final SO" / scorebar "Final OT"; `periods` has "4" {short_name "OT", length "300"}; goals in period_id "4" for OT goals (INFERRED; no OT goal in the 5 games, no OT game with an Amerks OT goal).
- Per-period score: `goalsByPeriod{home:{"1":1..},visitor:{..}}` (numbers).
### 3b. statview-gameSummary (67-92 KB; 4.7 KB future) - camelCase, differently shaped
- `details{id (number), status "Final", started, final, startTime "5:25 pm EST", GameDateISO8601}`, `hasShootout` (bool), `shootoutDetails[]` (only key present when SO).
- **End time** (2026-12-06, `endTs`): final summaries also carry `endTime` "6:35 pm EST" and `duration` "2:27" (actual puck drop
  `startTime` + duration = `endTime` in all 4 finals: 409 4:08-6:35, 416 4:08-6:39 SO, 424 7:08-9:40, 448 5:25-7:49; every venue
  labelled EST). A future game has `endTime` " EST", `duration` "0". The relay reads `endTime` (else `startTime` + `duration`)
  only when `details.final` is "1". Reliability caveat: the statview is fetched for away games only and is cached per our goal
  count (6 h), so a copy fetched during the game (not final, no end) is often what the post block sees: then start + 2 h 40 min.
  gc-clock has no end time (`updated.*` counters are 0 on finals).
- `periods[]` array: `info{id,shortName,longName}` ("1","2","3","OT"; 4 entries for the SO game), `stats{homeGoals,homeShots,...}`, `goals[]`, `penalties[]`.
- goal: `game_goal_id` "155709" (**the unique id, string**), `team.id` (number 323), `team.abbreviation` "ROC", `time` "12:37", `scoredBy{id (number), firstName, lastName}`, `properties{isPowerPlay,isShortHanded,isEmptyNet,isPenaltyShot,... "0"/"1"}`. `period.longName`.
- penalty: `game_penalty_id` (number), `time`, `minutes` (number), `period.id`, `takenBy`, `againstTeam.id`, `isPowerPlay` (bool), `servedBy`, `description`.
- **No live period/clock/status-clock** in statview (`details` has no period/clock). Not a live call.
### 3c. gc-pxpverbose (`.GC.Pxpverbose[]`, 70-95 KB; `[]` 0.3 KB for future games; ~78 events)
Events: `goal`, `goalie_change`, `penalty`, `shot` (57), `shootout`. goal event: `id` "155709" (**unique game-wide id**), `team_id`, `home`, `period_id`, `time`, `s`, `goal_player_id` (**id only, no name**; name in matching `shot` rows via game_goal_id, or in gamesummary/statview), flags `power_play` `short_handed` `empty_net` etc, `plus[]`/`minus[]` with names. Goal ids not contiguous (155709, 155710, 155712, 155716...) - fine as ids, order by (period_id, s).
### 3d. Best single call for live goals+id+name
- statview-gameSummary gives id + last name + team + flags in one array (82 KB) but NO period/clock.
- gc-gamesummary gives name+team+flags + `meta.period/game_clock/status` + penalties + shootoutDetail, 62-77 KB, but NO goal id.
- Recommended live pair: scorebar (clock/score/period/brk, shared by all games) + **one** of statview-gameSummary (id+name) only when scoreboard goal count changes. Synthesising an id from gc-gamesummary instead: `{gameId}-{period_id}-{s}` (stable: (period, elapsed-sec) unique per goal in practice; INFERRED, matches no real id) - but spec says `{gameId}-{goal event id}`, so use `game_goal_id` / pxpverbose `id` ("155709" -> "1029448-155709").
- Sizes: KB (1029448): clock 2.8, gamesummary 70.5, preview 56.3, pxpverbose 93.1, statview 82.1, scorebar 316, schedule 110, standings 74, teams 12.6, bootstrap 42. Future game: gamesummary 6.6, statview 4.7, pxpverbose 0.3.

## 4. gc-clock (`.GC.Clock`, ~2.8 KB - cheapest per-game call)
`period` "3" ("4" = OT incl. SO finals), `game_clock` "00:00:00" (**hh:mm:ss**, remaining INFERRED), `started` "1"/"0", `final` "1"/"0", `status` "4"/"1" (SEEN; "2" live INFERRED from scorebar), `progress` "Final", "Final SO", pre " 7:00 PM"(leading space), `progress_short` "Final" / "Pre-Game", `period_name` "3rd" / "OT" / "1st", `home_goal_count`/`visiting_goal_count` "3"/"4", `home_team{team_id,team_code,...}`, `visiting_team{...}`, `game_date_iso_8601` "2026-12-05T17:05:00-05:00", `timezone`.
Extra useful: `scoring{home:{"1":"1","2":"2","3":"0","4":"0","SO":"0"},visiting:{...}}` (SO key appears only in SO game, 1029416: visiting SO "1", home SO "0" i.e. a 1-goal SO tally = the winner credited; real SO goals 2-1), `shots_on_goal`, `power_play{total{home,visiting},goals{...}}` (season-to-date-in-game counts, NOT current PP), `updated{clock,goals,penalties,...}` counters (all 0 final).
- **NO intermission field** in gc-clock (scorebar has `Intermission`). No PP-in-progress indicator.
- clock + goals + score + period in one 2.8 KB call: yes (score, period, clock, status, per-period scoring); goals/scorers: no.

## 5. teams.json (`.SiteKit.Teamsbyseason[]`, 32 teams, fields id, name, city, code, nickname, team_caption, division_id, division_long_name, division_short_name, team_logo_url)
| code=id | code=id | code=id | code=id |
|---|---|---|---|
| ABB=440 | BAK=402 | BEL=413 | CGY=444 |
| CLT=384 | CHI=330 | CLE=373 | CV=445 |
| COL=419 | GR=328 | HAM=457 | HFD=307 |
| HSK=437 | HER=319 | IA=389 | LAV=415 |
| LV=313 | MB=321 | MIL=327 | ONT=403 |
| PRO=309 | **ROC=323** | RFD=372 | SD=404 |
| SJ=405 | SPR=411 | SYR=324 | TEX=380 |
| TOR=335 | TUC=412 | UTC=390 | WBS=316 |
Codes are NOT 3-letter uniformly (CV, GR, IA, LV, MB, SD, SJ are 2). The 32 codes in scorebar `HomeCode/VisitorCode` equal the teams.json set exactly (verified). Team field in teams.json is `code` (scorebar `HomeCode`, standings `team_code`).
**Colours: none** in any fixture (only "Colorado" matched a grep). A 32-key colour table must be hand-authored.

## 6. standings.json (`.SiteKit.Statviewtype[]`; 34 entries = 2 conference header objects `{name,repeatheader}` + 32 team rows)
Filter rows with `team_code`. ROC row: wins "14", losses "8" (regulation), ot_losses "0", shootout_losses "1", points "29", games_played "23", streak "0-1-0-0", streak_wl, rank 5 (number).
**rec = `${wins}-${losses}-${ot_losses}-${shootout_losses}` = "14-8-0-1"** (check on LAV: 14-6-3-1 = 24 GP, 32 pts = 28+3+1 OK). Ignore `reg_losses`/`reg_ot_losses` (inconsistent: ROC reg_ot_losses 8). Also available: `ties` "0", `home_record` "5-5-1-1", `visiting_record`, `past_10`. Matches scorebar `*Wins/*RegulationLosses/*OTLosses/*ShootoutLosses` for the same team, so scorebar alone can supply `rec` for both teams (standings call is optional).

## 7. REDACTED / secrets audit
- `"key": "REDACTED"` appears exactly once per file in `Parameters.key` of 35 files: scorebar, teams, standings, and every game-*-gc-{clock,gamesummary,preview,pxpverbose} (28 files). Not in schedule-323.json, bootstrap.json, or the 7 statview-gameSummary files (those carry no key param).
- bootstrap.json not committed (contains a public Firebase web key).
- No emails, 32-hex keys, phone numbers or personal data found. Public data only (player names, venue, audio/ticket URLs). `private_notes` in gamesummary meta contains free text ("Rochester time out 19:36 3rd period") - harmless but unfiltered operator notes.
- git: the curated fixtures below and tools/capture/ahl_capture.sh are committed; the rest of the capture stays local (see "Committed fixtures").

## 8. Gaps (UNVERIFIED unless marked)
1. **Intermission**: scorebar `Intermission` seen only "0"; expected "1" during a break with GameStatusString probably "Intrmssn"/"End 1st"-like (unknown) and GameClock "00:00" or break time remaining. **No intermission time-remaining field exists** in any fixture -> board `clock` in a break should be "" (spec allows). Detect break by `Intermission=="1"` (INFERRED) and fall back: status string not matching /^\d\d:\d\d \w+$/ while GameStatus=="2".
2. **Live gc-clock/gamesummary/pxpverbose payloads**: none captured (all Amerks games final/future; only 4 league-wide live rows in scorebar). `status` "2" and `final` "0" INFERRED; ok to treat `final=="1"` and `status=="4"` as post.
3. **Power play**: no "current PP" field anywhere. Best derivation: from gc-gamesummary `penalties[]` (or statview), absolute elapsed = (period_id-1)*1200 + s (OT period length 300); active if abs_start + minutes*60 > now_elapsed where now = (period-1)*1200 + (periodLength - remaining); side = opposite of `team_id`; clock = remaining of the penalty. Limits: no end flag, minors end early on a PP goal (a goal with power_play "1" by the non-penalised team after the offence), coincident/4-on-4/major handling, penalties carried across periods fine with absolute time, 5-on-3 shows 2 active. Spec already says amerks `pp` best-effort / null when unsure. Also `shots_on_goal`/`power_play.total` is season-in-game totals, not state.
4. **OT/SO live**: period "4" with clock counting down from 05:00; SO live (PeriodNameShort "SO", shootoutDetail growing, `scoring.SO` keys) UNVERIFIED. Scorebar quirk: SO finals sometimes report PeriodNameShort "OT" - always take `fin` from GameStatusStringLong ("Final OT" / "Final SO"), `per` for live from PeriodNameShort but treat live-OT-with-shootoutDetail as SO.
5. **Goal ids**: gc-gamesummary has none; use statview `periods[].goals[].game_goal_id` or pxpverbose `id`. For a live game, id ordering/timing relative to scorebar score update is unknown (a goal may appear in the scorebar before game_goal_id is published, or vice versa) - suggest building event from the second call only and using its last our-team goal by (period_id, s).
6. **Scorer name edge cases**: no hyphen/accent/multi-word last names among the 7 captured games' goals; spec fold/clean rules still needed (names e.g. "Benoit-Olivier" is first name).
7. **Start-time for schedule-only games** beyond +-7 days: local-venue display time in ET abbreviation; scorebar/clock give exact ISO with offset, so use those within window.
8. **Status code 3** and any postponed/cancelled strings ("PPD", "Postponed") unknown; `GameStatusString` for postponed unseen.
9. `GameClock` live resolution: mm:ss (scorebar) vs hh:mm:ss (clock); live remaining vs elapsed is INFERRED (remaining).
10. Rate/size: scorebar 316 KB is large for a 20 s away-game poll (spec upstream cache TTL 20 s); a gc-clock 2.8 KB + statview/gamesummary on goal-count change is much cheaper. Whether scorebar accepts `team_id`/narrower day params is untested.

## 9. Committed fixtures
Curated subset in this directory (all with `key` "REDACTED" where a key param exists):
- `schedule-323.json`, `standings.json`
- `game-{1029409,1029416,1029424,1029448,1029477}-gc-clock.json`
- `game-{1029409,1029416,1029424,1029448,1029477}-statview-gameSummary.json`
- Synthesized (section 10): `game-1029424-gc-clock-LIVE.json`, `game-1029424-gc-clock-INT.json`, `game-1029416-gc-clock-SO-LIVE.json`

Not committed: scorebar, bootstrap, teams, every gc-pxpverbose / gc-preview / gc-gamesummary, and the 1029394 / 1029494 / 1029503
files. They live only in `.local-research/ahl/ht-2026-12-05/` (untracked).

## 10. Synthesized (R4; replace with the real 12/11 live capture in Task 2.8)
No live Amerks payload exists yet, so three gc-clock files are copies of real finals with only these `.GC.Clock` fields edited
(everything else, incl. `Parameters`, `scoring`, `shots_on_goal`, `game_date_iso_8601`, is the real final's):
| File | From | Edits |
|---|---|---|
| `game-1029424-gc-clock-LIVE.json` | 1029424 (ROC 4 @ CLE 2) | status "2", started "1", final "0", period "2", period_name "2nd", progress "08:05 2nd", progress_short "In Progress", game_clock "00:08:05", home_goal_count "2", visiting_goal_count "4" (2nd, 11:55 elapsed: all six goals, last at 2nd 10:42, are in, so the real summary applies unfiltered) |
| `game-1029424-gc-clock-INT.json` | 1029424 | status "2", started "1", final "0", period "1", period_name "1st", progress "00:00 1st", progress_short "In Progress", game_clock "00:00:00", home_goal_count "0", visiting_goal_count "2" (end of 1st: ROC 1:06, 4:39; tests filter the summary to period 1 goals) |
| `game-1029416-gc-clock-SO-LIVE.json` | 1029416 (ROC 3 @ TOR 2, Final SO) | status "2", started "1", final "0", period "4", period_name "SO", progress "Shootout", progress_short "In Progress", game_clock "00:00:00", home_goal_count "2", visiting_goal_count "2" (tied after OT; tests slice `shootoutDetails.*TeamShots` to the first two attempts each) |

The live strings (`progress`, `progress_short`, `period_name` "SO") and the R3 intermission shape (live + period 1-3 + clock
"00:00:00") are guesses; whether goal counts include the SO winner during a live shootout is unknown.

## 11. Edge CPU and HockeyTech calls (Task 2.7, deploy 0febb4a5, 2026-12-06)
`wrangler tail` covered 9 `/board` requests, 60 s apart, with roc in `post`. Only the numbers were kept.

> **Plan note (2026-12-06):** Rob is on Workers Paid ($5/month, 10M requests and 30M CPU-ms a month included). The free plan's 10 ms CPU limit does not apply, so the 9-29 ms below is fine at no extra cost. "Under 10 ms" is a nice-to-have, not a target that blocks anything.

- **CPU:** 9-29 ms per request, average 19 ms. All 9 outcomes were `ok`, none `exceededCpu`. **Target is under 10 ms: not met.**
- **Wall time:** 51-476 ms.
- **HockeyTech calls:** 12 in all. 4 requests made schedule + standings + the clock of the last game; 5 made none.

**Cause, from local profiling with the real fixtures:**
- Warm JavaScript per request is about 1-3 ms locally, roughly 3-8 ms on the edge. Bills and Sabres re-fetch and re-parse their ESPN/NHL bodies each request; there is no isolate cache for them.
- The rest is cold-isolate cost:
  - static import of the mock fixtures: about 7 ms locally, bundle 1.04 MB vs 77 KB without;
  - the first `Intl.DateTimeFormat`: about 10 ms locally.
- On workers.dev the only cache is isolate memory, so isolate churn, not the TTLs, sets the HockeyTech call count. Each cold isolate costs 3 calls.

**Proposed, not done:**
- lazy `import()` of the mocks in `handleMock`;
- isolate caches of the derived ESPN/NHL results;
- keeping the parsed schedule rows in `htCache`.

**After the CPU fixes (deploy c8f498bc, commits 9e0a37d..ea40757; 10 requests, 60 s apart):**
- **Warm isolate:** 2-9 ms. Under target; it was 18-21 ms.
- **Cold isolate:** 14-29 ms, each with 3 HockeyTech calls. 6 of the 10 requests landed on a cold isolate.
- **Summary:** average 14.7 ms (was 19), max 29 ms, wall max 517 ms. All outcomes `ok`.
- **What is left is cold start:** the bundle is 1.15 MB because the mocks are wrapped lazily but still shipped, plus first `Intl` and the HockeyTech refetch. `minify = true` would roughly halve the bundle (628 KB). It isn't done: it's a config change, for later.

**After `minify = true` (deploy cefed9c0; bundle 629 KB; 9 requests, 60 s apart):**
- **Cold:** 14-27 ms (7 of 9 requests). Before minify it was 14-29 ms.
- **Warm:** 5-9 ms.
- **Summary:** average 17.6 ms. All outcomes `ok`.
- **Conclusion:** minify barely moved cold CPU. The cold cost is refilling every cache: three HockeyTech fetches plus the ESPN/NHL bodies and first `Intl`, not script size. With 60 s spacing most requests land on a cold isolate.
