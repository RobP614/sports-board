#pragma once
// Night dimming (SPEC section 7). Portable: no Arduino headers, no clock reads.
#include <stdint.h>

#include "localtime.h"
#include "settings.h"

// Percent of BRIGHTNESS_CAP to a panel value: round(cap * pct / 100), pct clamped to 10..100 first.
uint8_t pctToLevel(int pct);

// Brightness target for a local wall-clock time (SPEC 8.7): the day level from dayStart up to nightStart (wrapping
// midnight; equal times mean day always), else the night level. With stayBright on, the day level always while
// `liveEarly` (PhaseTracker::liveEarly: some LIVE game that started before 21:30, or whose start is unknown).
uint8_t brightnessFor(const Settings &s, const LocalTime &t, bool liveEarly);
// Same from an epoch, in the board's zone; epoch 0 (clock not known yet) gives the day level.
uint8_t brightnessForEpoch(const Settings &s, int64_t epoch, bool liveEarly);

// Linear fade between targets over BRIGHTNESS_FADE_MS. Call update() every loop with the current target.
class BrightnessFader {
 public:
  void begin(uint8_t value) { jumpTo(value); }
  void jumpTo(uint8_t value);   // no fade (boot, or something else set the panel brightness)
  uint8_t update(uint8_t target, uint32_t nowMs);
  uint8_t value() const { return cur_; }
  bool fading() const { return cur_ != to_; }

 private:
  uint8_t cur_ = 0, from_ = 0, to_ = 0;
  uint32_t startMs_ = 0;
};

// A brightness slider being dragged on the settings page: the panel shows that level for PREVIEW_MS after the last
// call, then the schedule takes over again.
class BrightnessPreview {
 public:
  static constexpr uint32_t PREVIEW_MS = 5000;
  void set(int pct, uint32_t nowMs);
  bool active(uint32_t nowMs, uint8_t &level) const;   // true: show `level`; false: `level` untouched

 private:
  mutable bool on_ = false;   // cleared once over, so millis() coming round again does not revive it
  uint8_t level_ = 0;
  uint32_t setMs_ = 0;
};
