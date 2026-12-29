#pragma once
// Per-team last-good merge (SPEC 7.5): the board keeps the last good block of each team and a fresh /board body
// only replaces it under the rules below. Portable: fixed arrays, no heap.
#include <stdint.h>

#include "bills_state.h"
#include "hockey_state.h"

HockeyState &hockeyOf(BoardState &b, Team t);              // Sabres or Amerks (not Bills)
const HockeyState &hockeyOf(const BoardState &b, Team t);

// "Empty" = a valid block with state none and no next game: exactly the relay's failure fallback.
bool blockEmpty(const BillsState &s);    // state none and nextKickoff == 0
bool blockEmpty(const HockeyState &s);   // state none and !hasNext

// The board's kept data, indexed by (int)Team. 0 in freshMs / emptySinceMs = never.
struct KeptBoard {
  BoardState b;
  uint32_t freshMs[3] = {0, 0, 0};        // millis() when the block was last taken from a non-stale fresh block
  uint32_t emptySinceMs[3] = {0, 0, 0};   // millis() of the first empty block in the current run of empties
};

// Merges one parsed body into `k`. Top-level ts/poll/order/stale always come from `fresh`. Per team whose block in
// `fresh` is valid:
//  - R2: a block marked stale (or any block of a body with top-level stale) replaces kept data only when there is none; it never sets freshMs.
//  - R1: an empty block replaces kept data only when the kept block is over (not in, not post, and its next start is
//    0 or more than 6 h before `now`), or when empties have arrived for EMPTY_ACCEPT_MS (6 h).
//  - anything else replaces the kept block. A taken non-stale block sets freshMs = nowMs (1 if 0) and clears
//    emptySinceMs.
// A missing or invalid block leaves the team untouched. `now` is epoch seconds (0 = unknown).
void mergeBoard(KeptBoard &k, const BoardState &fresh, uint32_t nowMs, int64_t now);

// Rewrites each block's nextDay / nextTime from its epoch start in the board's zone (the relay writes them in Eastern).
// The relay's text stays when the epoch is 0 or the time is not a real one ("H:MM AM/PM"), so "TBD" survives. For the
// display loop's own copy of the board: call it after every relayGetBoard, so a zone change shows at once.
void localizeBoard(BoardState &b);
