# Phase 2 — Relay: Amerks (HockeyTech) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The relay's `roc` block carries real Amerks data: next game, live detail for away games, `detail:false` for home games, finals, with HockeyTech as the source, amerks.com as the fallback and last-good after that.

**Architecture:** A new `relay/src/ht.ts` mirrors `nhl.ts`: pure parsers + `mapRoc()` from saved fixtures, then a thin I/O layer with a per-URL isolate-memory cache whose TTL follows the game state (SPEC §7.3 upstream TTLs). The team schedule picks the games; a 2.8 KB per-game `gc-clock` call gives state, score, period, clock and exact start; the statview game summary is fetched only for an away game once we have scored, and is cached by our goal count. `relay/src/web_roc.ts` parses the amerks.com games page as the fallback. `index.ts` wires the ladder HockeyTech -> amerks.com -> last-good.

**Tech Stack:** TypeScript Cloudflare Worker (wrangler 4), vitest + `@cloudflare/vitest-pool-workers`; firmware C++ (PlatformIO) only for the serial `m` command in Task 2.6.

**Spec:** `docs/SPEC.md` (§4 Amerks, §7.1 contract, §7.2 events, §7.3 poll, §7.4 failures). Field paths and quirks: `relay/test/fixtures/ahl/FIELD_NOTES.md` (captured 2026-12-05; the plan cites its sections as FN§n). Both are binding; where they disagree with this plan, the SPEC wins, then FN.

## Global Constraints

- The HockeyTech key lives **only** in the Worker secret `HOCKEYTECH_KEY` (already set on `sports-board-relay`). Never in the repo, fixtures, docs, logs, CI, firmware, error messages or test output. A URL containing the key is never logged or thrown in an error message.
- Tests use the dummy key `test-key-not-real` (vitest binding), never the real one.
- Do not widen AHL use (SPEC §4 licensing note): one team, low poll rate, no new endpoints beyond those named here.
- Contract (`HockeyBlock`, SPEC §7.1) is unchanged. `src` = `"ht"` (HockeyTech) or `"web"` (amerks.com).
- Never 5xx; each block has its own 3 s deadline (existing `getBlock`).
- No logos (scorebar/teams carry logo URLs: never use them). No personal info in requests; User-Agent stays generic.
- Commits: only files you changed; trailer `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. No deploy without Rob's OK (Task 2.7 asks).
- Team id 323 = ROC; season 94; `client_code=ahl&site_id=3&league_id=4&lang=en`.

## Rulings made while planning (Rob can overturn)

- **R1 Calls:** schedule (6 h) + `gc-clock` per game (TTL by state) + standings (6 h) + statview summary (away, keyed by our goals). Not the 316 KB league scorebar: too big for the free-plan CPU budget on a 20 s poll. Cost if wrong: intermission detection is weaker (gc-clock has no `Intermission` field; R3).
- **R2 Power play:** `pp` is always `null` for the Amerks in this phase. SPEC §7.2 allows omitting it when unsure, and no live penalty data has been captured. Task 2.8 decides whether to derive it after the 12/11 capture. Cost: no PP rails on Amerks games until then.
- **R3 Intermission:** live (`status` "2", `final` "0") with `game_clock` "00:00:00" and period 1-3 = break: `brk:true`, `clock:""` (no intermission time exists, FN§8.1). Verified or corrected in Task 2.8.
- **R4 Live fixtures are synthesized** from real finals (edited `status`/`period`/`game_clock`, documented in FIELD_NOTES) until Task 2.8 replaces them with the 12/11 capture.
- **R5 Fixtures committed** are only those the tests read, trimmed: no `bootstrap.json` (contains a public Firebase key), no league scorebar, no `pxpverbose`/`preview`/`gc-gamesummary`. The full capture moves to `.local-research/ahl/ht-2026-12-05/` (git-ignored).
- **R6 amerks.com fixture** is a hand-trimmed excerpt of the real page (only the games-list markup, < 8 KB), not the whole page.
- **R7 Stale polls:** any block served stale has its `poll` capped at 300 s (all three teams), so a board never waits 6 h behind a stale block.

## Review Focus

1. Key leakage: an upstream error (timeout, 403 "Invalid key.", non-JSON) must not put the URL or key in a log line or thrown message. Test in Task 2.4.
2. Year inference on schedule dates without a year (`"Fri, Jan 8"` across New Year): wrong year = wrong next game. Test in Task 2.2.
3. A rotated/invalid key (`Invalid key.` body, HTTP 200): must fall through to amerks.com, not produce an empty `none` block. Test in Task 2.5.
4. Shootout final: scorebar/gc team SO totals are wrong (FN§3a); `so` and `fin` must come from the shootout detail and the `Final SO` text. Test in Task 2.3.
5. Call volume on an idle day must stay under ~10 HockeyTech requests per isolate-day (SPEC §7.3). Test in Task 2.4.

---

### Task 2.1: Fixtures, capture script, AHL team table

**Files:**
- Create: `relay/test/fixtures/ahl/` curated set (below); `relay/test/fixtures/ahl/FIELD_NOTES.md` (already written; add a "Committed fixtures" section and the R4 synthesis notes when Task 2.3 adds them)
- Add: `tools/capture/ahl_capture.sh` (already written, untracked)
- Modify: `relay/src/teams.ts` (`AHL_TEAMS`, new `AHL_IDS`), `relay/test/teams.test.ts`
- Modify: `.gitignore` (add nothing if `.local-research/` already covers the move)

**Interfaces:**
- Produces: `AHL_TEAMS: Record<string, TeamColors>` (32 keys = the codes in FN§5), `AHL_IDS: Record<string, string>` (team id -> code, 32 entries from FN§5), `oppBg("ahl", code)` (existing function, now non-default for AHL codes).

- [ ] **Step 1:** Move the full capture to `.local-research/ahl/ht-2026-12-05/` (`git mv` not needed: untracked). Keep in `relay/test/fixtures/ahl/`: `schedule-323.json`, `standings.json`, `FIELD_NOTES.md`, and for games 1029409 (away L 2-7), 1029416 (away SO W), 1029424 (away W 4-2), 1029448 (home L 3-4), 1029477 (future away): `game-<id>-gc-clock.json` and `game-<id>-statview-gameSummary.json`. Confirm `grep -rE "AIza|key=" relay/test/fixtures/ahl` finds nothing but `"REDACTED"`.
- [ ] **Step 2: Write failing tests** in `teams.test.ts`: `Object.keys(AHL_TEAMS).length === 32`; every `AHL_IDS` value is a key of `AHL_TEAMS`; `AHL_IDS["323"] === "ROC"`, `AHL_IDS["307"] === "HFD"`; `oppBg("ahl","HFD") !== DEFAULT_OPP_COLORS.bg`; every opponent team id in the schedule fixture (`prop.home_team_city.teamLink` / `prop.visiting_team_city.teamLink`) is a key of `AHL_IDS`.
- [ ] **Step 3: Implement** the two tables in `teams.ts`. Colours: each team's public primary/secondary brand hex (uppercase, no `#`), same style as `NHL_TEAMS`; where an AHL club shares its NHL affiliate's colours, use those. Add a one-line comment per uncertain colour.
- [ ] **Step 4:** `cd relay && npx vitest run` — all pass.
- [ ] **Step 5: Commit** `tools/capture/ahl_capture.sh`, the curated fixtures, `teams.ts`, `teams.test.ts`.

### Task 2.2: Schedule parsing and game picking

**Files:** Create `relay/src/ht.ts` (parsers section), `relay/test/ht.test.ts`

**Interfaces:**
- Consumes: `AHL_IDS`, `etDateKey`, `etHour` from `et.ts`.
- Produces:
  ```ts
  export interface HtRow { gameId: string; dateKey: string /* YYYY-MM-DD, ET */; guessStartS: number; home: boolean; oppCode: string; final: boolean; fin: "" | "OT" | "SO"; usGoals: number; oppGoals: number; }
  export function parseSchedule(json: Json, nowS: number): HtRow[];          // chronological; throws on unrecognised shape
  export function pickHtGames(rows: HtRow[], nowS: number): { current: HtRow | null; next: HtRow | null };
  ```
- Rows: FN§2 (`[0].sections[0].data[].row` / `.prop`). `home` = `prop.home_team_city.teamLink === "323"`; opponent id -> `AHL_IDS`. Unplayed = goal count `"-"`. `fin` from `game_status` "Final OT"/"Final SO".
- Year inference: for `date_with_day` (`"Fri, Oct 2"`), choose the year in {Y-1, Y, Y+1} (Y = ET year of `nowS`) whose weekday matches the given day name; if several, the one nearest `nowS`.
- `guessStartS`: date + `game_status` time (`"7:05 pm EST"`) with the abbreviation's offset (EST -5, EDT -4, CST -6, CDT -5, MST -7, MDT -6, PST -8, PDT -7); finals use 19:00 ET. Only a fallback: Task 2.3 prefers the gc-clock ISO time.
- `pickHtGames`: `current` = a row whose `dateKey` is today (ET), or yesterday's row if it is final and the ET hour is < 6 (SPEC: post until 06:00); `next` = first unplayed row after `current` (or from today if no current).

- [ ] **Step 1: Failing tests** (schedule fixture): 72 rows; row 0 `gameId "1029077"`, dateKey `"2026-10-02"`; last row dateKey `"2027-04-10"` (year inference across New Year); `1029448` home, oppCode `"BEL"`, final, 3-4; `1029416` fin `"SO"`; at nowS = 2026-12-05 20:00 ET: current 1029448, next 1029477; at 2026-12-06 05:30 ET: current 1029448 (post window); at 2026-12-06 07:00 ET: current null, next 1029477; at 2026-12-11 12:00 ET: current 1029477 (pre, today), next 1029494; `guessStartS` of 1029477 = `Date.parse("2026-12-11T19:00:00-05:00")/1000`; a JSON with no `sections` throws.
- [ ] **Step 2:** Run, see them fail. **Step 3:** Implement. **Step 4:** `npx vitest run test/ht.test.ts` passes. **Step 5:** Commit.

### Task 2.3: `mapRoc` — the block from parsed inputs

**Files:** Modify `relay/src/ht.ts`, `relay/test/ht.test.ts`; add synthesized fixtures `game-1029424-gc-clock-LIVE.json`, `game-1029424-gc-clock-INT.json`, `game-1029416-gc-clock-SO-LIVE.json` (R4) and a FIELD_NOTES "Synthesized" section listing each edit.

**Interfaces:**
- Consumes: Task 2.2 types; `oppBg`, `b8Name` (`names.ts`), `etDay`/`etTime`, `emptyHockey`.
- Produces:
  ```ts
  export interface RocInputs { rows: HtRow[]; clock: Json | null /* gc-clock of the described game */; nextClock: Json | null /* gc-clock of next game, for its exact start */; summary: Json | null /* statview gameSummary of the described game */; standings: Json | null; }
  export function mapRoc(inp: RocInputs, nowS: number): HockeyBlock;   // src "ht"
  export function rocPoll(state: HockeyBlock["state"], home: boolean, startS: number, nowS: number): number;
  ```
- Rules (SPEC §7.1-7.3, FN§2-4, §6):
  - described game = `current ?? next`; none -> `emptyHockey("ht")` with `next` null, poll 21600.
  - `state`: gc-clock `final === "1"` or `status === "4"` -> post; `status === "2"` or (`started === "1"` and not final) -> in; else pre. Without a usable clock: schedule row final -> post, else pre.
  - `detail = !home` (away only); a home game never has `per`, `clock`, `brk`, `so` or `event`.
  - `us.rec` from standings ROC row `${wins}-${losses}-${ot_losses}-${shootout_losses}` (FN§6), `""` if missing.
  - scores from gc-clock `home_goal_count`/`visiting_goal_count`, else the schedule row.
  - `per`: period "1"/"2"/"3" -> `1ST`/`2ND`/`3RD`, "4" -> `OT`, "5" -> `2OT`, "6" -> `3OT`; `SO` when `period_name`/`progress` says shootout or the summary has shootout details while live.
  - `clock`: `game_clock` `"hh:mm:ss"` -> `"m:ss"` (drop hours, drop one leading zero: `"00:08:05"` -> `"8:05"`, `"00:00:45"` -> `"0:45"`). R3 break: `brk:true`, `clock:""`.
  - `so` (away, SO only): from the statview summary's shootout details, summing made attempts per team (check the shape in `game-1029416-statview-gameSummary.json`), never from team SO totals (Review Focus 4).
  - `event` (away only): `GOAL` = our last goal by (period, time) in the summary's `periods[].goals[]`, id `${gameId}-${game_goal_id}`, `who` = `b8Name(scoredBy.lastName)`; `WIN` in post when `us > opp`: `${gameId}-final`, `who ""`.
  - `fin`: `progress`/`game_status` `"Final OT"` -> `OT`, `"Final SO"` -> `SO`.
  - `next`: the next game (in post, the following one); `start` = `Date.parse(nextClock.game_date_iso_8601)/1000` when that clock is for this game, else `guessStartS`; `day`/`time` via `etDay`/`etTime`; `abbr` = code; `bg` = `oppBg("ahl", code)`.
  - `rocPoll`: in+away 20; in+home 300, 120 once `nowS >= startS + 8100`; pre within 3 h 60; pre/post 900; none 21600.
- [ ] **Step 1: Failing tests** (each a full `toEqual` on the relevant fields):
  1. pre: rows + `game-1029477` clock at 2026-12-11 12:00 ET -> `state "pre"`, `detail true`, `home false`, opp `HFD`, `next.abbr "SPR"` (next after the current), poll 60 at 17:00 ET, 900 at 12:00 ET.
  2. away final W: 1029424 clock+summary at 2026-12-02 23:30 ET -> post, 4-2, `event {id:"1029424-final", type:"WIN", who:""}`, `fin ""`, `next.abbr` = the following game's code.
  3. away SO W: 1029416 at 2026-11-29 22:00 ET -> post, 3-2, `fin "SO"`, `so {us:2, opp:1}`, WIN.
  4. away loss: 1029409 -> post, 2-7, `event null`.
  5. home final L: 1029448 at 2026-12-05 20:30 ET -> post, `detail false`, 3-4, `event null`, `fin ""`, `next.abbr "HFD"`, `us.rec "14-8-0-1"`.
  6. live away (LIVE fixture): `state "in"`, `per`, `clock "8:05"`, `brk false`, `event.type "GOAL"`, `event.who` = that goal's last name in upper case, poll 20.
  7. intermission (INT fixture): `brk true`, `clock ""`.
  8. live home: 1029448 clock edited live in-test -> `state "in"`, `detail false`, `event null`, poll 300 at start+1 h, 120 at start+2 h 20 min.
  9. none: empty rows -> `emptyHockey("ht")` shape, poll 21600.
  10. clock null on game day: falls back to the schedule row (`state "pre"`, `next.start` = `guessStartS`).
- [ ] **Step 2-4:** fail, implement, pass. **Step 5:** Commit.

### Task 2.4: HockeyTech I/O with state-based upstream cache

**Files:** Modify `relay/src/ht.ts` (I/O section), `relay/env.d.ts` (add `HOCKEYTECH_KEY: string`), `relay/vitest.config.ts` (binding `HOCKEYTECH_KEY: "test-key-not-real"` via `miniflare.bindings`), `relay/test/ht.test.ts`

**Interfaces:**
- Produces: `export async function fetchRoc(nowS: number, key: string | undefined): Promise<HockeyBlock>` — throws (no key, HTTP error, non-JSON body such as `Invalid key.`, timeout, parse throw) so the caller can fall back; `export function _resetHtCache(): void` (test hook).
- URLs (base `https://lscluster.hockeytech.com/feed/index.php`, common params in Global Constraints):
  - schedule `feed=statviewfeed&view=schedule&team=323&season=94&month=-1&location=homeaway&conference_id=-1&division_id=-1` — TTL 6 h
  - standings `feed=modulekit&view=statviewtype&type=standings&stat=conference&season_id=94&fmt=json` — TTL 6 h
  - clock `feed=gc&tab=clock&game_id=<id>&fmt=json` — TTL: in+away 20 s; in+home 300 s; pre within 3 h 60 s; pre otherwise / post 6 h (decide from the previous cached clock or the schedule row)
  - summary `feed=statviewfeed&view=gameSummary&game_id=<id>` — away games only, only when our goals > 0 or state is post; memory key includes our goal count; TTL 6 h
- statview bodies are JSONP `( ... )`: strip the wrapper before `JSON.parse` (same rule as the capture script).
- Memory cache: `Map<string /* key-free id like "clock:1029477" */, {json, expiresMs}>`; the map key never contains the API key. Timeout 1500 ms per call; calls in one build run in parallel where independent.
- Errors: messages name the call (`"ht clock 1029477: http 403"`), never the URL.
- [ ] **Step 1: Failing tests** with `fetchMock` (or a stubbed `globalThis.fetch`) serving the fixtures:
  1. returns the Task 2.3 pre block for 2026-12-11 12:00 ET;
  2. `fetchRoc(now, undefined)` rejects;
  3. a body `Invalid key.` rejects, and neither the rejection message nor any `console.*` call contains `test-key-not-real` (spy on console);
  4. idle day: 24 builds an hour apart on 2026-12-08 (no game) make <= 10 upstream requests in total;
  5. live away: two builds 10 s apart make one clock request; 25 s apart make two;
  6. summary is requested once per our-goal-count change, not per build.
- [ ] **Step 2-4:** fail, implement, pass (`npx vitest run`). **Step 5:** Commit.

### Task 2.5: amerks.com fallback and the ladder in `/board`

**Files:** Create `relay/src/web_roc.ts`, `relay/test/web_roc.test.ts`, `relay/test/fixtures/ahl/amerks-games-excerpt.html` (R6, from `.local-research/ahl/amerks-games-page.html`); modify `relay/src/index.ts`, `relay/src/blocks.ts`, `relay/test/worker.test.ts`, `relay/test/board.test.ts`

**Interfaces:**
- Produces:
  ```ts
  export interface WebGame { startS: number; home: boolean; oppCode: string; final: boolean; usGoals: number; oppGoals: number; }
  export function parseAmerksGames(html: string, nowS: number): { last: WebGame | null; upcoming: WebGame[] };  // throws on any surprise (strict)
  export function mapRocWeb(p: ReturnType<typeof parseAmerksGames>, nowS: number): HockeyBlock;             // src "web", detail false, rec ""
  export async function fetchRocWeb(nowS: number): Promise<HockeyBlock>;   // amerks.com/games, memory TTL 60 min (10 min from start+2 h to start+4 h)
  ```
- Opponent: map the opponent name in the markup (img alt / text, e.g. "Hartford Wolf Pack") to a code with a name table built from `teams.json` names (FN§5) — put it in `teams.ts` as `AHL_NAMES: Record<string, string>` (full name -> code).
- `mapRocWeb`: `last` final and within the post window (until 06:00 ET next day) -> post with scores, no event; else the first upcoming game: pre; if `start <= now < start + 3 h` -> `state "in"`, `detail false` (ATGAME); `next` = following game. Poll per `rocPoll` with `home` from the game (an away game here is still `detail:false`).
- Ladder in `index.ts`: `buildRoc(nowS, env)` = `fetchRoc(nowS, env.HOCKEYTECH_KEY)`, on throw log `"roc: HockeyTech failed, trying amerks.com: <message>"` and `fetchRocWeb(nowS)`; both fail -> throw (getBlock serves last-good). `getBlock("roc", 20, ..., () => ({ ...emptyHockey("ht"), poll: 60 }))`.
- R7 in `blocks.ts`: when a stale block is served, `poll = Math.min(poll, 300)` (hockey and Bills alike).
- [ ] **Step 1: Failing tests:** excerpt parses to last = 12/2 at CLE W 4-2 (or whatever the excerpt's last game is — assert its real values), upcoming[0] = 12/5 vs BEL home 17:05 ET; markup with the games list removed throws; `mapRocWeb` at 2026-12-05 18:00 ET -> `state "in"`, `detail false`, `home true`; worker: HockeyTech stub answering `Invalid key.` and amerks.com stub answering the excerpt -> `/board` `roc.src === "web"` (Review Focus 3); both failing with a primed last-good -> `roc.stale === true`, `roc.poll <= 300`; both failing cold -> `roc.poll === 60`.
- [ ] **Step 2-4:** fail, implement, pass. **Step 5:** Commit.

### Task 2.6: Mock cases for the Amerks and serial `m` for every team

**Files:** Modify `relay/src/mocks_board.ts`, `relay/test/mocks_board.test.ts`, `firmware/src/relay.cpp`, `firmware/src/main.cpp` (help text), `firmware/README.md`

**Interfaces:**
- Produces: `roc` mock cases `none`, `pre_away`, `live_away`, `int_away`, `final_w`, `final_so`, `final_home`, `live_home`, `web_next`, all built through `mapRoc`/`mapRocWeb` from the Task 2.3/2.5 fixtures (no hand-written blocks).
- Firmware serial: `m <case>` keeps meaning `bills=<case>`; tokens of the form `team=case` (`bills=`, `sabres=`, `roc=`), space-separated, compose: `m roc=live_away sabres=live`. Each case name passes the existing `validMockName`; the URL is built with all given params. `m list` prints all three lists.
- [ ] **Step 1: Failing tests:** relay — every roc case returns 200 and the expected `state`/`detail`/`src`; unknown roc case -> 400 listing the roc names. Firmware — a native test for the parser: `"roc=live_away sabres=live"` -> query `bills=none&sabres=live&roc=live_away`; `"td"` -> `bills=td&sabres=none&roc=none`; `"roc=Bad!"` rejected.
- [ ] **Step 2-4:** fail, implement, pass (`npx vitest run`; `cd firmware && pio test -e native`; `pio run -e dev`). **Step 5:** Commit.

### Task 2.7: Deploy and check (needs Rob's OK)

- [ ] **Step 1:** Ask Rob before deploying; this deploy also carries the undeployed Phase 1 fix wave (a2cb5b9) and everything since.
- [ ] **Step 2:** `cd relay && npx wrangler deploy`; `curl -s https://sports-board-relay.robp614.workers.dev/board | jq .roc` shows `src "ht"`, the next game, `us.rec`; `?mock=1&roc=live_away` works.
- [ ] **Step 3:** CPU: `npx wrangler tail --format json` for 10 minutes of board polls; record max CPU ms per request in FIELD_NOTES; under 10 ms is nice-to-have (Workers Paid, see SPEC risk 4).
- [ ] **Step 4:** Flash the dev board, `m roc=live_away`, `m roc=live_home`, `m live` on the panel.

### Task 2.8: 12/11 live capture and verification (Fri 7:00 PM at HFD, game 1029477)

- [ ] **Step 1:** Rob runs `tools/capture/ahl_capture.sh --live 1029477 .local-research/ahl/live` from 6:50 PM (key at the prompt).
- [ ] **Step 2:** From the capture: confirm live `status`, `period`, `game_clock` format, what an intermission looks like (R3), OT/SO strings, and when `game_goal_id` appears relative to the score. Replace the synthesized fixtures with real ones (trimmed), fix `mapRoc` where reality differs, update FIELD_NOTES.
- [ ] **Step 3:** Decide R2 (power play from `penalties[]`) with Rob from what the capture shows; if yes, it becomes a separate small plan.
- [ ] **Step 4:** Watch `/board` and the panel during the game; Phase 2 stop: show Rob, wait for OK.

**Not in this phase:** Bills final after a 6 AM reboot (needs a firmware NVS change; Phase 6), Amerks power play (R2), a league scorebar source.
