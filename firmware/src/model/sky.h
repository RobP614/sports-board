#pragma once
// The sun and moon card's values for the saved place (model/astro.*), when they are worked out again, and the status
// line. Portable: time is injected. The place and the sunrise and sunset times are never printed: they give it away.
#include <stddef.h>
#include <stdint.h>

#include "localtime.h"
#include "settings.h"

struct SkyView {
  bool have = false;   // may be on the screen: a place, sky.show and a known clock
  char rise[12] = "--", set[12] = "--";   // "7:46 AM" in the board's zone
  uint8_t moonPct = 0;                    // illuminated, 0..100
  bool waxing = true;
};

class SkyKeeper {
 public:
  // The settings as they are now.
  void set(const Place &p, bool show);
  // Up to date for `now` (0 = the clock is not set). The sun is worked out only when the local day, the place or the zone
  // changed, the moon at most once a minute, and neither when there is nothing to show: cheap enough for every frame.
  const SkyView &view(int64_t now);
  uint8_t moonPct(int64_t now);   // the moon alone, for the status line; `now` != 0
  bool hasPlace() const { return place_.zip[0] != 0; }
  bool shown() const { return show_; }
  uint32_t sunRuns() const { return sunRuns_; }   // how often each was worked out (for the tests)
  uint32_t moonRuns() const { return moonRuns_; }

 private:
  void sun(int64_t now);
  void moon(int64_t now);

  Place place_;
  bool show_ = true;
  // Today (0) and tomorrow (1), worked out together: [dayStart_, dayEnd_) is today, set_ today's sunset (0 = none).
  const ZoneInfo *zone_ = nullptr;   // nullptr = nothing worked out
  int64_t dayStart_ = 0, dayEnd_ = 0, set_ = 0;
  char rise_[2][12] = {"--", "--"}, sets_[2][12] = {"--", "--"};
  int64_t moonAt_ = 0;   // 0 = not yet
  SkyView view_;
  uint32_t sunRuns_ = 0, moonRuns_ = 0;
};

// "sky: on moon=62%", or why there is none. For the console: no place, no times.
void skyStatusLine(char *out, size_t n, SkyKeeper &k, int64_t now);
