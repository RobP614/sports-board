#include "ahl_pp.h"

#include <stdio.h>
#include <string.h>

#include "config.h"

namespace {

// "m:ss" (time left in the period) -> seconds; -1 when empty or unparseable.
int clockSeconds(const char *c) {
  int m = 0, sec = 0;
  char tail = 0;
  if (!c || !c[0] || sscanf(c, "%d:%2d%c", &m, &sec, &tail) != 2 || m < 0 || sec < 0 || sec > 59) return -1;
  return m * 60 + sec;
}

// Live play with counts: the only state in which an inferred power play exists.
bool livePlay(const HockeyState &s) {
  return s.valid && s.state == GameState::In && s.detail && !s.brk && s.ppcKnown && s.per[0] && strcmp(s.per, "SO");
}

}  // namespace

void AhlPpTracker::reset() {
  have_ = false;
  side_ = PpSide::None;
}

void AhlPpTracker::baseline(const HockeyState &s) {
  have_ = true;
  snprintf(abbr_, sizeof abbr_, "%s", s.oppAbbr);
  home_ = s.home;
  snprintf(per_, sizeof per_, "%s", s.per);
  us_ = s.ppcUs;
  opp_ = s.ppcOpp;
  usG_ = s.ppcUsGoals;
  oppG_ = s.ppcOppGoals;
}

PpSide AhlPpTracker::step(const HockeyState &s, uint32_t nowMs) {
  if (!livePlay(s)) {   // (f) break, final, shootout or no counts: over, and the next live sample is a fresh baseline
    reset();
    return side_;
  }
  if (!have_ || strcmp(abbr_, s.oppAbbr) || home_ != s.home || strcmp(per_, s.per)) {   // first sample, new game, (d)
    side_ = PpSide::None;
    baseline(s);
    return side_;
  }
  const int dUs = s.ppcUs - us_, dOpp = s.ppcOpp - opp_, dUsG = s.ppcUsGoals - usG_, dOppG = s.ppcOppGoals - oppG_;
  if (dUs < 0 || dOpp < 0 || dUsG < 0 || dOppG < 0) {   // a scorer correction: ignore it, re-baseline
    if ((side_ == PpSide::Us && dUs < 0) || (side_ == PpSide::Opp && dOpp < 0)) side_ = PpSide::None;
    baseline(s);
    return side_;
  }
  const int clockS = clockSeconds(s.clock);
  if (side_ != PpSide::None) {
    const bool us = side_ == PpSide::Us;
    const int dMine = us ? dUs : dOpp, dOther = us ? dOpp : dUs, dMyGoals = us ? dUsG : dOppG;
    if (dOther > 0 || dMyGoals > 0) {   // (b) the other side's opportunity, (a) the PP team's PP goal
      side_ = PpSide::None;
    } else if (dMine > 0) {             // another opportunity for the same side: its own 2:00 from this sample
      startMs_ = nowMs;
      startClockS_ = clockS;
    } else if ((uint32_t)(nowMs - startMs_) >= AHL_PP_WALL_MS ||                                    // (e)
               (startClockS_ >= 0 && clockS >= 0 && startClockS_ - clockS >= AHL_PP_GAME_S)) {   // (c)
      side_ = PpSide::None;
    }
  } else if (dUs > 0 && dOpp > 0) {
    // Both sides in one sample: coincidental minors or even strength.
  } else if ((dUs > 0 && dUsG == 0) || (dOpp > 0 && dOppG == 0)) {
    // One side's opportunity (a PP goal in the same sample means it is already over): the trigger sample.
    side_ = dUs > 0 ? PpSide::Us : PpSide::Opp;
    startMs_ = nowMs;
    startClockS_ = clockS;
  }
  baseline(s);
  return side_;
}
