# Real NHL capture: game 2026020481, BUF @ SEA, Sun 2026-12-06 (final BUF 3-5 SEA)

Captured once a minute (landing, score/now) and every 5 min (play-by-play) by `tools/capture/nhl_live.sh`. The full capture
(467 files, 14 MB) is kept outside git in the ignored `.superpowers/captures/2026020481/`; only the snapshots below that a
test needs, or that document a state, are committed. File names keep the capture's UTC timestamp. BUF is the AWAY team
(`situationCode` = away goalie, away skaters, home skaters, home goalie).

| File | Moment | Why it is here |
|---|---|---|
| `20261207T010633Z-landing.json` | last `PRE` sample, 0-0 | pre-game shape: no period, no clock, no `situation` |
| `20261207T010734Z-landing.json` | first `LIVE`, 1st 20:00, clock not running | first live shape; `summary` has no goals yet |
| `20261207T011135Z-landing.json` | 1st 18:21, 0-0, running | even strength: the landing has NO `situation` key |
| `20261207T012741Z-landing.json` | 1st 9:32, SEA 5-on-4 | SEA power play, `situationCode` 1451, `timeRemaining` 02:00 (also tracked as `../sog-pp/landing-LIVE-481-pp.json`) |
| `20261207T012741Z-score-now.json` | same minute | the matching `score/now` for that live moment (league-wide, 6 games; this game's entry has `clock`, `period`, per-goal `goals[]` and the same `situation` as the landing) |
| `20261207T013243Z-landing.json` | 1st 7:31, SEA 5-on-4 | SEA power play with NO `timeRemaining` / `secondsRemaining` in `situation` (the pp has no clock) |
| `20261207T013444Z-landing.json` | 1st 7:08, BUF 5-on-4 | BUF power play, `situationCode` 1541, `timeRemaining` 02:00 |
| `20261207T013745Z-landing.json` | 1st 5:06, BUF 5-on-4 | BUF power play with NO `timeRemaining` in `situation` |
| `20261207T013644Z-pbp.json` | 1st 5:39, play-by-play | `situationCode` 1551/1451/1541 on plays, two penalties, one goal |
| `20261207T014849Z-landing.json` | 1st intermission (16:14 left of the break) | `inIntermission: true`, period number still 1, no `situation` |
| `20261207T023407Z-landing.json` | 2nd 6:29, BUF 5-on-4 | BUF power play mid-penalty: `timeRemaining` 01:06 |
| `20261207T024612Z-landing.json` | 2nd 1:12, SEA 5-on-4 | SEA power play whose `situation.timeRemaining` (01:43) exceeds the period clock: it runs on into the next period |
| `20261207T024913Z-landing.json` | 2nd intermission, 0-3 | `inIntermission: true`, period number still 2, and a STALE SEA power play (1451, 00:31) left in `situation` |
| `20261207T031022Z-landing.json` | 3rd 17:45, BUF 1-3 | the minute after the first BUF goal (J. Quinn, eventId 823); `summary.scoring` already lists it |
| `20261207T033431Z-landing.json` | 3rd 4:50, BUF 2-4 | first `CRIT` |
| `20261207T033933Z-landing.json` | 3rd 0:35, BUF 3-4, `CRIT` | BUF goalie pulled: `situationCode` 0651, BUF `situationDescriptions` `["EN"]`, strength 6; NOT a power play |
| `20261207T034134Z-landing.json` | BUF 3-5, 00:00 | `FINAL`, the first sample after the horn (no `summary.iceSurface`) |
| `20261207T040945Z-landing.json` | 28 min later | `OFF` |

The capture has no overtime or shootout and no 5-on-3. It does have both a BUF and a SEA power play, so the pp mapping is
tested on real data for both sides. `situation` is absent at even strength; a power play runs on into the next period, and the landing keeps its `situation` through the intermission.
