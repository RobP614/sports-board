# Hockey data sources (researched 2026-12-05)

All requests were plain GETs with a generic User-Agent; no keys. Fixtures are under `fixtures/`.
The research window (2026-12-05) had no live Sabres game, so the first pass had NO live-game fixtures. The live paths marked (unverified) were checked on 2026-12-06 against a real capture of BUF @ SEA (game 2026020481, final BUF 3-5 SEA); see "Verified live (2026-12-06)" below. Fixtures: `relay/test/fixtures/nhl/live/` (README lists each).

Fixture games: 2026020462 (ESPN 401892857) BUF 6-4 @VAN, final in regulation; 2026020441 (BUF 2-3 @EDM) went to a shootout, so it is the OT/SO sample (NHL API only; no ESPN copy saved).

## Part A: Buffalo Sabres

### NHL API (api-web.nhle.com) - works, no key
Notes: several endpoints answer 307 to a dated URL, so follow redirects (curl -L). **From Cloudflare Workers the API answers 429 (retry-after 14) unless a User-Agent is sent** (Workers send none by default; verified 2026-12-05 from the edge). The relay sends `relay/src/http.ts` UPSTREAM_HEADERS. Send Accept-Encoding gzip (workers do this by default).

| Endpoint | Size | Notes |
|---|---|---|
| /v1/club-schedule-season/BUF/now (-> /BUF/20262027) | 15.8 KB (whole season, 82 games) | schedule + results |
| /v1/score/now (-> /v1/score/2026-12-04) | 5.6 KB (that day's league games) | scoreboard; `currentDate` shows what "now" is |
| /v1/gamecenter/{id}/landing | 2.5-4.4 KB | header, scoring summary |
| /v1/gamecenter/{id}/play-by-play | 11-12.5 KB finished game (grows during live) | full events |
| /v1/gamecenter/{id}/boxscore | 13 KB | not needed |

Schedule: `games[]` -> `id`, `gameDate`, `startTimeUTC` (convert to ET; `easternUTCOffset` is on landing/pbp; schedule has `clubTimezone`/`clubUTCOffset` at top level), `gameState`, `gameScheduleState`, `awayTeam.abbrev`/`homeTeam.abbrev` (+ `.score` once played, `.commonName.default`, `.placeName.default`, `.logo`), `gameOutcome.lastPeriodType` (REG/OT/SO, only on finished games). Home/away = which side `abbrev == "BUF"`. Next game = first game with gameState FUT/PRE.
Observed gameState: FUT, OFF (finished games show OFF in schedule/score, not FINAL; FINAL also exists on live-ish transition). PRE/LIVE/CRIT/FINAL: verified live 2026-12-06 (below).
Score now: `games[]` with `id`, `gameState`, `startTimeUTC`, `awayTeam{abbrev,score,sog}`, `homeTeam`, `periodDescriptor`, `clock`, `goals[]` (per-goal summaries in the score feed; check on a live day), `gameOutcome`.
Landing: `gameState`, `periodDescriptor{number,periodType,maxRegulationPeriods}`, `clock{timeRemaining,secondsRemaining,running,inIntermission}`, `awayTeam/homeTeam{abbrev,score,sog,logo}`, `summary.scoring[].goals[]` (`eventId`, `name.default`, `teamAbbrev.default`, `timeInPeriod`, `strength` (ev/pp/sh), `goalModifier`, `situationCode`, `awayScore/homeScore`, `assists[]`). A live landing carries `situation` only while skater counts are uneven (verified live 2026-12-06, below).
Play-by-play: top level `gameState`, `clock`, `periodDescriptor`, `displayPeriod`, `maxPeriods`, `gameOutcome`, `plays[]`, `rosterSpots[]` (names for ids). Each play: `eventId`, `sortOrder`, `typeDescKey` (goal, penalty, period-start, period-end, game-end, shootout-complete, shot-on-goal, ...), `situationCode`, `periodDescriptor`, `timeInPeriod`, `timeRemaining`, `details`. Goal details: `scoringPlayerId`, `assist1PlayerId`, `eventOwnerTeamId`, `awayScore`, `homeScore`, `shotType`. Penalty details: `descKey`, `duration`, `committedByPlayerId`, `eventOwnerTeamId`.
- Stable goal id: `{gameId}-{eventId}`. eventId is unique per game but NOT monotonic (shootout goal eventIds 354/358 appear after OT events 1200+); order with `sortOrder`.
- Shootout: periodType SO, goals have no scoringPlayerTotal; running scores stay tied. Final result type from `gameOutcome.lastPeriodType` (OT/SO).
- situationCode is 4 digits: away goalie, away skaters, home skaters, home goalie (e.g. 1551 even strength, 1451 away 4 skaters v 5 home, 0651 away pulled goalie). Power play = skater counts differ; the team with MORE skaters is on the PP. Use the latest play's code only as a hint; the last play may be stale.
- Scorer name needs `rosterSpots` lookup in pbp, or `summary.scoring` in landing (names inline). Landing is the cheaper source for goals.
- Colors: none in NHL API. Logos are SVG URLs (not wanted).
- Intermission: `clock.inIntermission` (true between periods).

### Verified live (2026-12-06, BUF @ SEA 2026020481, 467 captured files; SPEC 11 item 1)
BUF was the away team; final BUF 3-5 SEA in regulation. Timeline (UTC): FUT until ~00:30, `PRE` from 00:37 (23 min before puck drop), `LIVE` from 01:07:34, `CRIT` 03:34-03:40, `FINAL` 03:41:34, `OFF` 04:09:45.
- **LIVE vs CRIT:** both mean in progress; the relay maps both to `in`. `CRIT` began at 4:50 left in the 3rd with BUF down 2-4 (previous sample 5:21 was `LIVE`), so it is the last-5-minutes flag, not tied to a one-goal game, and it stayed through 0:06. The next sample was `FINAL` (3-5, clock `00:00`), which lasted 28 min before `OFF`. `LIVE` was already reported at 20:00 with the clock not running (puck drop), 7.5 min after the scheduled start; before that `PRE` has no `periodDescriptor` and no `clock`.
- **`clock.timeRemaining`:** a zero-padded `"MM:SS"` string (`"20:00"`, `"09:32"`, `"00:06"`) counting down, with `secondsRemaining` (int) and `running` (bool). `running` is false in every stoppage and the displayed clock stays frozen (e.g. `12:30` for 3 samples), then jumps. The relay's `clockOf` drops one leading zero (`"09:32"` -> `"9:32"`).
- **`inIntermission`:** `false` until the period clock reaches 0:00, then `true` on the next sample with `periodDescriptor.number` still the period that just ended (1 then 2, never the next). During the break `timeRemaining` is the BREAK countdown (first seen `16:14`/`16:19`, down to `01:04`; about 17 min total), not the period clock. It flips back to `false` when the break clock reaches 0, with the next period number and `20:00` (clock stopped); the clock starts running 2-3 min later (`19:50` in the 2nd, `19:30` in the 3rd). Both breaks behaved the same (01:48:49 and 02:49:13).
- **`summary.scoring` during play:** present and current. From puck drop it has an entry per period (`goals: []` before a goal); in all 212 live landings the goals listed always equalled the two team scores, so no lag between score and the goal list. Goal fields: `eventId` (int), `name.default` ("J. Quinn": first initial and last name), `firstName`/`lastName`, `teamAbbrev.default`, `timeInPeriod`, `strength` (`ev`), `goalModifier` (`none`), `situationCode`, `awayScore`/`homeScore`. Before puck drop (`PRE`) the landing has no `summary` at all. `summary.penalties` is also present live; `summary.iceSurface` exists only while `LIVE`/`CRIT`.
- **`landing.situation` during a power play:** the key is ABSENT at even strength (no `situation: null`, no 1551 code) and at the start of play. It carries `situationCode`, `homeTeam{abbrev, strength, situationDescriptions?}`, `awayTeam{...}`, and usually `timeRemaining` (`"02:00"`) with `secondsRemaining`. The side on the power play has the higher `strength` and `situationDescriptions: ["PP"]`. Confirmed for both sides: SEA PP (`1451`, away 4 v home 5) and BUF PP (`1541`, 5 v 4), several times each. Details: (a) `timeRemaining` is the penalty time left, not the period clock: it can exceed it (01:43 left with 1:12 in the period) because the penalty runs into the next period; (b) in some samples `situation` has NO `timeRemaining`/`secondsRemaining` (seen on a SEA PP at 7:31 and a BUF PP at 5:06 of the 1st), so the pp clock is sometimes unknown (`""`); (c) the power play SURVIVES the intermission: the 2nd intermission landing still shows SEA `1451` with `00:31`, so the relay does not read `pp` while `inIntermission` is true; (d) a pulled goalie reads `0651` with the pulling team `situationDescriptions: ["EN"]` and strength 6 (BUF at 0:35 of the 3rd): not a power play. `score/now` carries the same `situation` per game.
- **`sog`:** `awayTeam.sog` / `homeTeam.sog` on the landing, running totals for the whole game (BUF/SEA 0/0 at puck drop, 11/10 after the 1st, 27/17 after the 2nd, 37/22 final), also available from `score/now`. There are NO per-period shots anywhere in the landing (`summary` keys are only `iceSurface`, `penalties`, `scoring`, `threeStars`), so period shots would be a difference of two totals, which only works if the first-intermission total is remembered; the relay keeps `perSum.sog` null.
- **Play-by-play (every 5 min, 10-135 KB):** `situationCode` is on every play; penalties carry the pre-penalty code (`1551`), so the code on the NEWEST play can lag the landing's `situation`. The landing's `situation` is the source for `pp`.

### ESPN unofficial (site.api.espn.com) - works, no key
| Endpoint | Size |
|---|---|
| /hockey/nhl/scoreboard | 123 KB (4 games that day; large) |
| /hockey/nhl/teams/buf | 21 KB |
| /hockey/nhl/teams/buf/schedule | 1.44 MB (84 events, whole season, huge) |
| /hockey/nhl/summary?event=401892857 | 42 KB final; 16.5 KB future |

- teams/buf: `team.color` = 00468b, `team.alternateColor` = fdb71a (hex, no #); `team.nextEvent[0]` = `{id, date (ISO UTC), name, competitions[0].competitors[]{homeAway, team{abbreviation}}}`; nextEvent was 401892876 BUF @ SEA 2026-12-07T01:00Z.
- Scoreboard colors: `events[].competitions[0].competitors[].team.color/alternateColor` (e.g. VAN 003e7e/008752).
- Scoreboard: `events[].status.type.name` (STATUS_SCHEDULED/IN_PROGRESS/FINAL; also STATUS_END_PERIOD for intermission, unverified), `status.period`, `status.displayClock`, `competitors[].score`, `competitors[].linescores[]`. `competitions[0].situation` and `details` are null for this finished game; may carry power play info live (unverified). Shootout/OT shown in `status.type.detail` ("Final/OT", "Final/SO" - unverified).
- summary: `plays[]` with `id` ("401892857000002110" - stable unique), `type.text`, `scoringPlay`, `text` (includes scorer and assists), `period.number`, `clock.displayValue`, `awayScore/homeScore`, `strength.text` (Even Strength / Power Play), `participants[]{type: scorer|assister}`. Penalties appear as plays with type text e.g. "Holding", "Tripping" but no skater count; PP state is derived only from the strength text of subsequent plays. `header.competitions[0]` has status and competitors.
- Heavy payloads: scoreboard 123 KB and schedule 1.4 MB would need trimming in the Worker. Cache-friendly but ESPN is unofficial and undocumented.

### Recommendation (Sabres)
Primary: NHL api-web.nhle.com. Smaller, official-structure, has a real situationCode (skater counts), clock.inIntermission, explicit gameOutcome.lastPeriodType, stable eventId.
- Schedule/next game: club-schedule-season/BUF/now (16 KB), cache for hours.
- Live: /gamecenter/{id}/landing (2-4 KB) every 10-15 s for score/clock/period/goals; fetch play-by-play only for PP/penalty state (use latest situationCode) or fall back to landing's situation.
- Team colors: hardcode (BUF 00468b / fdb71a; opponents from a static table of 32 teams, or ESPN teams endpoint once).
Fallback: ESPN scoreboard (or summary) for score/clock/status and ESPN `team.color` data; cross-check by team abbreviation. ESPN event ids differ from NHL game ids; map via date + team abbreviations.
Live capture done on Dec 6 (BUF at SEA, 2026-12-07T01:00Z = 8:00 PM EST on Dec 6); findings below.
Timezone check: 2026-12-07T01:00Z in December is EST (UTC-5) = 8:00 PM Dec 6 ET.

## Part B: Rochester Americans (AHL)

### ESPN coverage
`/hockey/ahl/scoreboard` returns `400 {"code":400,"message":"Failed to get events endpoint."}` (saved in fixtures/ahl/espn-ahl-scoreboard.json). The ESPN site API's hockey index did not list an AHL league. Conclusion: ESPN does not cover the AHL.

### Keyless schedule feeds
- amerks.com has "Calendar Schedule", "Printable Schedule" (both PDFs on team-rochesteramericans.production.carbonhouse.com, 5.8 MB, image-based, not machine readable) and a "Stanza" calendar import (stanzacal.com/@ahl-rochesteramericans). Stanza is a JS app; I found no direct .ics/webcal URL without running JS, so none saved. No official iCal/RSS feed found. (theahl.com/feed is a WordPress news RSS, not a schedule.)
- The amerks.com homepage and /games page server-render the last game and the next 5 upcoming games as HTML (opponent in img alt, Home/Away label, date, time ET). Saved as fixtures/ahl/amerks-games-page.html. Scraping that page is a fragile HTML scrape; check amerks.com terms before relying on it.
- theahl.com pages load lscluster.hockeytech.com (the HockeyTech/LeagueStat "statview" client). The data feed behind it requires a site key embedded in page JS; I did not extract or call it.

### Terms of Use
- theahl.com Terms of Use (saved: fixtures/ahl/theahl-terms-of-use.html, https://theahl.com/terms-of-use): content is owned/licensed by the AHL; may not be copied, reproduced, republished, or distributed for any commercial enterprise without prior written consent; and you may not use "deep-link", "page-scrape", "robot", "spider" or other automatic devices/programs to access, acquire, copy or monitor any portion of the Site or Content. A personal non-commercial gift board polling a relay is a gray area, but automated access is expressly barred without consent. theahl.com robots.txt sets Crawl-delay: 10 and disallows only /wp-admin/.
- HockeyTech (owned by FloSports since Oct 2021): hockeytech.com site is behind Cloudflare and returned 403 to curl; I did not find a published API terms of use or a public developer/licensing program. Their site offers a contact form and support.hockeytech.com; the feeds appear to be offered to league and club customers. Contact them (or the AHL / Amerks) for permission.
- Open-source projects (describe only): community HockeyTech wrappers and other AHL/CHL/PWHL scrapers call the HockeyTech "statview" JSON-feed endpoint on lscluster.hockeytech.com using a per-league client code and a public site key lifted from the league site's JavaScript. This is unsanctioned reuse of a key meant for the site itself and the key can be rotated. We did not use or record it.

### Amerks next 3 games (amerks.com, fetched 2026-12-05)
1. Sat Dec 5, 5:05 PM - vs Belleville Senators (home)
2. Fri Dec 11, 7:00 PM - at Hartford Wolf Pack (away)
3. Sat Dec 12, 6:05 PM - at Springfield Thunderbirds (away)
(then Sun Dec 13 3:05 PM at Providence Bruins; Wed Dec 16 7:05 PM vs Syracuse Crunch.) Last game: Wed Dec 2 at Cleveland Monsters, W 4-2.

### Recommendation (Amerks)
No clean keyless, licensed source. Options, in order: (1) ask the Amerks/AHL (or HockeyTech) for permission or a sanctioned feed; (2) for schedule only, hand-maintain or one-time-import the season schedule (72 games) as a static JSON bundled with firmware/relay (schedule changes rare); (3) scrape the amerks.com games page for next/last game only (low frequency; consistent with personal non-commercial use, still against the letter of the AHL terms); (4) skip live scoring for the Amerks. Avoid the HockeyTech key route.
