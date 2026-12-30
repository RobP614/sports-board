# Team catalog and `/v2/board` Implementation Plan

> **For agentic workers:** implement task by task, test first, one commit per task. Steps use checkbox (`- [ ]`) syntax.

**Goal:** the relay can serve any NHL team, the Bills and the Amerks by id, from one checked-in team catalog, with `/board` unchanged.

**Architecture:** `catalog/teams.json` is the only place a team is described; a generator validates it and writes the relay's table. The Sabres
code in `nhl.ts` / `espn_nhl.ts` takes a team and a finals rule instead of a constant. A new `v2.ts` composes the reply from per-team blocks.

**Tech stack:** Cloudflare Worker (TypeScript, vitest), Python 3 + Pillow for the generator and the color sheet.

**Spec:** `docs/superpowers/specs/2026-12-29-team-picker-and-settings-design.md`, sections 4.5, 5.1, 5.2, 7; `docs/SPEC.md` section 7.

## Global constraints

- Work only in `~/Documents/SportsBoard-settings`, branch `team-catalog`. No push, tag, deploy (`wrangler deploy`, `wrangler secret`), or flash.
- **`GET /board` stays byte-identical** for every existing fixture. No existing test is changed, loosened or deleted (import renames only).
- No firmware changes in this step. No new npm packages. The repo is public: no personal names or family references, no team logos.
- Teams: all 32 NHL teams, `nfl.buf`, `ahl.roc`. Nothing else.
- Upstream fetches keep `UPSTREAM_HEADERS`, `redirect: "follow"` for the NHL, and the current timeouts and TTLs.
- Never share a promise between requests (Workers forbid it). Sharing within one request is fine; across requests share parsed data only.
- HockeyTech keys and URLs never appear in logs or errors.

## Review focus

1. Two picked teams in one game (`nhl.chi,nhl.vgk`): both blocks right, mirrored, same `gid`, one landing fetch per request.
2. A team whose codes differ (LAK/`LA`, UTA/`UTAH`, SJS, TBL, NJD) still works on the ESPN fallback.
3. One team's upstream failing leaves the others fresh; a cold failure gives that team a stale empty block with `poll` 60.
4. A final at 02:00 ET, 07:00 ET and 10:59 ET is still `post` on `/v2`, and is gone at 11:00 EST. `/board` still drops it at 06:00 ET.
5. Hostile query: 10 KB string, repeats, upper case, `__proto__`, 40 ids, encoded commas. Never a 5xx, never more than 6 teams.

---

### Task 1: Catalog, generator and color sheet

**Files:** create `catalog/teams.json`, `tools/catalog/gen_catalog.py`, `tools/catalog/test_gen_catalog.py`, `relay/src/gen/catalog.ts` (generated,
checked in), `tools/mockups/team_sheet.py`, `assets/mockups/teams/*.png`.

**Catalog entry** (hex uppercase, no `#`):

```json
{"id":"nhl.chi","league":"nhl","name":"Chicago Blackhawks","abbr":"CHI","short":"HAWKS",
 "bar":"CF0A2C","text":"EBEBEB","a":"EB142D","b":"EBEBEB","stripes":["EB142D","EBEBEB"],"nhl":"CHI","espn":"CHI"}
```

`bar` is the full-strength color (the panel draws it at 35%). `a`/`b` are the two celebration colors. `pipe` (optional) as in `hockey.py`. NFL
entries have `espnId` (`"2"`) and `espn`; AHL has `ht` (`"323"`). NHL ids are the lower-case NHL code (`nhl.lak`, `nhl.uta`).

**Short names:** ANA DUCKS, BOS BRUINS, BUF SABRES, CGY FLAMES, CAR CANES, CHI HAWKS, COL AVS, CBJ JACKETS, DAL STARS, DET WINGS, EDM OILERS,
FLA CATS, LAK KINGS, MIN WILD, MTL HABS, NSH PREDS, NJD DEVILS, NYI ISLES, NYR RANGERS, OTT SENS, PHI FLYERS, PIT PENS, SJS SHARKS, SEA KRAKEN,
STL BLUES, TBL BOLTS, TOR LEAFS, UTA TUSKS, VAN CANUCKS, VGK KNIGHTS, WSH CAPS, WPG JETS; BILLS; AMERKS.

**Colors:** Bills, Sabres and Amerks copy `hockey.py` / `render.py` exactly. For the rest start from `relay/src/teams.ts` `NHL_TEAMS`, then follow SPEC 6:
no muddy navies or maroons (raise them, as SNAVY 0,45,200 does for navy), whites are 235, real team identity first. Neighbors must not all look the same:
where several teams share red or blue, use the second color in lettering, piping or stripes to tell them apart.

**The generator fails, naming the team and the reason, when:** an id repeats; a required key or upstream code is missing; hex is malformed;
`GO <short>` (as `clock_card` draws it, `tw("GO "+short)+1`) is over 62 px; `abbr` is over 20 px; `text` against `bar` at 35% has a contrast ratio below 4.5 (WCAG formula);
`a` or `b` has luma below 45; `a` and `b` are closer than 90 in RGB distance. If a hand-tuned original breaks a color rule, exempt that entry by id
with a comment, and report it.

- [ ] Write `test_gen_catalog.py` (stdlib `unittest`): the real catalog passes and has 34 teams; one case per failure rule above; `--check` fails on a stale output.
- [ ] Implement `gen_catalog.py` (`python3 tools/catalog/gen_catalog.py [--check]`). Output: `CATALOG: readonly CatalogTeam[]` and
      `teamById(id: string): CatalogTeam | undefined`, safe for `__proto__` (use a `Map`). It holds ids, league, abbr and upstream codes only: the relay needs no names or colors of picked teams.
- [ ] `team_sheet.py`: for every team, drawn with the real `hockey.py` functions on LED dots, a live header (against a fixed opponent), the next-game header, the
      clock card and the `<SHORT>` / `GOAL!` celebration frame, labeled with the full name. Split into pages a person can read (about 8 teams each), plus
      one page showing only the live headers of all 34 for comparing neighbors. A next-game header whose abbreviation is wider than 17 px needs a wider team bar: bar ends at
      `2 + tw(abbr) + 1`, opponent text centers in what is left; the three original teams stay pixel-identical.
- [ ] Run `check_bold.py` on the new frames. Look at every page yourself and fix colors that are muddy, unreadable or alike. Commit.

### Task 2: Hockey sources take a team

**Files:** modify `relay/src/nhl.ts`, `espn_nhl.ts`, `final.ts`; tests in new `relay/test/nhl_any.test.ts`; fixtures in `relay/test/fixtures/nhl-any/`.

**Produces:**
```ts
// final.ts
export type KeepFinal = (gameStartS: number, nowS: number) => boolean;
export const keepUntil6Et: KeepFinal;       // today's rule, used by /board
export const keepUntil6Hawaii: KeepFinal;   // nowS < 16:00 UTC on the day after the game's ET date
// nhl.ts, espn_nhl.ts
export interface NhlTeam { nhl: string; espn: string }
export interface HockeyGame { block: HockeyBlock; gid: string; start: number; nextGid: string } // "" / 0 = unknown
export function mapNhl(team: NhlTeam, schedule: Json, landing: Json | null, standings: Json | null, nowS: number, keep: KeepFinal): HockeyGame;
export function fetchNhl(team: NhlTeam, nowS: number, keep: KeepFinal, req?: RequestCache): Promise<HockeyGame>;
export function mapNhlEspn(team: NhlTeam, scoreboard: Json, nowS: number, keep: KeepFinal): HockeyGame;
export function fetchNhlEspn(team: NhlTeam, nowS: number, keep: KeepFinal, req?: RequestCache): Promise<HockeyGame>;
```
`mapSabres`, `fetchSabres`, `mapSabresEspn`, `fetchSabresEspn`, `pickGames(schedule, nowS)` and `pollOf` keep their signatures as thin wrappers. `gid` is `nhl:<id>` or
`espn:<id>`. `RequestCache` is a per-request `Map<string, Promise<Json>>` keyed by URL, so two teams in one game fetch one landing and all teams share one standings and one scoreboard.
The schedule memo and game days become per team (at most 32 entries); standings stay one entry.

- [ ] Capture fixtures from the live APIs (GET only, trimmed to the fields the code reads plus ids): schedules for CHI, VGK, LAK and UTA, standings, an ESPN scoreboard with at least one game
      of a team whose codes differ, and a landing in progress if a game is on (CHI v VGK starts 2026-12-30T01:00Z). Note the source URL and time in a README.
- [ ] Failing tests: Review focus 1, 2 and 4; goal events counted for the picked team only; record, power play side and home/away right for a non-Buffalo home team and away team.
- [ ] Implement. All existing relay tests pass unchanged. Commit.

### Task 3: `GET /v2/board`

**Files:** create `relay/src/v2.ts`; modify `index.ts`, `blocks.ts` (key type becomes `string`), `map.ts` (expose the current game's id, start and next game id beside the unchanged
`buildBills` result); tests in `relay/test/v2.test.ts`.

**Contract**
```ts
interface V2Board { v: 2; ts: number; poll: number; stale?: true; teams: V2Team[] }
type V2Team = ({ id: string; league: "nhl" | "ahl" } & V2Hockey) | ({ id: string; league: "nfl" } & V2Nfl);
// common: gid: string; start: number   (the current game; "" / 0 when none or unknown)
// next:   { gid, start, home, abbr, bg, opp?, tv? } | null   (opp and tv: NFL only; no day/time text, the board makes its own)
// V2Hockey: HockeyBlock with that next.
// V2Nfl: BillsResponse without v/ts, `buf` renamed `us`, `poss` "US" | "OPP" | null, brk "to_us" instead of "to_buf", with that next.
```
- `teams`: comma-separated ids, lower-cased, unknown and repeated ids dropped, first 6 kept, order kept. Missing or empty: 200 with `teams: []`, `poll: 900`.
- `poll` is the minimum of the blocks, clamped 3..21600. A `post` block whose `next.start` is within 3 h asks for 60 (the board may already have cleared the final).
- Finals use `keepUntil6Hawaii` for the NHL. The Amerks keep today's rule: that feed is only for boards in Eastern time (add the reason as a comment).
- Block cache keys are `v2-<id>`, never the `/board` keys. TTLs as today: NFL 1 s, NHL 8 s, AHL 20 s; 3 s deadline each, in parallel.
- `stale: true` at the top only when there is at least one team and all are stale. Response headers as `/board`.
- `/` lists the new endpoint.

- [ ] Failing tests: Review focus 1, 3 and 5; the empty list; order kept; the three original teams on `/v2` agree field by field with `/board` on the live, pre, final and halftime fixtures; six live teams with long names and every optional
      field fill at most 4096 bytes; `/board` body unchanged when `/v2` has just run in the same isolate.
- [ ] Implement, run `npm test` and `npm run typecheck`. Commit.

### Task 4: Real games and docs

- [ ] `npx wrangler dev` locally (never deploy). For `nhl.chi`, `nhl.vgk`, `nhl.lak`, `nhl.uta`, `nfl.buf`, compare state, score, period, record and next game with the leagues' own data. A HockeyTech secret is not needed: `ahl.roc` falls back without one.
      During a live game sample for a few minutes and confirm the score, clock and goal event ids move and never repeat.
- [ ] `docs/SPEC.md`: add 7.7 `/v2/board` and the catalog; `relay/README.md`: the endpoint and how to add or change a team. Commit.

**Then stop.** The owner sees the color sheet and approves the relay deploy.

## Outcome and notes for step 3 (firmware)

Team names and colors approved by the owner 2026-12-29 as on the color sheet.

- **Disallowed goal replays an old one (existing bug, also on `/board`).** `EventQueue::feedTeam` compares an event only with the
  team's last id. When a team's second goal is taken back, the relay's event falls back to the first goal's id and the board
  celebrates it again. Remember several recent ids per team. Real case: 2026020631, CHI goal 304 disallowed (as a first goal).
- Compare two picked teams in one game by `gid`; the ids differ when one is on the ESPN fallback (SPEC 7.7).
- The Amerks clock card has GO in `b` and the name in `a`, opposite to the others; the catalog has no field for that.
- The next-game header needs a wider team bar for abbreviations over 17 px, and has no pipe stripes.
- The firmware needs a v2 mock and its own generated catalog table.
- The Bills' next opponent can come through gray (`969696`) when ESPN's schedule gives no color, as on `/board`.
