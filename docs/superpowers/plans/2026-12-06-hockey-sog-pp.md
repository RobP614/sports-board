# Hockey SOG + Sabres Power Play Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Hockey live screens show `SOG us-opp`, and the Sabres show a live PP/PK line with its time, rotating with the scorer line in the status-line alternate.

**Architecture:**
- **Relay:** fills the existing `pp` field (Sabres, from the NHL landing `situation`) and a new optional `sog` field (Sabres from the landing, Amerks from the gc-clock `shots_on_goal`).
- **Firmware:** parses `sog`; a pure picker rotates the alternate line through PP, scorer, then SOG.

**Tech Stack:**
- Relay: TypeScript, vitest.
- Firmware: C++ (PlatformIO, native Unity tests).
- Mockups: Python + Pillow (`/usr/bin/python3`).

**Spec:** docs/superpowers/specs/2026-12-06-hockey-sog-pp-design.md (and docs/SPEC.md 5.2, 7.1).

## Global Constraints
- **Contract:** `sog: {us: number, opp: number} | null`, optional and additive; older boards ignore it. `pp` keeps its shape: `{side: "us"|"opp", clock: string} | null`.
- **Copy:** `SOG 9-4` in B8 WHITE, centred, ours first. PP copy unchanged: `PP 1:32` YELLOW, `PK 0:48` RED, `POWER PLAY` / `PEN KILL` when there is no time.
- **Timing:** the existing `HK_ALT_CLOCK_MS` / `HK_ALT_LINE_MS` (clock 4 s, alternate 2 s).
- **Data sources:** HockeyTech gets NO new calls and NO Amerks PP. The ESPN NHL fallback and the amerks.com web fallback give `sog: null`, `pp: null`.
- **Repo:** shared checkout on phase-1. No stash, reset, checkout, restore or branch switch. No push, tag, deploy or flash. Use explicit `git add` paths.
- **Commits:** end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- **Secrets:** HockeyTech key handling untouched; never log raw HockeyTech bodies.

## Review Focus
1. **Pulled goalie** with 6v5 (situationCode "0651" or "1560") must give `pp: null`, not a power play. Test in Task 1.
2. **4-on-4** (situationCode "1441") gives `pp: null`. Test in Task 1.
3. **Landing for a different game id**, or an intermission, gives `pp: null` and `sog: null` (stale PP between periods). Test in Task 1.
4. **Shots missing or not numbers** (gc-clock without `shots_on_goal`, or with "" values) give `sog: null`, and the board never draws `SOG 0-0` for it. Tests in Tasks 1 and 2.
5. **PP plus a recent scorer plus SOG** all applicable: each shows in turn, and none starves. Test in Task 2.

---

### Task 1: Relay — `pp` (Sabres) and `sog` (Sabres, Amerks)

**Files:**
- Modify: `relay/src/board.ts` (the HockeyBlock type plus `emptyHockey`: `sog: null`)
- Modify: `relay/src/nhl.ts` (`mapSabres`)
- Modify: `relay/src/ht.ts` (`mapRoc`)
- Check: `relay/src/espn_nhl.ts` and `relay/src/web_roc.ts` keep `sog: null`
- Tests: `relay/test/nhl.test.ts`, `relay/test/ht.test.ts`

**Interfaces:**
- Produces:
  - `export function ppFromSituation(situation: Json, home: boolean): HockeyBlock["pp"]` in nhl.ts;
  - `export function sogFromClock(clock: Json, home: boolean): HockeyBlock["sog"]` in ht.ts;
  - `HockeyBlock.sog?: { us: number; opp: number } | null`.

- [ ] **Step 1: Failing tests (nhl.test.ts)**
  - `ppFromSituation({situationCode:"1451", timeRemaining:"02:00", homeTeam:{strength:5}, awayTeam:{strength:4}}, false)` → `{side:"opp", clock:"2:00"}`. BUF is away; this is the real capture from 2026-12-06.
  - The same with `home=true` → `{side:"us", clock:"2:00"}`.
  - `"1351"` (5v3, home more), away → `{side:"opp", ...}`.
  - `"1441"` → `null`.
  - `"0651"` → `null`; `"1560"` → `null` (pulled goalie).
  - Missing `timeRemaining` → `clock: ""`.
  - `"00:45"` → `"0:45"`.
  - `undefined` / `{}` → `null`.
- [ ] **Step 2: Failing fixture tests.** `mapSabres` on `relay/test/fixtures/nhl/live/20261207T012741Z-landing.json` plus that capture's schedule:
  - `pp` deep-equals `{side:"opp", clock:"2:00"}`;
  - `sog` equals the landing's BUF/SEA `sog` values;
  - with an intermission landing (pick one from `fixtures/nhl/live` with `clock.inIntermission` true), `pp` is `null`.
  - Find how the existing nhl tests build schedule inputs and reuse that.
- [ ] **Step 3: Failing tests (ht.test.ts).**
  - `sogFromClock` on `fixtures/ahl/game-1029424-gc-clock-LIVE.json`: home {1:2, 2:11, 3:10} = 23, visiting {1:13, 2:11, 3:5} = 29. us/opp by `home`.
  - Missing `shots_on_goal` → `null`.
  - Any non-numeric value → `null`.
  - `mapRoc` on a live fixture gives `sog` and `pp: null`.
- [ ] **Step 4: Implement.**
  - Situation-code digits are [awayGoalie, awaySkaters, homeSkaters, homeGoalie].
  - PP only if both goalies are 1 and the skater counts differ; the side with more skaters is on the PP.
  - Strip one leading zero from the minutes.
  - In `mapSabres`, set `pp` and `sog` only when the landing is the current game, state is "in", and not intermission. Otherwise `null`.
  - In `mapRoc`, set `sog` from the clock used for the current game; `pp` stays `null`.
  - Fix any `expected` blocks in relay case fixtures that now gain `sog`.
- [ ] **Step 5:** Run `cd relay && npx vitest run && npx tsc --noEmit`. Expected: all pass.
- [ ] **Step 6:** Update SPEC:
  - §2: the landing DOES give the power play (`situation`, timeRemaining); fix the wrong sentence.
  - §7.1 hockey block example: `"sog": {"us": 9, "opp": 4}` with a comment saying null when unknown.
  - Note that the Amerks have no PP.
  - Commit "Relay: Sabres power play from the NHL landing, shots on goal for Sabres and Amerks".

### Task 2: Firmware — parse `sog`, rotate the alternate line, SOG frame

**Files:**
- Modify: `firmware/src/model/hockey_state.h/.cpp` (fields and parse)
- Modify: `firmware/src/render/hockey.h/.cpp` (`hkSogText`)
- Modify: `firmware/src/render/cards.cpp:74-81` (rotation)
- Modify: `tools/mockups/render.py` (new `hk_sog` frame), `firmware/tools/gen_expected.py`, `firmware/test/gen/expected_frames.h` (regenerated)
- Tests: `firmware/test/test_native/test_main.cpp`
- Optional: a `firmware/src/model/demo.cpp` demo step showing SOG, if the demo lists every hockey alternate.

**Interfaces:**
- Consumes: the relay `sog` from Task 1.
- Produces:
  - `HockeyState::sogKnown` (bool), `sogUs`, `sogOpp` (int);
  - `bool hkSogText(const HockeyState &s, char *buf, size_t n)` writes "SOG 9-4" and returns false when unknown;
  - `int hkAltPick(const bool have[3], uint32_t cycle)` returns the index (0 = PP, 1 = scorer, 2 = SOG) of the `cycle % count`-th applicable line, or -1 if none.

- [ ] **Step 1: Failing tests.**
  - Parse `"sog":{"us":9,"opp":4}` gives known, 9, 4. `null`, absent, or non-int fields give not known.
  - `hkSogText` gives "SOG 9-4"; not known gives false and "".
  - `hkAltPick({1,1,1}, 0/1/2/3)` → 0, 1, 2, 0.
  - `hkAltPick({1,0,1}, 0/1)` → 0, 2.
  - `hkAltPick({0,0,0}, 5)` → -1.
  - Frame test: the expected frame `EXPECTED_hk_sog` matches `hkLive(... HkLine::Alt, "SOG 9-4", COLOR_WHITE)` for the mockup's state.
- [ ] **Step 2: Implement.**
  - In cards.cpp, build `have[]` from `hkPpText` / `alt.scorer` + `hkScorerLine` / `hkSogText`.
  - `cycle = ms / (HK_ALT_CLOCK_MS + HK_ALT_LINE_MS)`.
  - In the alternate slot, draw the picked line; if none, draw the clock.
  - The opponent-goal line keeps priority as today.
  - Render the mockup: `cd tools/mockups && /usr/bin/python3 render.py`. Move the new hockey frame into the folder the other `hk_*` frames use, delete stray outputs you generated, and keep sheet.png unchanged. Then run `/usr/bin/python3 firmware/tools/gen_expected.py`.
- [ ] **Step 3:**
  - `cd firmware && /opt/homebrew/bin/pio test -e native`: all pass (240 before).
  - `/opt/homebrew/bin/pio run -e dev` and `-e rob`: both build.
- [ ] **Step 4:** Update SPEC §5.2: the alternate rotates through PP, scorer, then SOG; the `SOG 9-4` copy; and skip when unknown. Commit "Hockey status line: shots on goal, alternate rotates PP / scorer / SOG".
