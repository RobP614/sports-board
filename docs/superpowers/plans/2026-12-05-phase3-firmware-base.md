# Phase 3 — Firmware Base Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The new board runs a copy of the Bills firmware that polls `sports-board-relay` `GET /board`, uses only the `bills` block, and shows itself as **SPORTS-BOARD**. To Rob it behaves exactly like a Bills board.

**Architecture:** Copy `/Users/robphillips/Documents/Bills/firmware` (read-only source) into `SportsBoard/firmware`. Keep the existing Phase 0 `mockview` env, `pins.h`, `boards/` and `partitions_32mb.csv`. Add `parseBoard()`, which reads the `bills` block through the existing field reader and takes `ts`/`poll` from the top level. Point the relay URL, mock queries, branding and generators at the new project.

**Tech Stack:** PlatformIO (pioarduino 55.03.313), Arduino ESP32-S3, ESP32-HUB75-MatrixPanel-DMA 3.1.3, ArduinoJson 7.4.2, WiFiManager 2.0.17, Unity native tests, Python 3 + Pillow (`/usr/bin/python3`) for generators.

**Spec:** `docs/SPEC.md` §3, §7.1, §9, §12 (Phase 3 row). Survey of the source firmware: `/Users/robphillips/Library/Application Support/Claude/side-session-notes/local_fc896675-a13e-49a0-a79f-05bf8642fc1b/bills-firmware-map.md`.

## Global Constraints

- `/Users/robphillips/Documents/Bills` is read-only. Copy from it. Never edit, commit, build in place, tag or deploy there.
- WiFi SSID `SPORTS-BOARD`, hostname `sports-board`, portal title `Sports Board`, HTTP User-Agent `SportsBoard/<FW_VERSION>`, serial banner `=== Sports Board ===`.
- NVS namespaces stay `"bb"` (`okssid`, `evid`) and `"ota"` (`attv` …). Do not rename them.
- Relay base `https://sports-board-relay.robp614.workers.dev`. Board URL `RELAY_BASE "/board"`. OTA manifest `RELAY_BASE "/firmware/" BB_CHANNEL ".json"`. Never the `bills-board-relay` host.
- Brightness cap 90/255, night 38 (unchanged from Bills `config.h`).
- Bold style: no single-pixel strokes. System screens must match `assets/mockups/raw/sys_wifi.png` and `sys_safe.png` pixel-exactly.
- Body cap: keep the 8192-byte limit. `/board` budget is 2 KB.
- No secrets in the repo. `release.yml` / CI is Phase 6: do not add a workflow now.
- Envs: `dev` (`BB_CHANNEL="beta"`, `BB_DEV_TOOLS=1`), `rob` (`BB_CHANNEL="stable"`; replaces Bills `mom`), `demo`, `native`, `mockview` (Phase 0, unchanged behavior).
- Commit trailer: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **`/board` with the `bills` block missing or not an object** (relay bug, partial body): `parseBoard` returns false and the last good state stays (test `board_without_bills_is_failure`).
2. **Top-level `poll` differs from `bills.poll`** (Sabres live, Bills idle: top 10, bills 900): the board polls every 10 s, not 900 (test `board_uses_top_level_poll_and_ts`).
3. **A `/board` body that the relay grew past ~1 KB** (all three blocks live): the parser still fits in the JSON document (test `board_mock_td_live_parses` on the 1084-byte fixture).
4. **Saved WiFi after re-flash**: NVS namespace and partition offsets stay as is, so a dev unit flashed with Phase 3 over Phase 0 keeps any saved credentials (review check: `"bb"` unchanged, `partitions_32mb.csv` byte-identical).
5. **Mock names with the new query shape**: serial `m bills-td` must request `/board?mock=1&bills=bills-td`. The old `?mock=bills-td` would 404 on the new relay (test `mock_query_shape` on the pure URL helper).

---

### Task 3.1: Copy the platform under new names

**Files:**
- Create (copied from Bills `firmware/`): `src/**` except `mockview.cpp` (already ours), `include/config.h`, `include/colors.h`, `test/**`, `tools/version.py`, `tools/gen_expected.py`, `tools/gen_anims.py`, `tools/gen_fonts.py`
- Keep as is: `include/pins.h`, `boards/`, `partitions_32mb.csv`, `src/mockview.cpp`, `src/gen/mock_frames.h`
- Modify: `platformio.ini` (merge Bills envs with `mockview`), `README.md`, `.gitignore` if needed

**Interfaces:**
- Produces: the same firmware API as Bills (`relayBegin/relayGet/...`, `parseBills`, `renderScreen`, …), building in `SportsBoard/firmware`.

- [ ] **Step 1:** Copy the files listed above. Before overwriting, diff Bills `include/pins.h`, `boards/` and `partitions_32mb.csv` against ours. They must be identical. If they are not, stop and report.
- [ ] **Step 2: `platformio.ini`.** Use the Bills `[esp32]`/`dev`/`demo`/`native` sections. Rename `mom` → `rob` (stable). Add `build_src_filter = +<*> -<mockview.cpp>` to `[esp32]`. Keep env `mockview` building only `mockview.cpp` (its current filter), extending `esp32` without `tools/version.py` side effects breaking it. `native` filter unchanged (`+<gen/> +<render/> +<model/>`); make sure `gen/mock_frames.h` does not break it.
- [ ] **Step 3: Branding.** Apply the values in Global Constraints to `config.h` (`WIFI_AP_SSID`, `HOSTNAME`, `RELAY_BASE`, `RELAY_URL` stays `"/bills"` until Task 3.2), `net.cpp` (`wm.setTitle`), `relay.cpp` (`setUserAgent`), `main.cpp`/`health.cpp` banners and log strings. Change `screenWifiSetup`, `screenSplash` and `screenSafeMode` text to SPORTS (`SPORTS-`/`BOARD` on wifi; `SPORTS`/`LOADING` on splash; `SPORTS`/`BOARD` on safe mode), drawn to match `sys_wifi.png` / `sys_safe.png`. Leave the Bills screens (`GO BILLS` clock, live, next game …) unchanged.
- [ ] **Step 4: Generators.** Re-point `gen_expected.py`: Bills PNGs/GIFs from `assets/mockups/raw/bills/`; `wifi_setup` → `raw/sys_wifi.png` and `safe_mode` → `raw/sys_safe.png` (keep the C identifiers `EXPECTED_wifi_setup` / `EXPECTED_safe_mode` so tests don't change names); relay cases from `relay/test/fixtures/cases` (same relative path). Re-point `gen_anims.py` to `tools/mockups/render.py` here and the GIFs in `raw/bills/`. Run all three generators with `/usr/bin/python3 -B`. Generated `src/gen/anims_gen.*` and `fonts_gen.*` must come out byte-identical to the Bills copies (`cmp`). Only `test/gen/expected_frames.h` may differ, in the two system frames.
- [ ] **Step 5: Verify.** Run `pio test -e native`: all 75 Bills tests pass, with the wifi/safe goldens now SPORTS. Run `pio run -e dev`, `pio run -e rob`, `pio run -e demo` and `pio run -e mockview`: all build. Report flash/RAM % for dev.
- [ ] **Step 6:** Run `grep -rn -i 'bills-board\|BILLS-BOARD\|Bills Board\|BillsBoard' firmware/` and expect no hits outside comments that explain provenance ("copied from the Bills Board firmware"). Commit: `firmware: copy Bills platform as Sports Board (SPORTS-BOARD, new relay base)`.

### Task 3.2: Parse `GET /board`

**Files:**
- Modify: `src/model/bills_state.h/.cpp`, `src/relay.cpp`, `include/config.h`
- Create: `src/model/relay_url.h/.cpp` (pure, native-testable), `test/fixtures/board-live-20261205.json` and `board-mock-td-live.json` (already saved from the deployed relay; do not edit)
- Modify: `tools/gen_expected.py` (emit `test/gen/board_cases.h`), `test/test_native/test_main.cpp`

**Interfaces:**
- Consumes: Task 3.1 tree.
- Produces:
  - `bool parseBillsObject(JsonObjectConst o, BillsState &out);` holds the existing field reads (the root-level reads in `parseBills` move here unchanged).
  - `bool parseBills(const char *json, size_t len, BillsState &out);` keeps its behavior (deserialize, then `parseBillsObject(root)`).
  - `bool parseBoard(const char *json, size_t len, BillsState &out);` deserializes and requires `root["bills"]` to be an object; `parseBillsObject` reads it. `out.ts` and `out.poll` then come from the top-level `ts`/`poll` when present (poll through `clampPollSeconds`); otherwise the block's values stay. `stale` comes from the bills block. On any failure it returns false and leaves `out` untouched.
  - `String`-free helpers in `relay_url.h`: `void boardUrl(char *buf, size_t n, const char *base, const char *mockName);` gives `base + "/board"`, or `base + "/board?mock=1&bills=" + mockName` when `mockName` is non-null and non-empty. `void boardListUrl(char *buf, size_t n, const char *base);` gives `base + "/board?mock=1&bills=list"`.

- [ ] **Step 1: Failing tests** in `test_main.cpp`:
  - `board_live_fixture_parses`: parse `board-live-20261205.json` (embedded via `board_cases.h`). Expect state Pre, opp `NE`, `nextDay "SUN 12/6"`, `nextTime "4:25 PM"`, `ts 1796488908`, `poll 900`.
  - `board_mock_td_live_parses`: the 1084-byte fixture parses. Expect state In, and the event id equals the fixture's `bills.event.id`.
  - `board_uses_top_level_poll_and_ts`: the live fixture with top-level `poll` set to 10 and `ts` to 1796500000 (edit in test via a small JSON literal, not the fixture). Expect `s.poll == 10` and `s.ts == 1796500000`.
  - `board_without_bills_is_failure`: `{"v":1,"ts":1,"poll":60}`, `{"bills":null}`, `{"bills":[]}`, `{"bills":{"state":"weird"}}`, `"garbage"` all return false, and a pre-filled `out` is unchanged.
  - `every_relay_case_as_board`: for every `RELAY_CASES[i]`, wrap it as `{"v":1,"ts":<case ts>,"poll":<case poll>,"bills":<case>}`. `parseBoard` yields the same `BillsState` fields as `parseBills` on the bare case (compare state, scores, `q`, `clock`, `poss`, event id, next day/time, poll, ts).
  - `mock_query_shape`: `boardUrl(buf, …, "https://x", "bills-td")` == `"https://x/board?mock=1&bills=bills-td"`; null/empty name → `"https://x/board"`; `boardListUrl` → `"https://x/board?mock=1&bills=list"`.
- [ ] **Step 2:** Run `pio test -e native`. The new tests fail (undefined `parseBoard` / `boardUrl`).
- [ ] **Step 3: Implement** the interfaces above. Add `relay_url.cpp` to the native filter (`+<model/>` covers it). In `gen_expected.py`, emit `BOARD_CASES[]` (`{name, json}`) from `test/fixtures/board-*.json`.
- [ ] **Step 4: Wire it in.** In `config.h`, set `RELAY_URL` to `RELAY_BASE "/board"` (or drop it in favor of `boardUrl`). In `relay.cpp`, `doPollInner`, the clock-bootstrap re-fetch and `doMock` use `parseBoard`. `doMock(name)` fetches `boardUrl(…, RELAY_BASE, name)`. `doList` fetches `boardListUrl`, accepts HTTP 400, and prints the `valid.bills` names (one line, space-separated). Update the stale `~0.5 KB` comment on the size cap to `/board budget 2 KB`.
- [ ] **Step 5: Verify.** `pio test -e native`: all pass (75 + 6). `pio run -e dev` builds. Commit: `firmware: poll /board and read the bills block (parseBoard, mock URL helper)`.

### Task 3.3: On the panel (controller, not delegated)

- [ ] **Step 1:** Flash `dev` to Rob's plugged-in board (`pio run -e dev -t upload`). The serial monitor at 115200 must show `=== Sports Board ===`, then the `SPORTS-BOARD` portal (screen matches `sys_wifi`).
- [ ] **Step 2:** Rob joins `SPORTS-BOARD` from his phone and picks his WiFi (one numbered command/step list per his rules). The serial log should show `poll ok http=200 state=pre … poll=900s`, and the panel the Bills next-game card (`AT NE` / `SUN 12/6` / `4:25 PM`, alternating as on Mom's board).
- [ ] **Step 3:** Run serial `m bills-td` → touchdown animation, then the live screen. Run `m final-win` → the win screen. Run `m live` → back to live data. Run serial `S` → stats line.
- [ ] **Step 4:** Show Rob, ledger entry, stop for the Phase 3 OK.
