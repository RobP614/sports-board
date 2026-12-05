# Phase 4 — Hockey Screens Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The firmware parses the `sabres` and `roc` blocks of `/board` and draws every hockey screen and animation pixel-exactly as the approved mockups. A demo loop shows them all on the panel.

**Architecture:** This adds a portable model (`HockeyState`, `BoardState`, `parseBoardAll`), a `TeamStyle` table, a hockey screen renderer in `src/render/hockey.cpp` (pure functions over `Frame`), and baked goal/win animations generated from `tools/mockups/hockey.py`. Golden-frame native tests compare against `assets/mockups/raw/`. Choosing which screen to show (the Director) is Phase 5. This phase draws a screen given explicit inputs, and the demo loop drives it.

**Tech Stack:** As Phase 3: PlatformIO/Arduino ESP32-S3, ArduinoJson 7.4.2, Unity native tests, `/usr/bin/python3` + Pillow for generators.

**Spec:** `docs/SPEC.md` §5 (screens, 5.1–5.5), §6 (colors), §7.1–7.2 (contract, events). Mockup source of truth: `tools/mockups/hockey.py` (`__main__` lists each mockup's exact inputs) and `assets/mockups/raw/*.png|gif`.

## Global Constraints

- `/Users/robphillips/Documents/Bills` is read-only.
- Pixel-exact: each hockey still listed in SPEC §5's table (except `card_lineup`, `card_scores`, `cmp_*`, `*_ref`) has a golden test equal to its PNG. Each frame of `goal_sabres.gif`, `goal_amerks.gif`, `win_sabres.gif`, `win_amerks.gif` has a golden test. Dynamic tails are drawn by the renderer, not baked.
- Colors exactly SPEC §5.1/§6: SGOLD 255,180,0; SNAVY 0,45,200; header bars at 35% (`HEADER_DIM`); opponent bar 30% after our win (`WIN_OPP_DIM`, as Bills).
- Fonts B8 and B12 only, from the existing `fonts_gen`. Bold check: no single-pixel strokes. Write "AND", never "&".
- The Bills screens and their 81 native tests stay unchanged and passing. The live pipeline (relay poll → Bills screens) keeps working. `parseBoard` (Bills-only) stays until Phase 5.
- Parser rule: missing or wrongly typed fields get defaults; unknown fields are ignored. One bad hockey block never fails the Bills block or the other team.
- Brightness cap 90/255. No secrets.
- Commit on the checked-out branch; never switch branches. Commit trailer `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **Scorer too long for 62 px:** `SAMUELSSON` fits; a hyphenated name too long shows the part after the last hyphen; a too-long name without a hyphen falls back to the period + clock line (Task 4.2, test `scorer_fit_rule`).
2. **Final record line too wide:** `OTL 114-110-14` drops the prefix and shows the record alone in the same color. An empty `rec` shows `WIN` / `LOSS` / `OT LOSS` (Task 4.3, test `final_line_fit_rule`).
3. **Bad or missing hockey block** (`"sabres": null`, `[]`, `{"state":"weird"}`) while Bills is fine: Bills parses, that team is `valid=false`, and the other team parses (Task 4.1, test `bad_hockey_block_isolated`).
4. **Opponent `bg` missing or not 6-hex:** the header uses the default opponent bar color (GRAY at 35%), and the screen still draws (Task 4.1 parse default + Task 4.2 test `opp_bg_default`).
5. **Shootout with `so` null or `per` not in the known list:** `per:"SO"` with `so:null` shows `SO 0-0`. An unknown `per` such as `"3OT"` is drawn verbatim if it fits in 30 px, else blank (Task 4.2, test `odd_period_strings`).

---

### Task 4.1: `HockeyState`, `TeamStyle`, `parseBoardAll`

**Files:**
- Create: `firmware/src/model/hockey_state.h/.cpp`, `firmware/src/model/team_style.h/.cpp`
- Modify: `firmware/src/model/bills_state.h/.cpp` (add `BoardState`, `parseBoardAll`), `firmware/tools/gen_expected.py` (`board_cases.h` picks up the new fixtures automatically if it globs `board-*.json`; check), `firmware/test/test_native/test_main.cpp`
- Fixtures (already saved from the deployed relay, do not edit): `firmware/test/fixtures/board-sabres-{pre,live,int,final_w,final_so}.json`

**Interfaces:**
- Produces:
  - `enum class Team : uint8_t { Bills, Sabres, Amerks };`
  - `enum class PpSide : uint8_t { None, Us, Opp };`
  - `struct HockeyState { bool valid; GameState state; bool detail, home; int usScore; char usRec[16]; char oppAbbr[6]; int oppScore; uint32_t oppBg; char per[6]; char clock[8]; bool brk; PpSide pp; char ppClock[8]; bool so; int soUs, soOpp; char eventId[40]; char eventType[8]; char who[17]; char fin[4]; bool hasNext; int64_t nextStart; char nextDay[12]; char nextTime[10]; bool nextHome; char nextAbbr[6]; uint32_t nextBg; int poll; char src[6]; bool stale; };` Defaults: `valid=false`, `state=None`, `oppBg`/`nextBg` = `COLOR_GRAY`. `GameState` reuses the Bills enum.
  - `bool parseHockeyObject(JsonObjectConst o, HockeyState &out);` returns false (leaving `out` untouched) only when `o` is not an object or `state` is not one of none/pre/in/post. Every other field defaults per Global Constraints.
  - `struct BoardState { int64_t ts; int poll; bool billsOk; BillsState bills; HockeyState sabres, roc; };`
  - `bool parseBoardAll(const char *json, size_t len, BoardState &out);` is true when the body is a JSON object with at least one valid block. Each block parses independently. `ts`/`poll` are top-level (poll through `clampPollSeconds`).
  - `struct TeamStyle { const char *label; const char *word; uint32_t barBase; uint32_t lettering; uint32_t accent; };` and `const TeamStyle &teamStyle(Team t);` with values from SPEC §5.1. Bills: `BUF`/`BILLS`/BLUE/WHITE. Sabres: `BUF`/`SABRES`/SNAVY/SGOLD, accent BLUE. Amerks: `ROC`/`AMERKS`/RED/WHITE, accent BLUE. Add `COLOR_SNAVY` to `colors.h`.
- [ ] **Step 1: Failing tests:** `hockey_pre_fixture` (`board-sabres-pre.json`: sabres state Pre, `nextAbbr "SEA"`, `nextDay "SUN 12/6"`, `nextTime "8:00 PM"`, `nextHome false`, `usRec` equal to the fixture's), `hockey_live_fixture`, `hockey_int_fixture` (`brk` true), `hockey_final_w_fixture` (Post, `event.type "WIN"`), `hockey_final_so_fixture` (`fin "SO"`). Each asserts its fields against the fixture's own values. Also `pp_and_so_shapes` (JSON literals: `pp:{"side":"opp","clock":""}` gives Opp with an empty clock; `so:{"us":1,"opp":0}`), `bad_hockey_block_isolated` (Review Focus 3), `opp_bg_parse_default` (`"bg":"zz"`, missing, `"12345"` → `COLOR_GRAY`), and `team_style_values`.
- [ ] **Step 2:** `pio test -e native`. The new tests fail to compile.
- [ ] **Step 3:** Implement. Reuse the Bills `copyStr`/`parseHex` helpers (move them to a shared internal header if needed; no behavior change for Bills).
- [ ] **Step 4:** `pio test -e native`: all pass. `pio run -e dev` builds. Commit `firmware: parse hockey blocks (HockeyState, BoardState, TeamStyle)`.

### Task 4.2: Live-family hockey screens

**Files:** Create `firmware/src/render/hockey.h/.cpp`. Modify `firmware/tools/gen_expected.py` (add the hockey PNG names; they live directly in `assets/mockups/raw/`), `test_main.cpp`.

**Interfaces:**
- Consumes: `HockeyState`, `TeamStyle`, `Frame`, `drawText*` from `render/frame.h`.
- Produces (all pure, `f.clear()` first):
  - `enum class HkLine : uint8_t { Clock, Alt, End, IntClock };`
  - `void hkLive(Frame &f, Team t, const HockeyState &s, HkLine line, const char *alt, uint32_t altColor);` covers header + piping (SPEC 5.1), scores, PP/PK rails from `s.pp`, and the status line. `Clock` draws period + clock (OT uses the same). `Alt` draws `alt` centered in `altColor` (the caller passes the PP/PK text, scorer or `SEA GOAL`). When `s.per` is `"SO"` the status is the shootout group. `End`/`IntClock` draw intermission per SPEC 5.2.
  - `void hkPpText(const HockeyState &s, char *buf, size_t n, uint32_t &color);` gives `PP 1:32` / `PK 0:48` / `POWER PLAY` / `PEN KILL`. Empty when `pp == None`.
  - `bool hkScorerText(const char *who, char *buf, size_t n);` applies the scorer fit rule (SPEC 5.3) and returns false when the caller must use the Clock line.
  - `void hkHeader(Frame &f, Team t, const char *oppAbbr, uint32_t oppBg, float oppDim);` is shared with Task 4.3/4.4.
- [ ] **Step 1: Failing golden tests**, one per PNG, with inputs equal to that mockup's `hockey.py` `__main__` call: `hk_live_sabres`, `hk_live_amerks`, `hk_pp_us_clock`, `hk_pp_us_alt`, `hk_pk_alt`, `hk_pp_noclock`, `hk_int_end`, `hk_int_clock`, `hk_shootout`, `hk_ot`, `hk_scorer`, `hk_scorer_long`, `hk_opp_goal`. Plus `scorer_fit_rule` (Review Focus 1), `opp_bg_default` (renders, and the right bar equals GRAY at 35%), `odd_period_strings` (Review Focus 5), and `pp_text_variants`.
- [ ] **Step 2:** Run the tests and see them fail.
- [ ] **Step 3:** Implement by porting `hk_header`, `hk_scores`, `hk_live`, `hk_intermission`, `hk_shootout` from `tools/mockups/hockey.py` (and the helpers it uses from `render.py`), matching coordinates exactly.
- [ ] **Step 4:** All native tests pass. Commit `firmware: hockey live screens (golden-tested)`.

### Task 4.3: Final, next, game-day, at-game and clock cards

**Files:** Modify `firmware/src/render/hockey.h/.cpp`, `gen_expected.py`, `test_main.cpp`.

**Interfaces:**
- Produces:
  - `enum class HkFinalLine : uint8_t { Status, Record };`, `void hkFinal(Frame &f, Team t, const HockeyState &s, HkFinalLine line);` covers status `FINAL` / `FINAL OT` / `FINAL SO` from `s.fin`, record `W`/`L`/`OTL` + `usRec` with its color, and the fit rule (Review Focus 2). Win/loss comes from the scores. OTL means a loss with `fin` non-empty. Opponent bar at `WIN_OPP_DIM` after our win; the loser's score is GRAY.
  - `enum class HkNextLine : uint8_t { Day, Time, HomeAway, GameDay };`, `void hkNext(Frame &f, Team t, const HockeyState &s, int64_t now, HkNextLine line);` uses the split header x0-20 / x21-63, the `AT`/`VS` label drop rule, and the countdown exactly as Bills (reuse the Bills countdown helper; do not duplicate it) from `s.nextStart - now`.
  - `void hkAtGame(Frame &f, Team t, const HockeyState &s);` draws `HOME GAME` / `AWAY GAME` + `UNDERWAY`.
  - `void hkClockCard(Frame &f, Team t, int hour24, int minute);`. Team Bills delegates to the existing `screenOffseason`.
- [ ] **Step 1: Failing golden tests** (inputs from `hockey.py`): `hk_final_a`, `hk_final_w`, `hk_final_l`, `hk_final_otl`, `hk_next_sabres`, `hk_next_sabres_worst`, `hk_next_amerks_away`, `hk_next_amerks_home`, `hk_gameday_sabres`, `roc_at_game`, `roc_away_nofeed`, `clock_sabres`, `clock_amerks`. Plus `final_line_fit_rule` and `clock_bills_matches_offseason` (Bills clock card is byte-equal to `screenOffseason`).
- [ ] **Step 2:** Run the tests and see them fail.
- [ ] **Step 3:** Implement by porting `hk_final`, `hk_next_header`, `hk_next`, `at_game` and `clock_card`.
- [ ] **Step 4:** All pass. Commit `firmware: hockey final, next and clock cards (golden-tested)`.

### Task 4.4: Goal and win animations

**Executor:** Opus (animation player changes).

**Files:** Modify `firmware/tools/gen_anims.py` (also bake from `hockey.py`), `firmware/src/render/anim.h/.cpp`, `firmware/src/model/event_player.h/.cpp` if needed, `gen_expected.py` (expected frames for the four hockey GIFs), `test_main.cpp`. Regenerate `src/gen/anims_gen.*`.

**Interfaces:**
- Produces: `AnimId::{GoalSabres, GoalAmerks, WinSabres, WinAmerks}`. The baked frames are stages 1–3 of `goal_anim` and the fireworks + word stages of `win_anim`. The dynamic tails are 3 s for goals (the caller may extend to 5 s when not featured; expose `tailMs` override in `renderAnimTail` or an equivalent) and 2 s for wins.
  - `void renderHockeyAnimTail(Frame &f, AnimId id, Team t, const HockeyState &s);` draws the goal tail as `hkLive(…, Alt, scorer)`, falling back to the Clock line per `hkScorerText`. The win tail is `hkFinal(…, Status)`.
  - `AnimId animForHockey(Team t, const char *eventType);` gives `GOAL` → Goal{Team}, `WIN` → Win{Team}, else `None`.
- [ ] **Step 1: Failing tests:** every frame of the four GIFs equals the baked frame or the rendered tail (inputs from `hockey.py`: Sabres `THOMPSON` 4-2 vs SEA; Amerks `ROSEN` 3-1 vs HFD), frame durations equal the GIF's, `anim_for_hockey`, and the existing Bills animation tests unchanged.
- [ ] **Step 2:** Run the tests and see them fail.
- [ ] **Step 3:** Implement. Generated Bills animation data must stay byte-identical (check with `cmp` before/after on the Bills part, or assert in the generator).
- [ ] **Step 4:** All pass. Flash size still under 50%. Commit `firmware: hockey goal and win animations`.

### Task 4.5: Hockey demo loop and panel check (controller runs Step 3)

**Files:** Modify `firmware/src/model/demo.h/.cpp`, `firmware/src/main.cpp`.

**Interfaces:**
- Produces: the demo (env `demo` and serial `d`) cycles every Bills demo step as now, then every hockey still from Tasks 4.2–4.3 (4 s each, the Phase 0 order of `assets/mockups/sheet.png`), then the four hockey animations with their tails. Hockey samples are built in `demo.cpp` from the same inputs as `hockey.py` (no network). Serial `n` / `p` step forward/back while in demo, if the Bills demo has no stepping yet. Serial `D <name>` jumps to a named step.
- [ ] **Step 1:** Add a native test `demo_covers_every_hockey_screen`: the demo step table names every golden-tested hockey screen and animation exactly once.
- [ ] **Step 2:** Implement. `pio test -e native` and `pio run -e dev` / `-e demo` pass. Commit `firmware: hockey demo loop`.
- [ ] **Step 3 (controller):** Flash `dev` to Rob's board. Run serial `d` and watch the loop over serial logs. Show Rob, ledger entry, stop for the Phase 4 OK.
