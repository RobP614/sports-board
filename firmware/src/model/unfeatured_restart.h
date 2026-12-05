#pragma once
// SPEC 8.4 / R6: after an unfeatured team's animation finishes on its own, the director goes back to the featured
// game (Director::restartAtFeatured), but only once the queue is idle: R6's hold first (FG / SAFETY / TAKEAWAY),
// then any waiting event. A TD or goal has no hold, so it restarts as soon as nothing plays or waits.
// Portable: no Arduino headers, no heap; the queue state is passed in.
#include "event_queue.h"

class UnfeaturedRestart {
 public:
  // Call every loop after queue.update(). `end` = queue.lastEnd(); `playing` = queue.active(); `holding` =
  // queue.holdActive(); `queued` = queue.queuedCount(). True = call director.restartAtFeatured() now (it takes
  // effect at the next tick).
  bool update(const EventEnd &end, bool playing, bool holding, int queued) {
    if (end.valid && (!prev_.valid || end.endMs != prev_.endMs || end.team != prev_.team || end.anim != prev_.anim)) {
      if (!end.featured) pending_ = true;
      prev_ = end;
    }
    if (pending_ && !playing && !holding && queued == 0) {
      pending_ = false;
      return true;
    }
    return false;
  }
  // Forget any pending restart; `seen` = the last end already handled (not a new one).
  void reset(const EventEnd &seen = EventEnd()) {
    prev_ = seen;
    pending_ = false;
  }
  bool pending() const { return pending_; }

 private:
  EventEnd prev_;
  bool pending_ = false;
};
