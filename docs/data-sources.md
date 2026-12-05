# Hockey data sources (researched 2026-12-05)

All requests were plain GETs with a generic User-Agent; no keys. Fixtures are under `fixtures/`.
No Sabres game was live during the research window (BUF played Dec 4 at VAN, next game Dec 6 vs SEA), so there are NO live-game fixtures. Live-state paths marked (unverified) come from the schema of finished games plus general knowledge of the API, not from a live capture. Re-verify during a live game.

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
Observed gameState: FUT, OFF (finished games show OFF in schedule/score, not FINAL; FINAL also exists on live-ish transition). PRE/LIVE/CRIT (unverified, from documented values; CRIT = last 5 min close game).
Score now: `games[]` with `id`, `gameState`, `startTimeUTC`, `awayTeam{abbrev,score,sog}`, `homeTeam`, `periodDescriptor`, `clock`, `goals[]` (per-goal summaries in the score feed; check on a live day), `gameOutcome`.
Landing: `gameState`, `periodDescriptor{number,periodType,maxRegulationPeriods}`, `clock{timeRemaining,secondsRemaining,running,inIntermission}`, `awayTeam/homeTeam{abbrev,score,sog,logo}`, `summary.scoring[].goals[]` (`eventId`, `name.default`, `teamAbbrev.default`, `timeInPeriod`, `strength` (ev/pp/sh), `goalModifier`, `situationCode`, `awayScore/homeScore`, `assists[]`). For a live game landing also carries `situation` (unverified; contains strength/time remaining and `situationDescriptions` such as PP).
Play-by-play: top level `gameState`, `clock`, `periodDescriptor`, `displayPeriod`, `maxPeriods`, `gameOutcome`, `plays[]`, `rosterSpots[]` (names for ids). Each play: `eventId`, `sortOrder`, `typeDescKey` (goal, penalty, period-start, period-end, game-end, shootout-complete, shot-on-goal, ...), `situationCode`, `periodDescriptor`, `timeInPeriod`, `timeRemaining`, `details`. Goal details: `scoringPlayerId`, `assist1PlayerId`, `eventOwnerTeamId`, `awayScore`, `homeScore`, `shotType`. Penalty details: `descKey`, `duration`, `committedByPlayerId`, `eventOwnerTeamId`.
- Stable goal id: `{gameId}-{eventId}`. eventId is unique per game but NOT monotonic (shootout goal eventIds 354/358 appear after OT events 1200+); order with `sortOrder`.
- Shootout: periodType SO, goals have no scoringPlayerTotal; running scores stay tied. Final result type from `gameOutcome.lastPeriodType` (OT/SO).
- situationCode is 4 digits: away goalie, away skaters, home skaters, home goalie (e.g. 1551 even strength, 1451 away 4 skaters v 5 home, 0651 away pulled goalie). Power play = skater counts differ; the team with MORE skaters is on the PP. Use the latest play's code only as a hint; the last play may be stale.
- Scorer name needs `rosterSpots` lookup in pbp, or `summary.scoring` in landing (names inline). Landing is the cheaper source for goals.
- Colors: none in NHL API. Logos are SVG URLs (not wanted).
- Intermission: `clock.inIntermission` (true between periods).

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
Caveat: no live capture was possible. Test again on Dec 6 (BUF at SEA, 2026-12-07T01:00Z = 8:00 PM EST on Dec 6) with `curl -L`.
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
