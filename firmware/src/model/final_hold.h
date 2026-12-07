#pragma once
// Post-game rule (SPEC 8.1, 8.4, 8.5; Rob 2026-12-06), pure and host-tested: how long a final still holds the screen
// (or a live peek slot), and which WIN ids are the relay's replays. Portable: time injected, no Arduino headers.
//   Loss / tie: the final holds FINAL_HOLD_LOSS_S after the game ended. Win: FINAL_HOLD_WIN_S, and the relay sends the
//   WIN again as `<id>-final-r1` / `-final-r2` (+15 / +30 min). The hold applies only with nothing live (director);
//   after it the final is a normal rotation card until 06:00 (finalShownAt).
#include <stdint.h>

#include "board_merge.h"

// The hold length for a final: FINAL_HOLD_WIN_S when we won, else FINAL_HOLD_LOSS_S (a tie holds like a loss).
int64_t finalHoldS(bool win);

// Milliseconds left of a `windowS` window after the game ended (0 = over):
//  - endTs > 0 and now > 0: the window ends at endTs + windowS on the device clock (an endTs after `now`, e.g. a device
//    clock behind the relay's, counts as now, so at most windowS is left);
//  - else seenAtMs != 0: the fallback (older relay, or no clock yet): windowS from seenAtMs, the millis() when this boot
//    saw the change to post;
//  - else 0 (a final already up at boot without endTs is not held, as before).
uint32_t finalWindowLeftMs(int64_t endTs, int64_t now, uint32_t seenAtMs, uint32_t nowMs, int64_t windowS);

// True for a relay WIN replay id: ends in "-final-r" + digits (`2026020481-final-r1`). The first `-final` is not.
bool isWinReplayId(const char *id);

// Some game on the board is live in the director's sense (SPEC 8.1 LIVE): Bills "in", or hockey "in" with detail.
// ATGAME (hockey "in" without detail) is not live. Used to hold back WIN replays while a game is live (8.4).
bool boardHasLiveGame(const KeptBoard &k);
