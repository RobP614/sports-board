#pragma once
// Per-team last-good merge (SPEC 7.5): the board keeps the last good block of each picked team and a fresh reply only
// replaces it under the rules below. Portable: fixed arrays, no heap.
#include <stdint.h>

#include "board_v2.h"

// "Empty" = a valid block with state none and no next game: exactly the relay's failure fallback.
bool blockEmpty(const BillsState &s);    // state none and nextKickoff == 0
bool blockEmpty(const HockeyState &s);   // state none and !hasNext

// The board's kept data. b.blocks holds exactly the picked teams, in the picked order; a team without data yet is there
// with an invalid block. The two arrays run alongside b.blocks; 0 = never.
struct KeptBoard {
  BoardState b;
  uint32_t freshMs[MAX_TEAMS] = {};        // millis() when the block was last taken from a non-stale fresh block
  uint32_t emptySinceMs[MAX_TEAMS] = {};   // millis() of the first empty block in the current run of empties

  void clear() {   // see BoardState::clear
    b.clear();
    for (int i = 0; i < MAX_TEAMS; i++) freshMs[i] = emptySinceMs[i] = 0;
  }
};

// Makes the board hold exactly the teams in `list`, in that order: a team that left is dropped with its freshness, one
// that is new gets an invalid block, the rest keep everything. This is all a changed list needs: the trackers and the
// event queue follow the board's teams on their next update.
void keepTeams(KeptBoard &k, const Team *list, int n);

// Merges one parsed reply into `k` under the current team list: first keepTeams(k, list, n), then team by team (a reply
// for an older list just has blocks nobody wants, or lacks one). Top-level ts/poll/stale always come from `fresh`. Per
// team whose block in `fresh` is valid:
//  - R2: a block marked stale (or any block of a body with top-level stale) replaces kept data only when there is none;
//    it never sets freshMs. A block taken this way is marked stale itself, so in the kept board a block's stale() means
//    "no real data of this team yet"; b.stale only describes the last reply.
//  - R1: an empty block replaces kept data only when the kept block is over (not in, not post, and its next start is
//    0 or more than 6 h before `now`), or when empties have arrived for EMPTY_ACCEPT_MS (6 h).
//  - anything else replaces the kept block. A taken non-stale block sets freshMs = nowMs (1 if 0) and clears
//    emptySinceMs.
// A missing or invalid block leaves the team untouched. `now` is epoch seconds (0 = unknown).
void mergeBoard(KeptBoard &k, const BoardState &fresh, const Team *list, int n, uint32_t nowMs, int64_t now);

// Every valid block fresh at `nowMs` (mocks and the scripted evening: they are never re-polled).
void stampFresh(KeptBoard &k, uint32_t nowMs);

// Writes each block's nextDay / nextTime from its epoch start in the board's zone (/v2 sends no text). A block that came
// with its own text keeps it when the time is not a real one ("H:MM AM/PM", e.g. "TBD"); an epoch of 0 writes nothing.
// For the display loop's own copy of the board: call it after every relayGetBoard, so a zone change shows at once.
void localizeBoard(BoardState &b);
