#pragma once
// Inferred Amerks power play (SPEC 5.2). HockeyTech's gc-clock has no live power play, only running counts (relay
// `ppc`: PP opportunities and PP goals per side). A rise in one side's opportunities starts a power play for that side;
// it ends at the first of: that side's PP goal (a shorthanded goal does not end it), the other side's next opportunity,
// AHL_PP_GAME_S of game clock since the trigger sample's (stale, so a safe lower bound) clock, a period change,
// AHL_PP_WALL_MS of wall time since the trigger, or the game leaving live play (break, final, SO, `ppc` null).
// No time is shown, so majors and stacked minors clear at 2:00 like any minor. Pure and portable: no Arduino headers.
#include <stdint.h>

#include "hockey_state.h"

class AhlPpTracker {
 public:
  // One sample (call every loop with the Amerks block; repeats of the same data are no-ops). Returns the power play now:
  // None, Us (POWER PLAY) or Opp (PEN KILL). The first sample, a new game (opponent or home/away change), a period
  // change and `ppc` coming back after null only set the baseline silently: a baseline never starts a power play.
  // A decrease in any count (a scorer correction) re-baselines, ending a power play whose own opportunity count fell.
  // Both sides' opportunities rising in one sample is coincidental (or even strength): no power play.
  PpSide step(const HockeyState &s, uint32_t nowMs);
  PpSide side() const { return side_; }

 private:
  void baseline(const HockeyState &s);
  void reset();

  bool have_ = false;     // baseline below is valid
  char abbr_[6] = "";     // the game: opponent + home/away (the block has no game id; a new game also passes pre / post)
  bool home_ = false;
  char per_[6] = "";
  int us_ = 0, opp_ = 0, usG_ = 0, oppG_ = 0;
  PpSide side_ = PpSide::None;
  uint32_t startMs_ = 0;  // wall time of the trigger sample
  int startClockS_ = -1;  // that sample's game clock (seconds left in the period), -1 when unknown
};
