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
  void cancel() { on_ = false; }   // "Use this now" was tapped: its level shows at once
  bool active(uint32_t nowMs, uint8_t &level) const;   // true: show `level`; false: `level` untouched

 private:
  mutable bool on_ = false;   // cleared once over, so millis() coming round again does not revive it
  uint8_t level_ = 0;
  uint32_t setMs_ = 0;
};

// "Use this now" on the settings page: the day or the night level until the other one's start time next comes round (a
// night hold ends at the next dayStart, a day hold at the next nightStart, board zone, strictly after it was set). The
// end is worked out from the current settings each time. It holds a mode, not a number, so a changed percentage shows
// at once. Kept in RAM only: after a restart the board is back on the schedule. `now` is always the real clock.
enum class HoldMode : uint8_t { None, Day, Night };

class BrightnessHold {
 public:
  bool start(HoldMode mode, int64_t now);   // None cancels. false (nothing changes): clock not known yet (now <= 0)
  void cancel() { mode_ = HoldMode::None; }
  // What is held at `now`. A hold that has ended is dropped for good.
  HoldMode mode(const Settings &s, int64_t now) const;
  int64_t until(const Settings &s, int64_t now) const;   // when the hold in place at `now` ends; 0 = not held

 private:
  mutable HoldMode mode_ = HoldMode::None;
  int64_t setAt_ = 0;
};

// Which level is in use and why. Game: day level only because of stayBright while the schedule says night. Manual:
// calibration, a test screen or + / - (only main.cpp knows about those).
enum class BrightnessWhy : uint8_t { Schedule, Game, Hold, Manual };
const char *brightnessWhyName(BrightnessWhy why);   // "schedule" | "game" | "hold" | "manual"

struct BrightnessNow {
  bool night = false;
  BrightnessWhy why = BrightnessWhy::Schedule;
  uint8_t pct = 90;    // percent of BRIGHTNESS_CAP
  int64_t until = 0;   // end of the hold in place, 0 = none
};

// The hold if there is one, else the schedule at `epoch` (brightnessForEpoch). `epoch` may be scene or mock time,
// `realNow` is the clock the hold runs on. `hold` nullptr: holds do not count (safe mode).
BrightnessNow brightnessNow(const Settings &s, int64_t epoch, bool liveEarly, const BrightnessHold *hold,
                            int64_t realNow);
