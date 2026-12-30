#pragma once
// Per-team phase (SPEC 8.1), computed on the board from the kept data (board_merge.h). Portable: time is injected,
// fixed arrays, no heap. Rulings: R3 (held final), R4 (current game start), R5 (only LIVE is live), R8 (web final
// with no scores). The post-game hold window is final_hold.h.
#include <stdint.h>

#include "board_merge.h"
#include "team_map.h"

enum class Phase : uint8_t { None, Next, Today, Live, AtGame, Final };

struct TeamView {
  bool valid = false;     // the team has a kept block; otherwise phase None and the rest zero
  Phase phase = Phase::None;
  bool brk = false;       // LIVE in a break: hockey intermission (brk) or Bills q == "HALF"
  bool stale = false;     // LIVE and no fresh block for more than LIVE_STALE_MS (or never fresh)
  bool held = false;      // FINAL inside its hold window (8.5): endTs + 20 min (loss / tie) or + 45 min (win)
  uint32_t holdLeftMs = 0;    // while held: ms of the hold left at this update (else 0)
  bool peek = false;      // FINAL inside FINAL_PEEK_S of its end: takes a live game's peek slot (8.3)
  int64_t start = 0;      // Next/Today/None/Final: the next game's start; Live/AtGame: the current game's start
                          // (R4); 0 = unknown
  int64_t postSince = 0;  // epoch when this boot first saw the team "post" (0 while not post)
};

// postSince: the relay has no "final at" time, so it is the epoch `now` of the first update in which this boot saw
// the team in state post. A team already post at the first update gets that update's `now` (and no fallback hold). If
// `now` was 0 (no clock) it is set at the first later update with a clock. Leaving post clears it.
//
// Hold (SPEC 8.5, final_hold.h): from the block's endTs on the device clock (`now`), so a board booted during the
// window holds for what is left; without endTs (or without a clock) from the nowMs of the non-post -> post change seen
// in this boot (a final already up at the first update is not held). Win = our score higher.
//
// Phase rules (SPEC 8.1): Bills "in" -> Live. Hockey "in" with detail -> Live, without -> AtGame. "post" -> Final
// while finalShownAt(postSince, now), except R8 (hockey detail:false with both scores 0: no final card); then, like
// pre/none, the next-game rules: start 0 or more than NEXT_GAME_HORIZON_DAYS away -> None; same local date and
// hour >= GAMEDAY_START_HOUR -> Today; else Next. With no clock (now == 0) a known next start is Next, else None.
//
// Current game start: the block's own `start`; when the relay has none, R4: the last next start seen while the team was
// pre/none, kept through "in". A board booted mid-game then has start 0 (unknown), which liveEarly treats as early.
//
// Two picked teams in one game (same_game.h): the higher one in the list keeps it. For the lower one that game does not
// exist here: no Live, AtGame, Final, Today or Next phase; it gets its next game's phase if that is a different game,
// else None. Its transitions are still tracked, so a reordered list needs no catching up.
class PhaseTracker {
 public:
  // Call after every merge (or more often: transitions are detected against the previous update's state).
  // `now` = epoch seconds (0 = unknown), `nowMs` = millis(). Follows the board's teams: a team that is no longer on it
  // is forgotten.
  void update(const KeptBoard &k, int64_t now, uint32_t nowMs);
  void keepOnly(const Team *list, int n);   // forgets the other teams at once
  const TeamView &view(Team t) const;       // an empty view for a team that is not on the board
  const TeamList &teams() const { return teams_; }   // the board's teams in display priority, as of the last update
  bool anyLive() const;
  // Some LIVE, non-stale team whose start is unknown or earlier than LATE_START_MIN (board time, on the start's own
  // day). SPEC 8.7 with R4/R5: such a game keeps day brightness at night. ATGAME and a stale live view never count.
  bool liveEarly(int64_t now) const;

 private:
  struct Track {
    bool seen = false;                  // a valid block has been seen this boot
    GameState prev = GameState::None;   // state at the previous update with a valid block
    int64_t curStart = 0;               // R4
    int64_t postSince = 0;
    uint32_t staleFrom = 0;             // the freshMs that was found too old (0 = none)
    uint32_t seenEndMs = 0;             // nowMs of the seen non-post -> post change (0 = none): the hold fallback
  };
  TeamList teams_;
  TeamMap<Track> track_;
  TeamMap<TeamView> views_;
};
