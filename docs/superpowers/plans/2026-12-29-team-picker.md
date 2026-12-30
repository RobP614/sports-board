# Team Picker Implementation Plan (design step 3)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The board follows up to six teams picked on its settings page (the Bills, any NHL team, and the Amerks where unlocked), in list order.

**Architecture:** `Team` stops meaning "one of three" and becomes an index into the generated catalog table, so every per-team rule keeps its shape. Per-team state lives in a small map keyed by `Team`, so reordering moves nothing. The board data becomes an ordered list of blocks read from `/v2/board`. The list itself is a setting.

**Tech Stack:** ESP32-S3 Arduino (PlatformIO), ArduinoJson 7.4.2, plain JavaScript, Python generators (Pillow), Unity native tests, TypeScript Worker (mock endpoint only).

**Spec:** `docs/superpowers/specs/2026-12-29-team-picker-and-settings-design.md` (4.1, 4.5-4.7, 5.1-5.4, 7) and `docs/SPEC.md` 7.7 (the `/v2/board` contract), 8 (rotation). Read both first.

## Global Constraints

- Branch `team-catalog` in `~/Documents/SportsBoard-settings`. Never edit `~/Documents/SportsBoard`, `Bills` or `ShackBoard`. Implementers do not push, tag, deploy, flash or contact the real board.
- The three original teams' golden frames and animations stay pixel-identical. Existing tests change only where a type or accessor changed, never an expected value. A test that must change its expectation is reported, not edited.
- At most 6 teams. Ids as in `catalog/teams.json`. The generated files are never edited by hand.
- LED text B8 or B12, nothing one pixel wide, `AND` not `&`, header bars 35%. `check_bold.py`: 0 violations.
- `BRIGHTNESS_CAP`, the panel self-heal, watchdog, safe mode and rollback do not change.
- No new libraries. Portable code in `src/model/` and `src/render/`, no Arduino headers there. Settings are touched only by the loop task; the relay task gets a copy of the list under its mutex.
- Large structs (`BoardState`, `KeptBoard`) are static, never on a task stack.
- No personal or family details: the GitHub repo is public. No team logos.
- Commit per task, by path. End messages with `Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>`.

## Review Focus

1. The existing board updates: Amerks, Bills, Sabres in that order, its brightness kept, no past celebration replayed. (Tasks 3, 4)
2. A goal is taken back and the feed falls back to the previous goal's id: nothing is celebrated. (Task 2)
3. The list is reordered, or a team removed, while its celebration is playing or waiting: no crash, no wrong team's screen, no replay. (Tasks 2, 4)
4. Two picked teams play each other, one of them on the ESPN fallback with a different `gid`: the game is shown once. (Task 2)
5. A saved team id this version does not know (after a rollback): kept, listed on the page, not polled, not shown. (Tasks 3, 5)

## Files

| File | Responsibility |
|---|---|
| `tools/catalog/gen_catalog.py` | Also writes the firmware table and the page's team list |
| `src/gen/catalog_gen.{h,cpp}` | `CATALOG[]`, `enum class Team`, named constants for the three originals |
| `src/gen/hockey_anims_gen.{h,cpp}` | Goal and win frames for every hockey team |
| `src/model/team_map.h` | `TeamMap<T>`: up to 6 entries keyed by `Team` |
| `src/model/board_v2.{h,cpp}` | `/v2/board` parser |
| `src/model/same_game.{h,cpp}` | Which picked teams are in a game already shown for a higher team |
| `src/model/{board_merge,phase,director,event_queue,final_hold,ota_policy}.*` | As now, over the list instead of three fixed teams |
| `src/render/{hockey,cards}.*`, `src/model/team_style.*` | Drawing from the catalog |
| `src/model/settings.*`, `src/settings_store.cpp` | `teams` section, Amerks unlock, upgrade |
| `src/relay.cpp`, `src/model/relay_url.*`, `src/main.cpp` | URL from the list, re-poll on change |
| `data/`, `webdev/` | My teams section |
| `relay/src/v2.ts`, `relay/src/mocks_v2.ts` | `/v2/board?mock=1` |

---

### Task 1: Firmware catalog, page list and celebrations

**Interfaces produced:**

```cpp
enum class League : uint8_t { Nfl, Nhl, Ahl };
enum class Team : uint8_t { /* one per catalog entry, catalog order */ None = 255 };
constexpr Team TEAM_BILLS, TEAM_SABRES, TEAM_AMERKS;      // also Team::Bills, Team::Sabres, Team::Amerks as enumerators
constexpr int TEAM_COUNT;
struct CatalogEntry { const char *id, *name, *abbr, *shortName; League league;
                      uint32_t bar, text, a, b; uint32_t stripes[3]; uint8_t stripeCount;
                      struct { uint8_t x; uint32_t color; } pipe[2]; uint8_t pipeCount; bool goSwap; };
const CatalogEntry &catalog(Team t);                      // t must be valid
Team teamById(const char *id);                            // Team::None when unknown
const Anim *hockeyAnim(Team t, bool win);                 // nullptr for a non-hockey team
```

- [ ] Catalog: optional boolean `goSwap` (clock card draws GO in `b` and the name in `a`), true only for `ahl.roc`; validated; `relay/src/gen/catalog.ts` unchanged. Remove the special cases for it from `team_sheet.py`.
- [ ] `gen_catalog.py` also writes `catalog_gen.{h,cpp}` and `firmware/data/teams.json` (`[{id, league, name}]`, by league then name). `--check` covers all outputs.
- [ ] `gen_anims.py`: goal and win for all 33 hockey teams from `goal_anim` / `win_anim`, in their own generated file. Failing test first: decoded frames for Sabres and Amerks equal today's, frame by frame, durations included. Measured estimate for all teams is about 870 KB; report the real image size (slot is 8 MB).
- [ ] CI runs `gen_catalog.py --check`. Commit.

### Task 2: Six teams through the model

**Interfaces produced:**

```cpp
constexpr int MAX_TEAMS = 6;
template <typename T> class TeamMap;   // T *find(Team); T &get(Team) (adds, at most MAX_TEAMS); void keepOnly(const Team *list, int n)
struct TeamBlock { Team team; BillsState nfl; HockeyState hk; char gid[24]; int64_t start; char nextGid[24]; bool valid() const; };
struct BoardState { int64_t ts; int poll; bool stale; int n; TeamBlock blocks[MAX_TEAMS]; TeamBlock *find(Team); };
bool parseBoardV2(const char *json, size_t len, BoardState &out);
void mergeBoard(KeptBoard &k, const BoardState &fresh, const Team *list, int n, uint32_t nowMs, int64_t now);
bool sameGame(const TeamBlock &a, const TeamBlock &b);        // the current game
bool sameNextGame(const TeamBlock &a, const TeamBlock &b);
```

Decisions:
- `parseBoardV2` is true for `v: 2` with a `teams` array, an empty one included (an empty reply must satisfy the update rollback check). A bad block is skipped alone. Unknown ids are skipped.
- `next` has no day or time text: the board formats both from `start` in its zone. `localizeBoard` becomes that formatting. NFL `poss` is `US`/`OPP`, `brk` is `to_us`/`to_opp`.
- Merge keeps today's rules per team. The kept order is always `list`, not the reply's; a team not in `list` is dropped with its freshness; a team in `list` with no block yet is present and invalid.
- Current start: the block's `start` when > 0, else today's rule R4.
- **Same game:** equal non-empty `gid`; or same league, each opponent abbreviation is the other team's, both starts known and less than 6 h apart. The higher team in the list keeps the game. For the lower one that game gives no Live, Peek, Final, Today, AtGame or Next card and its events are recorded, not played; it then falls to its next game, if that is a different one.
- Every "Team order" tie in SPEC 8 becomes list order. The clock card steps through the list. Empty list: `Card{Clock, Team::None}`.
- Live playlist: 1 to 3 participants as today. 4 to 6: featured 16 s, every other participant 8 s.
- **Taken-back goals:** the queue remembers the last 8 ids per team (played or recorded); an id among them is Ignored. Also, a hockey GOAL arriving with our score lower than at the previous block of the same game is Recorded. The Bills touchdown-before-extra-point rule checks the same memory.
- `keepOnly` on the queue drops a removed team's waiting event and stops its running animation. Reordering touches neither.
- Saved ids: `TeamEventIdStore` stays per team; the key becomes the team id (Task 4).
- AHL-only rules (`t == Team::Amerks` today) test the league.
- `otaBoardSummary` and `boardHasLiveGame` cover every block.

- [ ] Failing tests: 0, 1 and 6 teams; the six-team reply under 4096 bytes from the relay's own fixture; each rule above; Review focus 2, 3, 4; 4 to 6 live games' dwell times; a second goal taken back then a new goal (plays); mirrored final then each team's different next game.
- [ ] Implement. The existing evenings, golden frames and director tests pass with a list of the three original teams. Commit per module where it builds.

### Task 3: Settings and the upgrade

- `Settings` gains `teams[MAX_TEAMS] {Team team; bool on;}`, `teamCount`, and `Team active[MAX_TEAMS]`, `activeCount` (known and switched on, in order).
- Document: `"teams":{"list":[{"id":"nhl.chi","on":true}]}`. A patch replaces the whole list.
- Load: malformed entries and repeats dropped, more than 6 cut, unknown ids kept in the document and left out of `teams`. A missing section is an empty list.
- Patch refusals, in plain English: over 6 ("The board can follow up to 6 teams."), a repeat, an id unknown to this version unless the saved document already has it, `ahl.roc` when locked.
- Unlock: NVS namespace `bb`, key `ahl` (outside the settings). Set by the USB-only command `Y` (listed with the USB-only commands and refused from the web), and by the upgrade.
- Upgrade, decided at boot from what is stored, before anything is written: the saved document has no `teams` key **and** any of the old keys `evid`, `evid_s`, `evid_r` exists. Then unlock the Amerks, save the list `ahl.roc`, `nfl.buf`, `nhl.buf` (all on), and copy the three old event ids to the new keys. The old keys stay, so a rollback works. If saving fails, use the list for this run and try again at the next boot.
- "Reset settings" gives an empty list and does not repeat the upgrade.
- `GET /api/status` gains `"ahl": true|false`.

- [ ] Failing tests: Review focus 1 and 5; upgrade with each subset of old keys; no old keys gives an empty list and stays locked; reset then reboot stays empty; failed save; corrupt list; every refusal; a document from this version read by the previous version's rules keeps its brightness.
- [ ] Implement. Commit.

### Task 4: Drawing, polling and wiring

- Drawing takes everything from `catalog(t)`. Clock card and dividers as `team_sheet.py` (`clock`), next-game header as its `next_card` (team bar ends at `max(20, 2 + width + 1)`, opponent centered in the rest).
- No-teams clock card: as the approved mockup (`clock_none` in `tools/mockups/hockey.py`), also when every team is off.
- Poll `RELAY_BASE "/v2/board?teams=<ids>"` with the active list; an empty list still polls. A changed active list: merge drops what left, the tracker, queue and alt tracker `keepOnly`, and a poll starts at once. A reply for an older list is merged by id under the new list.
- A team just added: its first block only records its event (today's priming).
- Event ids: NVS namespace `evt`, key = team id.
- Serial and log lines name teams by id. `s` prints one line per listed team.
- Mock boards: `m <id>=<case> ...` calls `/v2/board?mock=1&teams=<ids>&cases=<cases>`; `m list`, `m live` as now. The evening and the demo carry their own three-team board and ignore the settings.
- Relay: `/v2/board?mock=1` builds each block from the existing `/board` mock cases (Bills cases for `nfl.buf`, Sabres cases for any NHL id, Amerks cases for `ahl.roc`) through the same code as live blocks; unknown case: 400 with the names; off when `ALLOW_MOCK` is not `true`.

- [ ] Golden frames from Python for CHI, UTA, VGK, LAK, TBL and FLA (live, final win and loss, next, clock, intermission table) and the no-teams card; the header for every hockey team. `check_bold` 0.
- [ ] Implement; dev and rob builds; report image size and the static RAM change against `c678f54`. Update SPEC 5, 7 and 8. Commit.

### Task 5: My teams on the page

- Section above Brightness, from `/teams.json`: numbered rows with name, league, on/off switch, up, down, remove; "Add a team" opens league then team (names as in the catalog, already picked ones left out; AHL offered only when status says so; the NFL list holds the Bills). Full at 6: the button is replaced by "The board can follow up to 6 teams."
- Each change saves at once through the existing queue and states what happened under the row; a refusal puts the old list back and says why. Changes built on the newest saved list, so two phones do not undo each other within one page refresh.
- No teams: the section says "No teams yet" with "Add a team" already open.
- An id this version does not know shows as "A team this version does not know", with remove only.
- Works with a screen reader and a keyboard: real buttons with full labels ("Move Buffalo Bills up"), focus stays on the moved row.
- The Reset text changes to say that it also removes the teams.
- `webdev/mock-api.js` follows Task 3's rules.

- [ ] Implement; try it at phone width in both an empty and a six-team state. Update `firmware/README.md`. Commit.

### Task 6: On the board

- [ ] Whole-branch review by a fresh reviewer; fix what is real.
- [ ] Deploy the relay mock endpoint and release a beta (both by the coordinator, with the owner's OK).
- [ ] On the owner's board: teams, order, brightness and Amerks unlock survive the update; nothing replays; free heap and stack headroom recorded.
- [ ] Add the Blackhawks and compare a real game with the NHL's data. Two picked teams in one game (mock). Reorder and remove during a live game. Remove the test teams afterwards.

**Then stop.** The owner tries the picker before the ship step.

## Outcome (v0.4.0-beta.3, 2026-12-29)

Tasks 1 to 5 done, reviewed, on the owner's board. 469 native, 485 relay and 125 page checks pass.

- Upgrade on the real board: Amerks, Bills, Sabres in that order, brightness kept, Amerks unlocked, nothing replayed, image validated at the first poll.
- Six teams with four live games: all scores matched the NHL, the shared game (COL and STL) showed once, reorder and removal during live games took effect with the next poll. Two real goals (UTA) were celebrated once each.
- Minimum free heap 48,520 B (66,196 B with three fixed teams), stack headroom loop 3,852 B, relay 10,948 B, longest poll 2.3 s.
- Relay with `/v2/board?mock=1` and the Amerks summary fix deployed with the owner's OK: version 162fa091-cc32-4e01-8145-1623052e73f0 (before: 931d541b-22d4-409d-86cf-8809aa8e183b). `/board` and `/v2/board` answers unchanged apart from `ts`.
- Mocks on the board: a Blackhawks win was celebrated; with BUF and SEA in one game only the higher team's goal was.
- Not checked on the board: a taken-back goal, an empty list, the page on a phone.
