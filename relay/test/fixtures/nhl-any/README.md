# Any-team NHL captures (2026-12-29 evening ET)

Public GET requests, trimmed to the fields the relay reads plus ids. Schedules keep the games from 2026-12-23 to
2027-01-08. Times are UTC.

| File | Source | Captured |
|---|---|---|
| `schedule-CHI.json`, `schedule-VGK.json`, `schedule-LAK.json`, `schedule-UTA.json` | `https://api-web.nhle.com/v1/club-schedule-season/<TEAM>/now` | 2026-12-30T00:09Z |
| `standings.json` | `https://api-web.nhle.com/v1/standings/now` | 2026-12-30T00:09Z |
| `espn-scoreboard.json` | `https://site.api.espn.com/apis/site/v2/sports/hockey/nhl/scoreboard` | 2026-12-30T00:09Z (five games just started, six scheduled) |
| `espn-scoreboard-20261228.json` | the same with `?dates=20261228` | 2026-12-30T00:14Z (all final; has `LA`) |
| `schedule-TBL.json`, `schedule-NSH.json` | `https://api-web.nhle.com/v1/club-schedule-season/<TEAM>/now` | 2026-12-30T00:13Z |
| `landing-LIVE-628.json` | `https://api-web.nhle.com/v1/gamecenter/2026020628/landing` | 2026-12-30T00:13:36Z (NSH at TBL, 1st 18:06, TBL 1-0) |
| `landing-LIVE-631.json` | `https://api-web.nhle.com/v1/gamecenter/2026020631/landing` | 2026-12-30T01:20:56Z (VGK at CHI, 1st 11:21, CHI 1-0) |
