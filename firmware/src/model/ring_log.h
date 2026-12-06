#pragma once
// Fixed-size byte ring for the console mirror (web page /log). Offsets are absolute byte counts since boot, so a
// reader that fell more than `cap` bytes behind gets the oldest kept bytes plus a gap flag, never garbage.
// Portable (no Arduino) and NOT thread-safe: the caller locks (console.cpp).
#include <stddef.h>
#include <stdint.h>

class RingLog {
 public:
  explicit RingLog(size_t cap);
  ~RingLog();
  RingLog(const RingLog &) = delete;
  RingLog &operator=(const RingLog &) = delete;

  void write(const char *p, size_t n);
  // Copies up to `max` bytes starting at max(since, head - cap). *gap = bytes before that start were dropped;
  // *next = offset after the last byte copied (head if `since` is in the future). Returns bytes copied.
  size_t read(uint64_t since, char *out, size_t max, uint64_t *next, bool *gap) const;
  uint64_t head() const { return head_; }

 private:
  char *buf_;
  size_t cap_;
  uint64_t head_ = 0;   // total bytes ever written
};
