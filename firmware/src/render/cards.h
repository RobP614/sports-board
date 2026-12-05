#pragma once
// Card renderer (SPEC 5.2-5.5, 8.3): draws the Card the director picked using only the existing screen functions.
// Portable C++: no Arduino headers, time injected, no heap. System screens (portal, safe mode, offline, splash)
// are not cards: the main loop draws those itself.
#include <stdint.h>

#include "../model/director.h"
#include "../model/event_queue.h"
#include "../model/phase.h"
#include "frame.h"

// Two short-lived hockey status-line facts, tracked per team from the kept data and the last finished animation.
//  - oppGoal: the opponent's score rose in the same game (same oppAbbr, still "in", not a shootout) since the
//    previous update. Shows for HK_OPP_GOAL_MS. The first observation of a game never counts.
//  - scorer: for HK_SCORER_WINDOW_MS after a GOAL animation of that team ended (EventEnd).
// Bills has neither (always false).
class AltTracker {
 public:
  // Call every loop after the merge and the event queue update.
  void update(const KeptBoard &k, const EventEnd &e, uint32_t nowMs);
  bool oppGoal(Team t, uint32_t nowMs) const;
  bool scorer(Team t, uint32_t nowMs) const;

 private:
  struct Track {
    bool seen = false;       // an "in" block was observed (prevAbbr / prevOpp are valid)
    char prevAbbr[6] = "";
    int prevOpp = 0;
    bool goalOn = false;     // an opponent goal is being shown
    uint32_t goalStartMs = 0;
    bool scorerOn = false;
    uint32_t scorerEndMs = 0;   // endMs of the GOAL animation that opened the window
  };
  Track t_[3];
};

// Draws card `c`. `now` = epoch seconds (0 = unknown), `ms` = global millis: every alternation phase uses `ms`
// (never the card's own start time), so a held card that restarts every second keeps alternating.
void renderCard(Frame &f, const Card &c, const KeptBoard &k, const PhaseTracker &p, const AltTracker &alt, int64_t now,
                uint32_t ms);
