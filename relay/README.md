# Bills Board relay

Cloudflare Worker that turns ESPN's huge scoreboard JSON into a ~300 B `/bills` document for the LED
board, and serves the firmware OTA manifest. Contract and rules: `../docs/SPEC.md` (§2–§4, §6);
real ESPN field shapes: `test/fixtures/FIELD_NOTES.md`.

## Commands
```sh
npm install
npm test            # vitest, runs inside workerd (@cloudflare/vitest-pool-workers)
npm run typecheck   # tsc --noEmit
npm run dev         # wrangler dev -> http://localhost:8787/bills
npm run deploy      # wrangler deploy (needs `npx wrangler login` once)
```

## Endpoints
| Path | What |
|---|---|
| `GET /v2/board?teams=<ids>` | The picked teams' blocks (SPEC §7.7): up to 6 catalog ids, e.g. `nhl.chi,nfl.buf,ahl.roc`, in the order asked. Unknown and repeated ids are dropped. Always HTTP 200. |
| `GET /v2/board?mock=1&teams=<ids>&cases=<cases>` | Dev only: one mock case per team, by position (SPEC §7.7). An unknown case answers 400 with the valid names per league. |
| `GET /v2/place?zip=<zip>` | The town for a 5-digit US ZIP (Open-Meteo geocoding): `name`, `lat`, `lon`. 400 bad ZIP, 404 unknown, 502 source down. |
| `GET /v2/local?lat=<lat>&lon=<lon>` | Weather there: current and 3 days (Open-Meteo, F and mph). Cached 10 min, last good 2 h, then `"wx":null` (still 200). |
| `GET /v2/alerts?lat=<lat>&lon=<lon>` | NWS warnings, watches and advisories there, at most 3, most urgent first: `id` (VTEC, else the event name), `event`, `level`, `fast`, `from`, `until` (0 = no end given). Marine, surf, air, test and statement events are left out. `[]` = none (also outside NWS coverage). Cached 60 s, last good 10 min (ended ones removed), then `"at":0,"alerts":null` (still 200). |
| `GET /bills` | Current state per SPEC §4. Cached 5 s (Cache API); on ESPN failure returns the last good body with `"stale": true`, or a minimal `state:"none"` body. Always HTTP 200. |
| `GET /bills?mock=<name>` | Dev only: a bundled fixture run through the real mapping. `?mock=list` lists names. Unknown name -> 404 JSON. |
| `GET /firmware/beta.json`, `/firmware/stable.json` | `{version, url, sha256[, now]}`: the manifest CI wrote to the GitHub release tagged `channels` (validated, cached 60 s, `x-relay-cache: channels`; an optional `now: true` is passed through, any other `now` is dropped); on any failure or invalid body the fallback built from the `FW_*` vars in `wrangler.toml` (`x-relay-cache: fallback`, empty sha so boards ignore it). Never 5xx. |
| `GET /` | Pointer to the above. |

Mock names = files in `test/fixtures/cases/` (`bills-td`, `redzone`, `halftime`, `final-win`, ...).
Set `ALLOW_MOCK = "false"` in `wrangler.toml` `[vars]` to disable the mock endpoint (it 404s).

## Teams (`/v2/board`)
`../catalog/teams.json` is the only place a team is described; `src/gen/catalog.ts` is generated from it. To add or
change a team, from the repo root:
1. Edit `catalog/teams.json` (hex uppercase without `#`; the fields are the ones the neighboring entries have).
2. `python3 tools/catalog/gen_catalog.py` checks the entry (and names the team and the rule it breaks) and rewrites
   `relay/src/gen/catalog.ts` and the board's copies (`firmware/src/gen/catalog_gen.*`, `firmware/data/teams.json`).
   `python3 -m unittest discover -s tools/catalog` tests the generator. After a change to a hockey team's lettering or
   colors, also `python3 firmware/tools/gen_anims.py` and, for the golden frames, `firmware/tools/gen_expected.py` (both
   need Pillow).
3. `python3 -B tools/mockups/team_sheet.py` redraws the color sheet in `assets/mockups/teams/`; look at it.
4. In `relay/`: `npm test` and `npm run typecheck`. The relay serves the change after the next deploy.

A new or renamed **NHL** code also needs an entry in `NHL_TEAMS` (`src/teams.ts`, the color of the team as an opponent),
and, if ESPN writes it differently, in `TO_NHL` (`src/espn_nhl.ts`). A second **NFL** or **AHL** team needs code, not just
a catalog entry: their sources serve one team each (`hasSource` in `src/v2.ts`).

## Layout
- `src/v2.ts` `/v2/board`; `src/nhl.ts`, `src/espn_nhl.ts` any NHL team; `src/blocks.ts` per-team block cache. `src/local.ts` (+ `place.ts`, `wx.ts`, `alerts.ts`, `geo.ts`) `/v2/place`, `/v2/local` and `/v2/alerts`; never log a ZIP, coordinates, alert ids or event names there.
- `src/map.ts` pure `buildBills(inputs, nowMs)` (no I/O, never throws); `src/colors.ts` opponent colors.
- `src/espn.ts` ESPN fetches (5 s timeout, `cf.cacheTtl`); `src/index.ts` routing + caching.
- `src/mocks.ts` bundles `test/fixtures/cases/*.json`; `*-raw.json` are untouched real ESPN captures.
- Event window: `EVENT_WINDOW_S` (240 s) in `src/map.ts`.
