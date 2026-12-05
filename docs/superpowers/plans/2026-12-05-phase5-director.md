# Phase 5 — Director (rotation and priority) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The board shows all three teams: it keeps each team's last good data, works out each team's phase, rotates the idle and live playlists, plays every team's events once and in order, and replays SPEC §8.8's overlap evening on the panel.

**Architecture:** Everything that decides is portable C++ in `firmware/src/model/` with host tests and injected time: board merge (per-team last good), phase tracker, director (playlists), event queue (multi-team animations), and the card renderer in `firmware/src/render/cards.*`. `relay.cpp` keeps a merged `KeptBoard` instead of a `BillsState`; `main.cpp` becomes a thin loop: system screens first, else the director's card, with events on top.

**Tech Stack:** PlatformIO (pioarduino 55.03.313), Arduino on ESP32-S3, ArduinoJson 7.4.2, Unity host tests (`pio test -e native`).

**Spec:** `docs/SPEC.md` §7.1–7.5 (contract, failures), §8 (Director, the binding authority for this plan), §9 (brightness, OTA gate, boot priming), §10 (testing). Inputs from the Phase 4 final review: `.superpowers/sdd/2026-12-05-phase4-hockey-screens/final-review-phase4.md` (I1–I5, M1–M3).

## Global Constraints
- Work on branch `phase-1` in `/Users/robphillips/Documents/SportsBoard`. Never touch `/Users/robphillips/Documents/Bills` (read-only).
- No relay changes and no deploys in this phase. The firmware must work with the relay as deployed (`roc` is always the empty `none` block until Phase 2).
- Brightness cap 90/255 (`BRIGHTNESS_CAP`), day 90, night 38. Never above the cap.
- Bold style: no new pixels are designed in this phase. Every card is drawn by an existing, golden-tested screen function (`render/screens.h`, `render/hockey.h`).
- Portable code (`src/model/`, `src/render/`) includes no Arduino headers; time is always passed in (`uint32_t nowMs` monotonic, `int64_t now` epoch seconds, 0 = clock unknown).
- No heap allocation in the director, merge, phase or queue code: fixed arrays only. `KeptBoard` is copied by value between tasks under the relay mutex, as `BillsState` is today.
- Event ids are stored and compared in 40-byte buffers everywhere (`EVENT_ID_LEN = 40`).
- NVS: namespace `"bb"`; event-id keys `"evid"` (Bills, unchanged so the saved id survives the flash), `"evid_s"` (Sabres), `"evid_r"` (Amerks).
- Commit trailer: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. Commit per task. No secrets, no WiFi network names in docs.
- All existing tests (132) keep passing; `pio run -e dev`, `-e rob`, `-e demo` build.
- New timing constants go in `firmware/include/config.h` with the SPEC section in a comment. Values (SPEC §8):

| Constant | Value | SPEC |
|---|---|---|
| `IDLE_FINAL_MS` | 10000 | 8.2 #1 |
| `IDLE_TODAY_MS` | 15000 | 8.2 #2, pre-game focus |
| `IDLE_ATGAME_MS` | 8000 | 8.2 #3 |
| `IDLE_NEXT_MS` | 12000 | 8.2 #4 |
| `IDLE_CLOCK_MS` | 10000 | 8.2 #5 |
| `CLOCK_ONLY_MS` | 60000 | 8.2 #5 (only card) |
| `PREGAME_FOCUS_S` | 1800 | 8.2 pre-game focus |
| `FINAL_FRESH_MS` | 180000 | 8.1 FRESH, 8.3 final peek, 8.5 |
| `LIVE_HOLD_MS` | 1000 | 8.3 (re-check while one game in play holds) |
| `LIVE_BREAK_F_MS` / `LIVE_BREAK_OTHER_MS` | 12000 / 6000 | 8.3 one live, in a break |
| `LIVE2_F_MS` / `LIVE2_PEEK_MS` | 20000 / 8000 | 8.3 two |
| `LIVE3_F_MS` / `LIVE3_SECOND_MS` / `LIVE3_THIRD_MS` | 16000 / 10000 / 8000 | 8.3 three |
| `HK_ALT_CLOCK_MS` / `HK_ALT_LINE_MS` | 4000 / 2000 | 5.2 status alternation |
| `HK_INT_END_MS` / `HK_INT_CLOCK_MS` | 4000 / 2000 | 5.2 intermission |
| `HK_FINAL_STATUS_MS` / `HK_FINAL_RECORD_MS` | 4000 / 3000 | 5.4, 8.5 |
| `HK_SCORER_WINDOW_MS` | 60000 | 5.2 |
| `HK_OPP_GOAL_MS` | 5000 | 5.2, 8.4 |
| `EVENT_HOLD_UNFEATURED_MS` | 5000 | 8.4 (animations without a dynamic tail) |
| `EMPTY_ACCEPT_MS` | 6 h | ruling R1 below |
| `LATE_START_MIN` | 21*60+30 | 8.7 |

Existing constants reused as is: `NEXT_LINE_MS`, `NEXT_GAME_HORIZON_DAYS`, `GAMEDAY_START_HOUR`, `FINAL_UNTIL_HOUR`, `LIVE_STALE_MS`, `LIVE_CLOCK_MS`, `LIVE_DOWN_MS`, `RED_ZONE_*`, `OFFLINE_SCREEN_MS`.

## Rulings made while planning (SPEC is silent; record in the ledger)
- **R1 Empty block.** "Empty" = a valid block with `state` none and no next game (hockey `!hasNext`; Bills `nextKickoff == 0`), which is exactly the relay's failure fallback. An empty block replaces kept data only when the kept block is already over (not `in`, not `post`, and its next start is 0 or more than 6 h in the past) or after empties have arrived on every good poll for `EMPTY_ACCEPT_MS` (6 h), so a real end of season still clears. Cost if wrong: an off-season team lingers up to 6 h.
- **R2 Stale block.** A block marked `stale` (or a body with top-level `stale`) replaces kept data only when there is none for that team; it never refreshes the team's freshness time.
- **R3 FRESH final.** A final is fresh only when this boot saw the team change from a non-`post` state to `post`. A reboot during a final does not re-hold the screen for 3 minutes.
- **R4 Current game start** (for the 21:30 rule): the last `next` start seen while the team was `pre`/`none`, kept through `in`. Unknown (board booted mid-game) counts as an early start, so day brightness, which is SPEC 8.7's default for live games.
- **R5 Only LIVE counts as live** for brightness and the live playlist; an `ATGAME` (detail:false) game does not.
- **R6 Bills events without a dynamic tail** (FG, SAFETY, TAKEAWAY) on a game that is not featured: the animation plays as baked, then the director holds that game's peek card for `EVENT_HOLD_UNFEATURED_MS`, then restarts at F (Phase 4 review I3).
- **R7 Mocks** (`m <name>`) replace the whole board as is, bypass the merge, play their events, never persist, and never prime. `m live` restores the kept board.
- **R8 Web-fallback final with no scores** (review M2): a hockey `post` block with `detail:false` and both scores 0 gets no final card (phase from its next game instead).
- **R9 The overlap evening is a firmware demo** (serial `E`), not a relay mock: the relay has no Amerks cases until Phase 2 and must not be redeployed here.

## Review Focus
1. **Relay failure mid-game:** the relay sends the empty fallback block (`state:none`, `poll:60`) for the Sabres during their live game. Expected: the board keeps the Sabres live screen, hides the clock after 3 minutes, never drops to idle cards. Test in Task 5.1 (merge) and Task 5.2 (stale view).
2. **Reboot during a live game or a final:** the feed still carries the last goal id and, after the game, the WIN id. Expected: no goal or WIN replays, no 3-minute fresh hold. Tests in Task 5.5 (priming) and Task 5.2 (R3).
3. **Long event ids:** a 30-char hockey id. Expected: stored, persisted and compared in full, plays once. Test in Task 5.5.
4. **Two events at once:** a Sabres goal arrives while a Bills touchdown is playing, then a newer Sabres goal arrives before the first starts. Expected: Bills finishes, then only the newer Sabres goal plays; nothing is lost across teams. Test in Task 5.5.
5. **Amerks home game (`detail:false`) whose block carries GOAL / WIN events and a live score:** expected no animation, the at-game card in the idle rotation, never a live slot, and the Sabres game that night behaves as a single live game. Tests in Task 5.4 and Task 5.5.

---

### Task 5.1: Board contract completion and per-team merge

Phase 4 review I1, I2, I5 (equivalence test). Model: Sonnet.

**Files:**
- Modify: `firmware/src/model/bills_state.h`, `firmware/src/model/bills_state.cpp` (parse `order`, top-level `stale`; fix the `parseBoardAll` comment, review M4)
- Create: `firmware/src/model/board_merge.h`, `firmware/src/model/board_merge.cpp`
- Modify: `firmware/src/relay.h`, `firmware/src/relay.cpp` (keep a `KeptBoard`; mocks per R7)
- Modify: `firmware/include/config.h` (`EVENT_ID_LEN`, `EMPTY_ACCEPT_MS`)
- Test: `firmware/test/test_native/test_main.cpp`

**Interfaces:**
- Produces:
  - `BoardState` gains `Team order[3]` (default `{Team::Amerks, Team::Bills, Team::Sabres}`) and `bool stale`.
  - Order parsing: keys `"roc"`, `"bills"`, `"sabres"`. Unknown entries and duplicates are skipped; teams that are missing are appended in the default order; a missing or non-array `order` gives the default.
  - `HockeyState &hockeyOf(BoardState &b, Team t)` and its const overload (Sabres / Amerks; asserting not Bills is enough).
  - `bool blockEmpty(const BillsState &)`, `bool blockEmpty(const HockeyState &)` (R1 definition).
  - `struct KeptBoard { BoardState b; uint32_t freshMs[3]; uint32_t emptySinceMs[3]; }`, indexed by `(int)Team`; 0 = never.
  - `void mergeBoard(KeptBoard &k, const BoardState &fresh, uint32_t nowMs, int64_t now)`: top-level `ts`, `poll`, `order` and `stale` always come from `fresh`. For each team whose block in `fresh` is valid, apply R1 and R2. A taken non-stale block sets `freshMs = nowMs` (use 1 if nowMs is 0) and clears `emptySinceMs`. A missing or invalid block leaves the team untouched.
  - relay: `bool relayGetBoard(KeptBoard &out, bool *mock = nullptr)` (false until any block was ever valid). `relayGet(BillsState &, bool *)` stays as a shim returning `out.b.bills` (valid only when `billsOk`), so `main.cpp` and `ota.cpp` compile unchanged until Task 5.7. The OTA "good poll" gate and the clock bootstrap keep their current meaning (`parseBoardAll` succeeded).

- [ ] **Step 1: Write the failing tests**
  - `board_order_parsed_and_defaulted`: `["sabres","roc","bills"]` gives `{Sabres, Amerks, Bills}`; `["roc","roc","x"]` gives `{Amerks, Bills, Sabres}`; missing gives the default; `"stale":true` at top level sets `stale`.
  - `board_all_equals_parse_board_for_every_fixture`: for every `board-*.json` case in `test/gen/board_cases.h`, `parseBoardAll(...).bills` equals `parseBoard(...)` on every field (closes 4.1 Minor 3).
  - `merge_empty_block_keeps_live_sabres`: kept Sabres `in` (score 2-1); fresh Sabres = the empty fallback (`state:none`, no next, `poll:60`). After the merge the kept Sabres are still `in` 2-1 and `freshMs[Sabres]` is unchanged.
  - `merge_empty_block_accepted_after_6h` and `merge_empty_block_accepted_when_kept_is_over` (kept `pre` with next start 7 h in the past).
  - `merge_stale_block_only_fills_empty_slot` (R2).
  - `merge_missing_block_leaves_team` and `merge_one_bad_block_others_fresh`: fresh with a valid `bills`, malformed `sabres` (`"state":"bogus"`): Bills updated, Sabres unchanged.
  - `merge_fresh_block_replaces_and_marks_fresh`.
- [ ] **Step 2: Run them, expect failures** — `cd firmware && pio test -e native` (compile errors for the new names).
- [ ] **Step 3: Implement** the parse additions, `board_merge.*`, and the relay switch. In `relay.cpp`, `latest` / `realLatest` become `KeptBoard`; a real poll parses into a temporary `BoardState` and merges into `latest` under the lock; a mock (`doMock`) builds a `KeptBoard` straight from the parsed body (all `freshMs = nowMs`) per R7; `m live` restores `realLatest` exactly as today. `logPoll` prints each team's state (`bills=pre sabres=pre roc=none`). `doList` prints the three name lists from `valid.bills`, `valid.sabres`, `valid.roc`.
- [ ] **Step 4: Run** `pio test -e native` (all pass) and `pio run -e dev` (builds).
- [ ] **Step 5: Commit** — `git commit -m "Phase 5.1: parse order/stale, per-team last-good merge, relay keeps KeptBoard"`

### Task 5.2: Per-team phase tracker

SPEC 8.1, R3, R4, R8. Model: Opus.

**Files:**
- Create: `firmware/src/model/phase.h`, `firmware/src/model/phase.cpp`
- Modify: `firmware/src/render/screens.h/.cpp` (expose the existing 06:00 rule as `bool finalShownAt(int64_t postSince, int64_t now)`; `chooseScreen` uses it, no behavior change)
- Modify: `firmware/include/config.h` (`FINAL_FRESH_MS`)
- Test: `firmware/test/test_native/test_main.cpp`

**Interfaces:**
- Consumes: `KeptBoard` (5.1).
- Produces:
  - `enum class Phase : uint8_t { None, Next, Today, Live, AtGame, Final };`
  - `struct TeamView { bool valid; Phase phase; bool brk; bool stale; bool fresh; int64_t start; int64_t postSince; };`
    - `brk`: intermission (hockey `brk`) or Bills `q == "HALF"`.
    - `stale`: LIVE and `nowMs - freshMs > LIVE_STALE_MS`.
    - `start`: next game's start for Next/Today, the current game's start (R4) for Live/AtGame, 0 if unknown.
    - `postSince`: epoch when the final was first seen, for ordering finals newest first.
  - `class PhaseTracker { public: void update(const KeptBoard &k, int64_t now, uint32_t nowMs); const TeamView &view(Team t) const; bool anyLive() const; bool liveEarly(int64_t now) const; };`
    - `liveEarly`: some LIVE team whose start is unknown or earlier than `LATE_START_MIN` (Eastern) on its own day. Used by brightness (8.7, R4, R5).
  - Phase rules, exactly SPEC 8.1:
    - Bills: `in` → Live.
    - Hockey: `in` with `detail` → Live; `in` without → AtGame.
    - `post` → Final while `finalShownAt(postSince, now)`, then the next-game rules. R8 is applied here.
    - Next-game rules: start 0 or more than `NEXT_GAME_HORIZON_DAYS` away → None; same Eastern date and hour ≥ `GAMEDAY_START_HOUR` → Today; else Next.
    - `now == 0` (no clock): a team with a known next start is Next, otherwise None.
    - `fresh`: R3, and fewer than `FINAL_FRESH_MS` since the transition (by `nowMs`).

- [ ] **Step 1: Write the failing tests**, all with injected `now` / `nowMs`. Use Sat 2026-12-12 and Sun 2026-12-13 Eastern via `easternToEpoch`.
  - `phase_next_today_boundary_0800`
  - `phase_horizon_21_days_is_none`
  - `phase_hockey_detail_false_is_atgame`
  - `phase_live_break_and_bills_half`
  - `phase_final_until_0600_then_next`
  - `phase_fresh_only_after_seen_transition` (R3: first update already `post` gives fresh=false)
  - `phase_fresh_expires_after_3_min`
  - `phase_stale_after_3_min_without_fresh_block` (Review Focus 1, together with the 5.1 merge test)
  - `phase_web_final_without_scores_skips_final` (R8)
  - `phase_no_clock_next_or_none`
  - `phase_live_early_rules`: start 19:00 → early; 21:30 → late; unknown start → early; no LIVE → false.
- [ ] **Step 2: Run, expect failures.**
- [ ] **Step 3: Implement** `phase.*` and `finalShownAt`.
- [ ] **Step 4: Run** `pio test -e native`; all pass.
- [ ] **Step 5: Commit** — `"Phase 5.2: per-team phase tracker (8.1)"`

### Task 5.3: Director — cards, idle playlist, card boundaries

SPEC 8.2. Model: Opus.

**Files:**
- Create: `firmware/src/model/director.h`, `firmware/src/model/director.cpp`
- Modify: `firmware/include/config.h` (idle constants)
- Test: `firmware/test/test_native/test_main.cpp`

**Interfaces:**
- Consumes: `PhaseTracker`, `TeamView`, `Phase` (5.2); `Team order[3]` (5.1).
- Produces:
  - `enum class CardKind : uint8_t { None, Live, Peek, Final, Today, AtGame, Next, Clock };`
  - `struct Card { CardKind kind = CardKind::None; Team team = Team::Bills; uint32_t dwellMs = 0; };`. Two cards are the same card when kind and team are equal.
  - `int buildIdlePlaylist(const PhaseTracker &p, int64_t now, Team clockTeam, Card out[8])`. Order and dwell exactly 8.2:
    - Finals, newest `postSince` first, 10 s each.
    - Today cards, soonest first, 15 s each.
    - The AtGame card, 8 s.
    - Next cards, soonest first, 12 s each.
    - The Clock card (`team = clockTeam`), 10 s, or `CLOCK_ONLY_MS` when it is the only card.
    - Special cases:
      - Pre-game focus: any team whose start is within `PREGAME_FOCUS_S` and still ahead means the playlist is only those teams' Today cards, 15 s each.
      - A fresh final with nothing live means the playlist is that Final card alone, dwell = the fresh time left.
  - `class Director { public: const Card &tick(const PhaseTracker &p, const Team order[3], int64_t now, uint32_t nowMs); void restartAtFeatured(); bool liveMode() const; Team featured() const; bool isFeatured(Team t) const; Team clockTeam() const; uint32_t cardStartMs() const; };`
  - Boundary algorithm (deterministic, so tests can pin sequences):
    1. The current card ends when `nowMs - cardStartMs >= dwellMs`, or immediately when it no longer fits its team's phase. Fit: Live/Peek need Live, Final needs Final, Today needs Today, AtGame needs AtGame, Next needs Next, Clock always fits.
    2. At a boundary the director rebuilds the playlist for the current mode (live if `p.anyLive()`, Task 5.4; idle otherwise).
    3. It finds the card just shown in the new list. The next card is the one after it; if the card is not found or the list wraps, the next card is index 0.
    4. In idle mode, wrapping to index 0 advances `clockTeam` Bills → Sabres → Amerks → Bills. When the clock card is the only card, every new clock card advances it.
    5. `restartAtFeatured()` makes the next tick a boundary that starts at index 0.
    6. A mode change waits for the boundary, unless the current card no longer fits.
  - `isFeatured(t)`: in live mode, `t == featured()`. In idle mode, true for the team whose card is on screen.
- [ ] **Step 1: Write the failing tests** (playlist builder, plus sequences from `tick` with stepped `nowMs`):
  - `idle_quiet_day_cycle_46s`: Bills Next, Sabres Next, Amerks Next. Expect `[Next×3 by start, Clock]`, 12+12+12+10 s; the clock team advances once per cycle.
  - `idle_order_finals_today_atgame_next_clock`
  - `idle_pregame_focus_30min`: SPEC 8.8 6:35 PM row; two Today cards, 15 s each, nothing else.
  - `idle_fresh_final_holds_alone_3min`
  - `idle_clock_only_60s_slogan_advances` (deep off-season)
  - `idle_card_cut_when_phase_changes` (a Next card whose team goes Today mid-dwell ends at once)
  - `idle_no_clock_shows_next_and_clock_cards` (`now == 0`)
- [ ] **Step 2: Run, expect failures.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `pio test -e native`; all pass.
- [ ] **Step 5: Commit** — `"Phase 5.3: director cards, idle playlist (8.2)"`

### Task 5.4: Director — live playlist, featured game, breaks, finals while live

SPEC 8.3, 8.5, 8.6. Model: Opus.

**Files:**
- Modify: `firmware/src/model/director.h/.cpp`, `firmware/include/config.h` (live constants)
- Test: `firmware/test/test_native/test_main.cpp`

**Interfaces:**
- Produces: `int buildLivePlaylist(const PhaseTracker &p, const Team order[3], uint32_t nowMs, int &othersCursor, Team &featured, Card out[8])`, used by `Director::tick` in live mode.
  - **Featured F:** the first team in `order` that is LIVE and in play (not `brk`, not `stale`). If none is in play, the first LIVE team in `order`. F changes only at card boundaries (events excepted).
  - **Participants:** LIVE teams, plus teams whose final is fresh (R3 window, `FINAL_FRESH_MS`) while another team is LIVE. A fresh-final participant shows a Final card, 8 s, always placed after the live participants.
  - **One participant, F in play:** `[Live F, LIVE_HOLD_MS]`; it repeats, so the screen holds.
  - **One participant, F in a break:** `[Live F 12 s, other 6 s]`.
    - The "other" card cycles through the other teams' Final, Today and Next cards in turn, advancing `othersCursor` each cycle. No clock card, no AtGame card.
    - With no other card at all, F holds as in play.
  - **Two participants:** `[Live F 20 s, Peek or Final 8 s]`.
  - **Three participants:** `[Live F 16 s, second 10 s, third 8 s]`. Second and third are in `order`, with Final cards last.
  - AtGame teams never take a slot (8.6, R5).
- [ ] **Step 1: Write the failing tests:**
  - `live_single_in_play_holds`
  - `live_single_break_rotates_others_no_clock`
  - `live_two_featured_by_order`: Amerks away and Sabres both in play → Amerks 20 / Sabres 8 (8.8 7:05 PM).
  - `live_break_handover_and_takeback`: Amerks `brk` → Sabres 20 / Amerks 8 at the next boundary; Amerks back in play → Amerks 20 again at the following boundary (8.8 7:45 PM).
  - `live_three_games_16_10_8`
  - `live_stale_counts_as_break_for_featuring`
  - `live_fresh_final_takes_peek_slot_3min_then_leaves`: 8.8 9:40 PM; after 3 min, Amerks alone holds.
  - `live_amerks_home_atgame_never_slotted`: Review Focus 5. Amerks `in` detail:false with a score, Sabres in play → Sabres holds alone.
  - `live_to_idle_when_last_game_ends`: the last game goes Post → fresh final alone 3 min (8.8 9:50 PM).
- [ ] **Step 2: Run, expect failures.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `pio test -e native`; all pass.
- [ ] **Step 5: Commit** — `"Phase 5.4: live playlist, featured + peeks, breaks, finals while live (8.3, 8.5)"`

### Task 5.5: Multi-team event queue

SPEC 7.2, 8.4, 9 boot priming; Phase 4 review I3, I4. Model: Opus.

**Files:**
- Create: `firmware/src/model/event_queue.h`, `firmware/src/model/event_queue.cpp`
- Modify: `firmware/src/model/event_player.h/.cpp`: keep the free functions (`animForEvent`, `animForHockey`, `renderAnimPos`, …). `EventPlayer` is replaced by `EventQueue` and deleted, with its tests ported.
- Modify: `firmware/include/config.h` (`EVENT_HOLD_UNFEATURED_MS`)
- Test: `firmware/test/test_native/test_main.cpp`

**Interfaces:**
- Consumes: `KeptBoard` (5.1), `Director::isFeatured` (passed in as a bitmask so the queue stays independent).
- Produces:
  - `class TeamEventIdStore { public: virtual ~TeamEventIdStore() {} virtual void load(Team t, char *out, size_t n) = 0; virtual void save(Team t, const char *id) = 0; };`
  - `enum class EventDecision : uint8_t { Ignored, Started, Queued, Recorded };`. It moves from `event_player.h` to `event_queue.h` and gains `Recorded`. `AnimPos` stays in `event_player.h`.. `Recorded` = id saved without playing (priming, source flip, detail:false, safe mode).
  - `struct EventEnd { bool valid; Team team; AnimId anim; bool featured; uint32_t endMs; };`: the last animation that finished. The director and the renderer use it for the unfeatured restart, R6's hold, and the scorer window.
  - `class EventQueue`, public interface:
    - `explicit EventQueue(TeamEventIdStore *store = nullptr);`
    - `void begin();` loads the three ids.
    - `EventDecision onBoard(const KeptBoard &k, uint8_t featuredMask, uint32_t nowMs, bool mock);` feeds all three teams. Bit `1 << (int)Team` is set when that team is featured; the bits are read when an event starts, not when it is queued. Returns the strongest decision; also logs per team through an optional callback `void (*log)(Team, const char *type, const char *id, EventDecision)`.
    - `void skipAll(const KeptBoard &k, bool mock);` safe mode: records everything, stops and clears the queue.
    - `void playDirect(AnimId id, uint32_t nowMs, uint16_t tailMs = 0);` serial `a` / demo, as before.
    - `void stop();`
    - `void clearMock();`
    - `void update(uint8_t featuredMask, uint32_t nowMs);`
    - `bool active() const;`
    - `AnimPos position(uint32_t nowMs) const;`
    - `Team currentTeam() const;`
    - `const EventEnd &lastEnd() const;`
    - `const char *lastPlayedId(Team t) const;`
    - `bool holdActive(uint32_t nowMs, Team &t) const;` R6: true for `EVENT_HOLD_UNFEATURED_MS` after an unfeatured FG / SAFETY / TAKEAWAY.
  - Rules:
    - **Ids:** 40-byte buffers for last, mock and queued ids, per team.
    - **Persistence:** the real id is persisted when its animation starts.
    - **Mocks:** play, dedupe on a per-team mock id, are never persisted, are never primed (R7).
    - **Priming:** the first valid real block per team after boot records its id and never plays (8.4). This applies again to a team whose block first becomes valid later.
    - **Source flip:** a team whose `src` changed since the last valid block records without playing (7.2).
    - **detail:false:** never plays (hockey; 8.4, 8.6, review I4); its ids are recorded.
    - **Queue:** FIFO, at most one waiting per team. A newer event for a team already waiting replaces it in place, keeping its queue position.
    - **Tail at start time:**
      - A hockey goal: `HK_GOAL_TAIL_MS` when featured, `HK_GOAL_TAIL_UNFEATURED_MS` when not.
      - A Bills touchdown: its own tail when featured, 5000 when not.
      - WIN: always its own tail.
      - FG / SAFETY / TAKEAWAY: baked, then R6's hold when not featured.
- [ ] **Step 1: Write the failing tests** (ports of the existing EventPlayer tests, then):
  - `queue_boot_priming_never_plays_first_block`: Review Focus 2. The goal id and the WIN id are present at boot.
  - `queue_priming_per_team_when_block_appears_later`
  - `queue_source_flip_records_without_playing`: `src` `nhl` → `espn` with a new id.
  - `queue_detail_false_never_plays`: Review Focus 5.
  - `queue_long_id_40_bytes_plays_once`: Review Focus 3, a 30-char id across two polls and a reboot (`begin()` from the store).
  - `queue_fifo_across_teams_newer_replaces_same_team`: Review Focus 4.
  - `queue_tail_decided_at_start_from_featured_mask`: queued while featured, starts unfeatured → 5 s tail.
  - `queue_unfeatured_fg_sets_hold`: R6.
  - `queue_win_tail_never_overridden`
  - `queue_mock_plays_not_persisted_not_primed`
  - `queue_nvs_keys_per_team`: the fake store sees Bills / Sabres / Amerks separately.
- [ ] **Step 2: Run, expect failures.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `pio test -e native`; all pass.
- [ ] **Step 5: Commit** — `"Phase 5.5: multi-team event queue (8.4): FIFO per team, priming, source flip, detail guard"`

### Task 5.6: Card renderer

SPEC 5.2–5.5, 8.3 peeks; Phase 4 review M1. Model: Sonnet.

**Files:**
- Create: `firmware/src/render/cards.h`, `firmware/src/render/cards.cpp`
- Modify: `firmware/src/render/hockey.h/.cpp`: lift the scorer line rule into `bool hkScorerLine(Team t, const HockeyState &s, char *buf, size_t n, uint32_t &color)`. `renderHockeyAnimTail` uses it (review M1).
- Modify: `firmware/include/config.h` (render timing constants)
- Test: `firmware/test/test_native/test_main.cpp`

**Interfaces:**
- Consumes: `Card` (5.3), `KeptBoard` (5.1), `PhaseTracker` / `TeamView` (5.2), `EventEnd` (5.5).
- Produces:
  - `class AltTracker { public: void update(const KeptBoard &k, const EventEnd &e, uint32_t nowMs); bool oppGoal(Team t, uint32_t nowMs) const; bool scorer(Team t, uint32_t nowMs) const; };`
    - Opponent goal: the opponent score rose in the same game (same `oppAbbr`, still `in`, not a shootout). It shows for `HK_OPP_GOAL_MS`. The first observation never counts.
    - Scorer: for `HK_SCORER_WINDOW_MS` after a GOAL animation of that team ended.
  - `void renderCard(Frame &f, const Card &c, const KeptBoard &k, const PhaseTracker &p, const AltTracker &alt, int64_t now, uint32_t ms);`. Every phase below uses the global `ms`, so a held card never restarts its alternation.
    - **Bills Live:** the Bills selector's live branch (`chooseScreen` / `renderScreen` with `in.liveStale = view.stale`, `in.downPhase` from `LIVE_CLOCK_MS`/`LIVE_DOWN_MS`, red zone as today).
    - **Bills Peek:** `screenLive(f, s, false)` (rails on, no red-zone bar, no down line); `screenHalftime` in a break; `screenLiveStale` when stale.
    - **Bills Final:** `screenFinal`.
    - **Bills Today:** `screenGameDay`.
    - **Bills Next:** `screenNextGame` with `nextLineAt`; `screenNextGameStatic` when `now == 0`.
    - **Clock:** `hkClockCard(team, …)` from Eastern `now` (Bills delegates to `screenOffseason`).
    - **Hockey Live (featured):**
      - In a break: `End` for `HK_INT_END_MS`, then `IntClock` for `HK_INT_CLOCK_MS`. `IntClock` falls back to End when there is no clock.
      - `per == "SO"`: `Clock` (the shootout group).
      - Stale: `Clock` drawn from a copy with `clock` blanked.
      - Otherwise:
        - The opponent goal line (`"<ABBR> GOAL"`, GRAY) replaces the status line while `alt.oppGoal`.
        - Else `Clock` for `HK_ALT_CLOCK_MS`, then `Alt` for `HK_ALT_LINE_MS` when an alternate applies: the PP text (`hkPpText`) first, else the scorer (`hkScorerLine`) while `alt.scorer`.
        - With no alternate, `Clock` stays on.
    - **Hockey Peek:** `End` in a break, else `Clock` (blanked clock when stale). Rails as `hkLive` draws them.
    - **Hockey Final:** `Status` for `HK_FINAL_STATUS_MS`, then `Record` for `HK_FINAL_RECORD_MS`.
    - **Hockey Today:** `hkNext` with steps `GameDay`, `Time`, and `HomeAway` for the Amerks only, every `NEXT_LINE_MS`.
    - **Hockey Next:** `Day`, `Time`, and `HomeAway` for the Amerks only.
    - **AtGame:** `hkAtGame`.
- [ ] **Step 1: Write the failing tests.** Each renders a card and compares the frame byte for byte with a direct call to the existing screen function with the same inputs. The goldens already prove those pixels.
  - `card_hockey_live_alternates_pp_then_clock`
  - `card_hockey_live_scorer_window_60s`
  - `card_hockey_opp_goal_line_5s_featured_only`
  - `card_hockey_peek_is_still_clock`
  - `card_hockey_break_end_then_int_clock`
  - `card_hockey_stale_hides_clock`
  - `card_hockey_final_status_record_cycle`
  - `card_hockey_next_amerks_three_steps`
  - `card_hockey_today_gameday_step`
  - `card_bills_peek_no_down_line_rails_on`
  - `card_bills_live_matches_choose_screen`
  - `card_clock_slogans_three_teams`
  - `alt_tracker_first_observation_never_opp_goal`
  - `scorer_line_rule_shared` (tail and alternate give the same text)
- [ ] **Step 2: Run, expect failures.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `pio test -e native`; all pass.
- [ ] **Step 5: Commit** — `"Phase 5.6: card renderer, alt tracker, shared scorer line"`

### Task 5.7: Wire the Director into the firmware; brightness and OTA for all teams

SPEC 8.7, 9; Phase 4 review I4, I5, M3. Model: Opus.

**Files:**
- Modify: `firmware/src/main.cpp`, `firmware/src/ota.cpp`, `firmware/src/health.cpp`
- Modify: `firmware/src/model/brightness.h/.cpp`: `uint8_t brightnessFor(const LocalTime &t, bool liveEarly)` and `brightnessForEpoch(int64_t, bool liveEarly)` replace the `GameState` overloads; update their tests.
- Modify: `firmware/src/model/ota_policy.h/.cpp`: `void otaBoardSummary(const BoardState &b, GameState &state, int64_t &nextStart)`. `state` is `In` when any valid team is `in`. `nextStart` is the earliest start still ahead among the Bills `nextKickoff` and both hockey `nextStart`, 0 if none.
- Test: `firmware/test/test_native/test_main.cpp` (brightness, `otaBoardSummary`)

**Interfaces:**
- Consumes: everything above.
- Behavior of `drawNormal()`:
  1. Read `relayGetBoard(k, &mock)`. On leaving mock mode, call `queue.clearMock()`.
  2. Update `PhaseTracker`, the director (`tick`), `AltTracker`.
  3. Events: in safe mode, `queue.skipAll`; else `queue.onBoard(k, featuredMask, now, mock)` and `queue.update`. When `lastEnd()` changes and the event was not featured, call `director.restartAtFeatured()`.
  4. System screens keep their priority exactly as `chooseScreen`: portal, then safe mode, then offline > 2 min, then Splash while no team block was ever valid.
  5. Otherwise:
     - an active animation is drawn with `renderAnimPos(frame, pos, k.b.bills, in, hockeyOf(k.b, queue.currentTeam()))` (review I4: the real team state, never `noHockey`);
     - else during R6's hold, that team's Peek card;
     - else `renderCard(director card)`.
  6. A mock shows its own frozen `ts` as `now`, as today.
  7. Brightness: `brightnessForEpoch(now, tracker.liveEarly(now))`.
- `ota.cpp`: the gate uses `otaBoardSummary(k.b, …)`. The "good poll this cycle" check is unchanged.
- Serial:
  - `s` prints one line per team (`bills pre next=SUN 12/6 4:25 PM`, `sabres in 2ND 8:42 2-1 fresh=12s`, `roc none`) plus the current card, F and mode.
  - `S` adds loop-task stack headroom (`uxTaskGetStackHighWaterMark(nullptr)`, review M3).
  - The event log line names the team.
- Help text: `m` lists all three case tables.

- [ ] **Step 1: Write the failing tests:**
  - `brightness_live_early_keeps_day_at_night`
  - `brightness_late_start_dims_after_22`
  - `ota_summary_any_team_in`
  - `ota_summary_earliest_future_start`
- [ ] **Step 2: Run, expect failures.**
- [ ] **Step 3: Implement** the model changes, then the wiring.
- [ ] **Step 4: Run** `pio test -e native` (all pass), then `pio run -e dev && pio run -e rob && pio run -e demo` (all build).
- [ ] **Step 5: Flash the dev board and check it over serial on live data.**
  - Run: `pio run -e dev -t upload --upload-port /dev/cu.usbmodem2101`.
  - Serial is read with `~/.platformio/penv/bin/python` (it has pyserial).
  - Expected with today's relay:
    - `s` shows Bills and Sabres `pre` and `roc none`;
    - the idle rotation alternates the Bills next card, the Sabres next card (12 s each) and the clock card (10 s, slogan advancing per cycle);
    - no reset;
    - `S` shows stack headroom above 2 KB.
  - Then `m td` plays the touchdown and `m live` returns with no replay. This is the Phase 3 regression check.
- [ ] **Step 6: Commit** — `"Phase 5.7: Director drives the board; brightness and OTA gate consider all teams"`

### Task 5.8: Scripted overlap evening (host test and serial `E`)

SPEC 8.8, 9 (demo mode: scripted overlap evenings), 10 (Director tests replaying scripted evenings), R9. Model: Sonnet.

**Files:**
- Create: `firmware/src/model/evening.h`, `firmware/src/model/evening.cpp`
- Modify: `firmware/src/main.cpp` (serial `E` toggles the evening; `n` / `p` step scenes while it runs; help text)
- Test: `firmware/test/test_native/test_main.cpp`

**Interfaces:**
- Consumes: `KeptBoard`, `PhaseTracker`, `Director`, `EventQueue`, `AltTracker`, `renderCard`, and the demo's hockey and Bills samples (`demo.cpp`; expose the sample builders it needs).
- Produces:
  - `struct EveningScene { const char *name; int64_t clock; uint32_t ms; };`. `clock` is the Eastern epoch the scene starts at; `ms` is the scene length.
  - `int eveningSceneCount();`
  - `const EveningScene &eveningScene(int i);`
  - `void eveningBoard(int i, KeptBoard &out);`: the board for scene i, all blocks fresh.
- Scenes, on Saturday 2026-12-12 (Sabres 7:00 PM home vs SEA; Amerks 7:05 PM at HFD, away, detail:true; Bills Sunday 1:00 PM):

  | Scene | Clock | Length | Board | Expected |
  |---|---|---|---|---|
  | `2pm` | 14:00 | 50 s | — | Sabres Today 15, Amerks Today 15, Bills Next 12, Clock 10 |
  | `635pm` | 18:35 | 30 s | — | Sabres Today 15, Amerks Today 15 |
  | `7pm` | 19:00 | 15 s | Sabres in | Sabres Live, held |
  | `705pm` | 19:05 | 30 s | Amerks in | Amerks Live 20, Sabres Peek 8 |
  | `720pm` | 19:20 | 25 s | Sabres score and new GOAL id | SABRES GOAL with 5 s tail, then the Amerks card |
  | `745pm` | 19:45 | 30 s | Amerks `brk` | Sabres Live 20, Amerks Peek (END 1ST) 8 |
  | `940pm` | 21:40 | 35 s | Sabres post, win, WIN id | SABRES WIN, then Amerks 20, Sabres Final 8 |
  | `950pm` | 21:50 | 20 s | Amerks post | Amerks Final alone (fresh) |
  | `953pm` | 21:53 | 45 s | Fresh window elapsed (scene clock + 3 min) | Amerks Final 10, Sabres Final 10, Bills Next 12, Clock 10 |
  | `10pm` | 22:00 | 15 s | — | Same rotation, brightness 38 |

  Scene boards are fed through the real `EventQueue` as mocks (they play, never persist, never prime). The director and trackers run on scene time: the scene clock plus elapsed ms. Brightness uses scene time while `E` runs; `E` again (or the end of the last scene) restores live data and automatic brightness.
- [ ] **Step 1: Write the failing test** `evening_8_8_card_sequence`. Replay every scene with injected time in 100 ms steps and assert the "Expected" column: card kind, team, and dwell for the first cycle; the event animations and their tails. This is SPEC §10's scripted evening.
- [ ] **Step 2: Run, expect failure.**
- [ ] **Step 3: Implement** `evening.*` and the serial `E` mode in `main.cpp`. Log each scene name (`evening: 705pm`) and each card change (`card: Live sabres 20s`).
- [ ] **Step 4: Run** `pio test -e native` (all pass) and `pio run -e dev` (builds).
- [ ] **Step 5: Flash and run `E` on the panel over serial.** Expected: all ten scenes in order, card log lines matching the table, no reset. This is what Rob watches for the Phase 5 OK.
- [ ] **Step 6: Commit** — `"Phase 5.8: scripted overlap evening (8.8) as host test and serial E"`

---

## After the tasks
- Final whole-branch review on the most capable model (fable) against SPEC §8, this plan, and Review Focus 1–5.
- Update `firmware/README.md` (serial `E`, the per-team `s` lines, the `m` list) and SPEC §8 only if a ruling changed behavior the SPEC states.
- Stop for Rob: run `E` on the panel, ask for the Phase 5 OK. Nothing is merged to `main` or deployed.
