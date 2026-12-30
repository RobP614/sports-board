#pragma once
// millis() arithmetic for a board that runs for months. millis() passes 2^31 after 24.9 days and starts again at 0 after
// 49.7. Two mistakes to keep out: comparing a point in time as a signed difference (a deadline of 0 meaning "now" is in the
// future for the 25 days after 2^31), and trusting the age of a stamp nobody has looked at for 49 days. Portable, header-only.
#include <stdint.h>

// Milliseconds since `sinceMs`. A stamp up to a minute ahead of `nowMs` (another task took it just after `nowMs` was read)
// counts as just now, not as 49 days old.
inline uint32_t elapsedMs(uint32_t nowMs, uint32_t sinceMs) {
  const uint32_t d = nowMs - sinceMs;
  return d > UINT32_MAX - 60000 ? 0 : d;
}

// True when `sinceMs` is more than `ms` ago, and then holds it there, so that it cannot come round and look new again.
// For a condition that is checked all the time and only ends with a new stamp.
inline bool olderThan(uint32_t &sinceMs, uint32_t nowMs, uint32_t ms) {
  if (elapsedMs(nowMs, sinceMs) <= ms) return false;
  sinceMs = nowMs - ms - 1;
  return true;
}

// Something to do later, once: now() or after(), then due() until the next after(). Due at once when new.
class Due {
 public:
  void now() { waiting_ = false; }
  void after(uint32_t nowMs, uint32_t ms) {
    waiting_ = true;
    start_ = nowMs;
    wait_ = ms;
  }
  bool due(uint32_t nowMs) {   // stays true, however long nobody acts on it
    if (waiting_ && elapsedMs(nowMs, start_) >= wait_) waiting_ = false;
    return !waiting_;
  }
  uint32_t leftMs(uint32_t nowMs) const {   // 0 = due
    const uint32_t gone = elapsedMs(nowMs, start_);
    return waiting_ && gone < wait_ ? wait_ - gone : 0;
  }

 private:
  bool waiting_ = false;
  uint32_t start_ = 0, wait_ = 0;
};
