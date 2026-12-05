# Sports Board Build Plan (roadmap + Phases 0–1 in detail)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build the three-team 64x32 Sports Board (Bills, Sabres, Amerks) described in the spec, phase by phase, stopping for Rob's OK after each phase.

**Architecture:** A new Cloudflare Worker (`sports-board-relay`) composes one `GET /board` JSON from ESPN NFL (copied Bills mapper), the NHL API (ESPN fallback) and HockeyTech (amerks.com fallback). A new ESP32-S3 firmware (copied Bills platform + new hockey renderer and Director) polls it and rotates screens.

**Tech Stack:** TypeScript Cloudflare Worker (wrangler 4, vitest 4 + `@cloudflare/vitest-pool-workers`), PlatformIO / Arduino ESP32-S3 (pioarduino 55.03.313, ESP32-HUB75-MatrixPanel-DMA 3.1.3, ArduinoJson 7.4.2, WiFiManager 2.0.17), Python 3 + Pillow (`/usr/bin/python3`) for mockups.

**Spec:** `docs/SPEC.md` (source of truth), `docs/data-sources.md`, `fixtures/`. Reference (read-only): `/Users/robphillips/Documents/Bills`.

## Why only Phases 0–1 are detailed

The spec spans four subsystems (relay, firmware platform, hockey renderer, Director). Phases 2–6 depend on data not captured yet:
live NHL fields (Sun 12/6), any AHL JSON at all (key arrives before Fri 12/11), and what Rob sees on the real panel in Phase 0.
Each later phase gets its own detailed plan, written at the start of that phase from the roadmap below and the fixtures captured by then.

## Roadmap

| Phase | Deliverable Rob sees | Detailed plan | Executor (Rob's delegation rule) |
|---|---|---|---|
| 0. Pixels on the panel | All hockey mockups, the three headers side by side and the gold/navy swatches on the real LEDs | this file | Sonnet |
| 1. Relay: Bills + Sabres | `/board` live on `sports-board-relay` during the Sabres game | this file | Opus for NHL mapping (Tasks 1.4–1.6), Sonnet for the rest |
| 2. Relay: Amerks | `/board` with all three blocks; a home game showing `detail:false`; AHL fixtures from 12/11 at HFD | at phase start | Opus |
| 3. Firmware base | New board on the new relay behaving as a Bills board (copied platform, new SSID/names, `/board` parser) | at phase start | Sonnet |
| 4. Hockey screens | Demo loop of every hockey screen and animation, golden-frame host tests matching `assets/mockups/raw/` | at phase start | Sonnet (Opus for animation player changes) |
| 5. Director | A mocked overlap evening on the panel; scripted-evening host tests (SPEC §8.8 as a test) | at phase start | Opus |
| 6. OTA + soak | Release CI for public `RobP614/sports-board`, beta channel through a Sabres night, an Amerks away night and an overlap night, then rebuild for `stable` | at phase start | Opus |

## Global Constraints

- `/Users/robphillips/Documents/Bills` is read-only: copy from it, never edit, commit, tag, deploy or touch `bills-board-relay`, Bills releases or Bills `beta`/`stable` channels.
- New names (approved 2026-12-05): public GitHub repo `RobP614/sports-board`, Worker `sports-board-relay`, WiFi SSID `SPORTS-BOARD`. Create the GitHub repo and deploy the Worker only in the steps that say so, after Rob confirms in chat.
- No secrets in the repo, fixtures, docs, logs, CI or firmware. The HockeyTech key is only a Worker secret (Phase 2).
- No logos. Team colors and lettering only.
- Bold style: every lit stroke >= 2 px; fonts B8 (5x8) and B12 (7x12) from `tools/mockups/font_big.py`; write "AND", never "&"; header bars at 35% of team color with full-brightness lettering. `tools/mockups/check_bold.py` must report 0 violations.
- Brightness cap 90/255 (no USB meter); night 38.
- Relay is stateless; event ids come from upstream ids; never a 5xx when any body can be built; per-block last-good with `"stale": true`.
- `/board` body budget 2 KB (asserted in tests). Contract field names exactly as SPEC §7.1.
- Free Workers plan: no NHL play-by-play and no ESPN team schedule (1.4 MB) on the hot path. A paid plan needs Rob's OK.
- Times shown in America/New_York: day `"SUN 12/6"`, time `"8:00 PM"`.
- Stop at the end of each phase, show Rob, wait for his OK. Commit per working step.
- When handing Rob commands: one numbered list, once; then "✅ Step N worked." / "❌ Step N failed — don't run step N+1." / "**List changed:**".

## Review Focus

1. **Finished game after midnight ET:** a Sabres game ending 12:40 AM must stay `post` until 06:00 ET, then flip to `pre` for the next game (owner: Task 1.5, test `post_until_6am_et`).
2. **Postponed / rescheduled game:** a schedule entry with `gameScheduleState` other than `"OK"` (e.g. `"PPD"`) must never become `next` (Task 1.5, test `skips_postponed_next`).
3. **Scorer names B8 can't draw:** `Lekkerimäki` -> `LEKKERIMAKI`, `O'Connor` -> `OCONNOR`, `Nugent-Hopkins` kept with hyphen, cut to 16 chars (Task 1.4, test `who_folding`).
4. **Upstream answers 200 with garbage** (HTML error page, truncated JSON, `{}`): the block is served from last-good with `stale:true`, other blocks stay fresh (Task 1.7, test `garbage_200_is_failure`).
5. **DST boundary:** a game on Sun 2027-03-14 19:00 ET (`2027-03-14T23:00:00Z`) formats as `"SUN 3/14"` / `"7:00 PM"` (Task 1.3, test `et_format_across_dst`).

---

## Phase 0 — Pixels on the panel

### Task 0.1: Comparison mockups

**Files:**
- Modify: `tools/mockups/hockey.py`
- Output: `assets/mockups/raw/cmp_headers.png`, `assets/mockups/raw/cmp_golds.png` (+ `led/` previews, `sheet.png`)

**Interfaces:**
- Produces: two 64x32 PNGs used by Task 0.2.

- [ ] **Step 1: Add `cmp_headers()`** — three 10-px header bands stacked at y0–9, y11–20, y22–31: Bills (`BUF` white on BLUE@35% + timeout dots as in `bills_live_ref`), Sabres (`BUF` SGOLD on SNAVY@35% + gold piping x28–29), Amerks (`ROC` white on RED@35% + white x25–26 / blue x28–29 piping). Right half of each band: opponent `SEA` white on its bar, as in the live mockups.
- [ ] **Step 2: Add `cmp_golds()`** — left half: three 2-row-gap blocks of `GOLD` text, B8, in YELLOW 255,205,0 (y1), SGOLD 255,180,0 (y12), AMBER 255,130,0 (y23); right half x32–63: solid bars BLUE@35% (y0–9), SNAVY@35% (y11–20), SNAVY@100% (y22–31).
- [ ] **Step 3: Render and check**
  Run: `/usr/bin/python3 -B tools/mockups/hockey.py && /usr/bin/python3 -B tools/mockups/check_bold.py`
  Expected: both PNGs written; `0 violations`.
- [ ] **Step 4: Commit** `git add tools/mockups/hockey.py assets/mockups && git commit -m "Mockups: header and gold/navy comparison frames"`

### Task 0.2: Panel mock viewer firmware

**Files:**
- Create: `firmware/platformio.ini` (env `mockview` only), `firmware/boards/` (copy Bills `firmware/boards/`), `firmware/partitions_32mb.csv` (copy), `firmware/include/pins.h` (copy, keep its Waveshare source citation verbatim), `firmware/src/mockview.cpp`, `firmware/src/gen/mock_frames.h` (generated, committed), `firmware/README.md`
- Use: `tools/mockups/export_frames.py` (already in repo)

**Interfaces:**
- Consumes: `MOCK_FRAMES[]`, `MOCK_FRAME_COUNT` from `mock_frames.h` (`struct MockFrame { const char *name; const uint8_t *rgb; }`, RGB888 64x32).
- Produces: nothing later phases call; Phase 3 replaces `src/` with the copied Bills firmware and keeps `mockview` as a separate env via `build_src_filter`.

- [ ] **Step 1: Generate frames**
  Run: `/usr/bin/python3 tools/mockups/export_frames.py firmware/src/gen/mock_frames.h assets/mockups/raw/cmp_headers.png assets/mockups/raw/cmp_golds.png assets/mockups/raw/hk_*.png assets/mockups/raw/roc_*.png assets/mockups/raw/clock_*.png assets/mockups/raw/sys_*.png assets/mockups/raw/bills_live_ref.png`
  Expected: `wrote firmware/src/gen/mock_frames.h N frames` (N ≈ 34).
- [ ] **Step 2: `platformio.ini`** — copy the Bills `[esp32]` section verbatim (platform URL, board, board_dir, partitions, HUB75 + ArduinoJson lib versions; WiFiManager not needed), plus `[env:mockview]` with `build_src_filter = -<*> +<mockview.cpp>` and `-DNO_GFX`.
- [ ] **Step 3: `mockview.cpp`** — init the panel exactly as Bills `display.cpp` does (pins from `pins.h`, FM6126A driver, `clkphase=false`, double buffer), `setBrightness8(90)`; draw frame `i` pixel-by-pixel from `MOCK_FRAMES[i].rgb`; print its name on serial. BOOT button (GPIO 0, active low, 30 ms debounce) advances; serial `n`/`p` next/previous, a number + Enter jumps; idle auto-advance every 4 s unless `h` (hold) toggled.
- [ ] **Step 4: Build**
  Run: `cd firmware && pio run -e mockview`
  Expected: `SUCCESS`.
- [ ] **Step 5: Commit** `git add firmware && git commit -m "Phase 0: panel mock viewer"`
- [ ] **Step 6: Rob flashes and looks** — hand Rob one numbered list: (1) plug the board's USB (data) port into the Mac, POWER into the charger; (2) `cd ~/Documents/SportsBoard/firmware && pio run -e mockview -t upload` (if the port isn't found: hold BOOT, tap RESET, release BOOT, retry); (3) `pio device monitor` and press BOOT to step. Ask Rob: are the three headers distinguishable across the room, does SGOLD read differently from AMBER and YELLOW, does the navy read as navy? Record his answers in SPEC §11 item 3 and, if he changes a color, update `SGOLD`/`SNAVY` in `hockey.py`, re-render, re-check, commit.

**Phase 0 stop:** show Rob, wait for OK.

---

## Phase 1 — Relay: Bills + Sabres

### Task 1.1: Copy the relay under the new name

**Files:**
- Create: `relay/` by copying Bills `relay/` (excluding `node_modules`, `.wrangler`, `.dev.vars`)
- Modify: `relay/package.json` (`name` = `sports-board-relay`, description), `relay/wrangler.toml` (`name = "sports-board-relay"`, `FW_REPO = "RobP614/sports-board"`), cache keys in `relay/src/cache.ts` (`https://relay.internal/board-bills`, `https://relay.internal/board-bills-last-good`)

- [ ] **Step 1: Copy and rename** as listed. `grep -rn "bills-board" relay --exclude-dir=node_modules` must return nothing.
- [ ] **Step 2: Install and run the copied tests**
  Run: `cd relay && npm install && npm test && npm run typecheck`
  Expected: all Bills tests PASS unchanged (they test the `bills` mapper this project reuses).
- [ ] **Step 3: Commit** `git add relay && git commit -m "Relay: copy Bills relay as sports-board-relay"`

### Task 1.2: `/board` composer with the Bills block

**Files:**
- Create: `relay/src/board.ts`, `relay/src/blocks.ts`, `relay/test/board.test.ts`
- Modify: `relay/src/index.ts` (route `GET /board`; keep `/firmware/:channel.json`; remove `/bills`), `relay/src/types.ts`

**Interfaces:**
- Consumes: `buildBills(inputs, nowMs): BillsResponse`, `fetchInputs(): Promise<BillsInputs>` (copied).
- Produces:
  - `type TeamKey = "bills" | "sabres" | "roc"`
  - `interface HockeyBlock` — fields exactly SPEC §7.1 `sabres` (`state, detail, home, us{score,rec}, opp{abbr,score,bg}, per, clock, brk, pp, so, event, fin, next, poll, src, stale?`)
  - `function emptyHockey(src: "nhl"|"espn"|"ht"|"web"): HockeyBlock` — `state:"none"`, `detail:false`, scores 0, strings `""`, `pp/so/event/next: null`, `poll: 21600`
  - `interface BoardResponse { v: 1; ts: number; poll: number; order: TeamKey[]; stale?: true; bills: BillsResponse; sabres: HockeyBlock; roc: HockeyBlock }`
  - `function composeBoard(blocks: {bills: BillsResponse; sabres: HockeyBlock; roc: HockeyBlock}, nowMs: number): BoardResponse` — `order` always `["roc","bills","sabres"]`; `poll` = min of the three block polls clamped to 5..21600; top-level `stale: true` only when all three blocks carry `stale`.
  - `async function getBlock<T>(key: TeamKey, freshTtlS: number, build: () => Promise<T>, empty: () => T, deadlineMs = 3000): Promise<T>` in `blocks.ts` — per-team fresh cache + 7-day last-good (memory + Cache API, same two-layer pattern as the copied `cache.ts`); on throw/timeout returns last-good with `stale: true`, else `empty()` with `stale: true`.

- [ ] **Step 1: Write failing tests** in `board.test.ts`:
  - `bills_block_matches_bills_contract`: for every case in `test/fixtures/cases/`, `composeBoard({bills: buildBills(case), sabres: emptyHockey("nhl"), roc: emptyHockey("web")}, now).bills` deep-equals `case.expected` and passes `expectValidContract`.
  - `order_is_fixed`: `.order` equals `["roc","bills","sabres"]`.
  - `poll_is_min`: bills poll 900, sabres 10, roc 21600 -> `poll === 10`; all 3 -> `poll === 5`.
  - `stale_only_when_all_stale`: one block stale -> no top-level `stale`; all three -> `stale === true`.
  - `size_budget`: `JSON.stringify(board).length <= 2048` for the largest case (live Bills + live Sabres fixture from Task 1.5 once it exists; until then the live Bills case).
- [ ] **Step 2: Run** `npm test -- board` — expect FAIL (module missing).
- [ ] **Step 3: Implement** `board.ts`, `blocks.ts`, the `/board` route (Sabres and Amerks blocks = `emptyHockey` until Tasks 1.5/Phase 2).
- [ ] **Step 4: Port the copied worker tests** in `worker.test.ts` from `/bills` to `/board` (assert on `body.bills`); keep every failure-path test (ESPN 500, malformed JSON, timeout, empty cache -> 200 minimal stale body).
- [ ] **Step 5: Run** `npm test && npm run typecheck` — expect PASS.
- [ ] **Step 6: Commit** `git commit -am "Relay: GET /board with bills block"`

### Task 1.3: Team tables and Eastern time formatting

**Files:**
- Create: `relay/src/teams.ts`, `relay/src/et.ts`, `relay/test/teams.test.ts`, `relay/test/et.test.ts`

**Interfaces:**
- Consumes: `opponentColors(color, alternateColor): {bg, fg}` from `colors.ts`.
- Produces:
  - `const NHL_TEAMS: Record<string, {color: string; alt: string}>` (32 entries, keyed by NHL `abbrev`, brand hex from public team color guides), `const AHL_TEAMS: Record<string, ...>` (32 entries, keyed by the abbreviation the AHL uses — fill keys from the HockeyTech capture in Phase 2; Phase 1 ships the NHL table only plus `AHL_TEAMS = {}`).
  - `function oppBg(league: "nhl"|"ahl", abbr: string): string` — `opponentColors(t.color, t.alt).bg`, or `DEFAULT_OPP_COLORS.bg` for unknown abbr.
  - `function etDay(tsS: number): string` -> `"SUN 12/6"`; `function etTime(tsS: number): string` -> `"8:00 PM"`; `function etHour(tsS: number): number`; `function etDateKey(tsS: number): string` -> `"2026-12-06"`. Use `Intl.DateTimeFormat` with `timeZone: "America/New_York"` (reuse the copied `map.ts` helpers if they already do this; move them here and re-import).

- [ ] **Step 1: Failing tests:**
  - `every_schedule_opponent_has_colors`: every `homeTeam.abbrev`/`awayTeam.abbrev` in `fixtures/nhl-api/club-schedule-season-BUF.json` is a key of `NHL_TEAMS`.
  - `opp_bg_is_hex`: `oppBg("nhl","SEA")` matches `/^[0-9A-F]{6}$/`; `oppBg("nhl","XXX") === DEFAULT_OPP_COLORS.bg`.
  - `et_format`: `etDay(Date.parse("2026-12-07T01:00:00Z")/1000) === "SUN 12/6"`, `etTime(...) === "8:00 PM"`.
  - `et_format_across_dst`: `2027-03-14T23:00:00Z` -> `"SUN 3/14"`, `"7:00 PM"`.
- [ ] **Step 2: Run** — FAIL. **Step 3: Implement.** **Step 4: Run** — PASS. **Step 5: Commit** `"Relay: NHL color table, Eastern time helpers"`

### Task 1.4: Scorer name folding

**Files:**
- Create: `relay/src/names.ts`, `relay/test/names.test.ts`

**Interfaces:**
- Produces: `function b8Name(raw: string): string` — strip a leading initial (`"O. Power"` -> `"Power"`), take the last name, NFD-fold accents, upper-case, drop every char not in `A-Z 0-9 - space`, trim, cut to 16.

- [ ] **Step 1: Failing test `who_folding`:** `b8Name("Lekkerimäki") === "LEKKERIMAKI"`, `b8Name("O'Connor") === "OCONNOR"`, `b8Name("Nugent-Hopkins") === "NUGENT-HOPKINS"`, `b8Name("O. Power") === "POWER"`, `b8Name("Z. Benson") === "BENSON"`, `b8Name("") === ""`, `b8Name("Abcdefghijklmnopqrs") === "ABCDEFGHIJKLMNOP"`.
- [ ] **Step 2–4:** run FAIL, implement, run PASS. **Step 5: Commit** `"Relay: B8-safe scorer names"`

### Task 1.5: NHL source and Sabres mapper

**Files:**
- Create: `relay/src/nhl.ts`, `relay/test/nhl.test.ts`, `relay/test/fixtures/nhl/` (copy `fixtures/nhl-api/*.json`; add hand-edited `landing-LIVE-462.json` and `landing-INT-462.json`, `standings-now.json`)
- Modify: `relay/src/index.ts` (Sabres block via `getBlock("sabres", ...)`)

**Interfaces:**
- Consumes: `HockeyBlock`, `emptyHockey`, `getBlock` (1.2); `oppBg`, `etDay`, `etTime`, `etHour`, `etDateKey` (1.3); `b8Name` (1.4).
- Produces:
  - `const NHL = { schedule: "https://api-web.nhle.com/v1/club-schedule-season/BUF/now", landing: (id: number) => \`https://api-web.nhle.com/v1/gamecenter/${id}/landing\`, standings: "https://api-web.nhle.com/v1/standings/now" }`
  - `function pickGames(schedule: Json, nowS: number): { current: Json | null; next: Json | null }` — `current` = the game that is `PRE`/`LIVE`/`CRIT`, or the latest `OFF`/`FINAL` game whose ET date is today, or yesterday with `etHour(nowS) < 6`; `next` = first game with `gameState` `FUT`/`PRE`, `gameScheduleState === "OK"`, start > now, excluding `current`.
  - `function mapSabres(schedule: Json, landing: Json | null, standings: Json | null, nowS: number): HockeyBlock` — `src:"nhl"`, `detail:true` whenever there is a current game; state: `FUT`/`PRE` -> `pre`, `LIVE`/`CRIT` -> `in`, `OFF`/`FINAL` -> `post`, no game -> `none`; `per` from `periodDescriptor` (`1ST/2ND/3RD`, `OT`, `2OT`…, `SO`); `clock` = `clock.timeRemaining` without a leading `0` (`"08:42"` -> `"8:42"`); `brk` = `clock.inIntermission`; `fin` from `periodDescriptor.periodType` of the final period (`REG` -> `""`); `so` from shootout goals in `summary.shootout` if present, else `null`; `event`: post + our score higher -> `{id: "<id>-final", type: "WIN", who: ""}`, else in-game latest BUF goal in `summary.scoring` order (period order, then list order) -> `{id: "<gameId>-<eventId>", type:"GOAL", who: b8Name(name.default)}`, never a shootout goal; `us.rec` = `"W-L-OTL"` for `teamAbbrev.default === "BUF"` in standings, `""` if missing; `next.start` = `startTimeUTC` seconds, `day/time` via `et*`, `home` = `homeTeam.abbrev === "BUF"`; `poll` per SPEC §7.3; `pp: null` until Task 1.8.
  - `async function fetchSabres(nowS: number): Promise<HockeyBlock>` — `fetch` with `redirect: "follow"`, schedule cached 1 h (10 min on a game day), landing only when `current` exists (cached 8 s live), standings 1 h; non-2xx, non-JSON or missing `games` array throws.

- [ ] **Step 1: Hand-edit fixtures:** `landing-LIVE-462.json` = `landing-2026020462.json` with `gameState:"LIVE"`, `periodDescriptor.number:2`, `clock.timeRemaining:"08:42"`, `clock.inIntermission:false`, and `summary.scoring` cut to goals in periods 1–2 (keep BUF/VAN goals there); `landing-INT-462.json` = same with `clock.inIntermission:true`, `clock.timeRemaining:"12:45"`. Fetch `standings-now.json` once with curl (public, keyless).
- [ ] **Step 2: Failing tests** (`now` given per test):
  - `future_game_is_next`: schedule fixture + `landing-FUT-2026020481.json`, now `2026-12-06T15:00:00Z` -> `state:"pre"`, `next` = `{start: 1796605200, day:"SUN 12/6", time:"8:00 PM", home:false, abbr:"SEA"}` (+ `bg` hex).
  - `final_win_462`: now `2026-12-05T06:00:00Z` -> `state:"post"`, `home:false`, `us.score:6`, `opp:{abbr:"VAN", score:4}`, `fin:""`, `event:{id:"2026020462-final", type:"WIN", who:""}`, `next.abbr:"SEA"`.
  - `shootout_loss_441`: (schedule entry + `landing-2026020441.json`, now 2 h after its end) -> `state:"post"`, `fin:"SO"`, `us.score:2`, `opp.score:3`, `event:null`.
  - `live_goal_event`: `landing-LIVE-462.json` -> `state:"in"`, `per:"2ND"`, `clock:"8:42"`, `brk:false`, `event.type:"GOAL"`, `event.id` = `"2026020462-<eventId of the last BUF goal kept in the edited summary>"`, `event.who` = that scorer folded.
  - `intermission`: `landing-INT-462.json` -> `brk:true`, `clock:"12:45"`.
  - `post_until_6am_et`: a final whose start ET date is yesterday: at `05:59 ET` -> `post`; at `06:01 ET` -> `pre` with `next` = the following game.
  - `skips_postponed_next`: clone the schedule with the first FUT game set to `gameScheduleState:"PPD"` -> `next` is the game after it.
  - `record_from_standings`: `us.rec` matches `/^\d+-\d+-\d+$/`; with `standings = null` -> `""`.
- [ ] **Step 3: Run** `npm test -- nhl` — FAIL. **Step 4: Implement** `nhl.ts` and wire the route. **Step 5: Run** `npm test && npm run typecheck` — PASS; update `size_budget` in 1.2 to use live Bills + `live_goal_event` and confirm <= 2048.
- [ ] **Step 6: Commit** `"Relay: Sabres block from the NHL API"`

### Task 1.6: ESPN NHL fallback

**Files:**
- Create: `relay/src/espn_nhl.ts`, `relay/test/espn_nhl.test.ts`, `relay/test/fixtures/nhl-espn/` (copy `fixtures/nhl-espn/scoreboard.json`, `summary-401892857.json`, `summary-FUT-401892876.json`)
- Modify: `relay/src/index.ts` — Sabres builder = `fetchSabres` -> on throw `fetchSabresEspn` -> on throw last-good.

**Interfaces:**
- Produces: `function mapSabresEspn(scoreboard: Json, nowS: number): HockeyBlock` — `src:"espn"`, score/period/clock/break/final from `events[].competitions[0]` for the BUF event; `pp:null`; `event.who:""`; goal id `"<espnEventId>-g<ourScore>"`; WIN id `"<espnEventId>-final"`; `next` from the scoreboard only when it lists a future BUF event, else `null`. `async function fetchSabresEspn(nowS): Promise<HockeyBlock>`.

- [ ] **Step 1: Failing tests:** `espn_final` (the finished BUF game in `summary-401892857.json`/scoreboard -> `state:"post"`, scores and opp abbr matching the fixture, `src:"espn"`); `espn_goal_id_synth` (a hand-edited live copy with BUF score 3 -> `event.id` ends `-g3`); `nhl_failure_uses_espn` in `worker.test.ts` (NHL fetch 500, ESPN OK -> `body.sabres.src === "espn"`, no `stale`).
- [ ] **Step 2–4:** FAIL, implement, PASS. **Step 5: Commit** `"Relay: ESPN fallback for the Sabres block"`

### Task 1.7: Per-block failure isolation

**Files:**
- Modify: `relay/test/worker.test.ts`

- [ ] **Step 1: Failing tests:**
  - `sabres_failure_isolated`: ESPN NFL OK, NHL and ESPN NHL both 500 after one good poll -> 200, `body.sabres.stale === true` with the previous data, `body.bills.stale` undefined, no top-level `stale`.
  - `garbage_200_is_failure`: NHL schedule answers `200` with `"<html>oops</html>"`, then with `{}` -> treated as failure (fallback/last-good), never a thrown 500.
  - `cold_start_all_down`: every upstream 500, empty caches -> 200, all three blocks present, top-level `stale:true`, Sabres block equals `emptyHockey` shape.
  - `deadline_3s`: NHL fetch never resolves -> response within 3.5 s (fake timers), Sabres from fallback/last-good.
- [ ] **Step 2–4:** FAIL, fix `getBlock`/builders, PASS. **Step 5: Commit** `"Relay: per-block failure isolation"`

### Task 1.8: Mock composer, deploy, live capture and power play

**Files:**
- Create: `relay/src/mocks_board.ts`, `tools/capture/nhl_live.sh`, `relay/test/fixtures/nhl/live/` (captured), `relay/test/mocks_board.test.ts`
- Modify: `relay/src/index.ts`, `relay/src/nhl.ts` (pp mapping), `docs/SPEC.md` §11 item 1, `docs/data-sources.md`

**Interfaces:**
- Produces: `GET /board?mock=1&bills=<case>&sabres=<case>&roc=<case>` (only when `ALLOW_MOCK = "true"`); Sabres cases `none|pre|live|int|final_w|final_so`, built from the Task 1.5 fixtures through `mapSabres`; `roc` = `none` until Phase 2. Unknown case name -> 400 listing valid names.

- [ ] **Step 1: Mock tests** — `mock_composes_cases` (`?mock=1&bills=live-bills-ball&sabres=live` -> `bills.state:"in"`, `sabres.state:"in"`); `mock_disabled` (`ALLOW_MOCK="false"` -> 404). FAIL, implement, PASS, commit `"Relay: composable /board mocks"`.
- [ ] **Step 2: Create the GitHub repo and deploy** — only after Rob confirms in chat. Give Rob one numbered list: (1) `gh repo create RobP614/sports-board --public --source ~/Documents/SportsBoard --push`; (2) `cd ~/Documents/SportsBoard/relay && npx wrangler deploy`; (3) `curl -s https://sports-board-relay.<his workers subdomain>.workers.dev/board | head -c 600`. Expected: JSON with `"v":1` and all three blocks.
- [ ] **Step 3: Capture script** (data collection only: may be written and run before the rest of Phase 1, even during Phase 0, so the Sun 12/6 game is not missed; it needs no repo or Worker) — `tools/capture/nhl_live.sh <gameId> <outdir>`: every 60 s while running: `curl -sL` landing, score/now and (every 5 min) play-by-play into timestamped files; stops when landing `gameState` is `OFF`/`FINAL`. Run it in the background for game `2026020481` (Sun 12/6, 8:00 PM ET) into `relay/test/fixtures/nhl/live/`.
- [ ] **Step 4: Verify live fields** against the capture: `LIVE` vs `CRIT`, `clock.timeRemaining` format, `inIntermission` timing, `summary.scoring` during play, and whether `landing.situation` exists and what it contains during a power play. Record findings in `docs/data-sources.md`; mark SPEC §11 item 1 done.
- [ ] **Step 5: pp mapping test-first** — pick two captured landings (one BUF power play, one SEA power play) and one even-strength; failing tests `pp_us`, `pp_opp`, `pp_even` asserting `pp:{side:"us", clock:"<captured>"}`, `{side:"opp",…}`, `null`. Implement from `landing.situation` if the capture shows it carries strength + time; otherwise from the newest `situationCode` in the capture's play-by-play (skater digits differ; extra attacker with goalie digit `0` is not a power play) with `clock:""`, and note in SPEC §7.2 which one was used. PASS, commit `"Relay: Sabres power play from live capture"`.
- [ ] **Step 6: Replace hand-edited fixtures** where the capture gives a real equivalent (live, intermission); re-run `npm test`; commit.
- [ ] **Step 7: Redeploy** (Rob confirms) and show Rob `/board` during the next Sabres game, or the deployed `/board` plus the replayed captured evening if none is on.

**Phase 1 stop:** show Rob, wait for OK. Then write the Phase 2 detailed plan (Amerks: HockeyTech secret, amerks.com fallback, AHL table, fixtures from 12/11 at HFD).
