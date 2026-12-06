#include "model/ring_log.h"

#include <string.h>

RingLog::RingLog(size_t cap) : buf_(new char[cap ? cap : 1]), cap_(cap ? cap : 1) {}

RingLog::~RingLog() { delete[] buf_; }

void RingLog::write(const char *p, size_t n) {
  if (!p || !n) return;
  head_ += n;
  if (n > cap_) {   // only the newest cap_ bytes survive
    p += n - cap_;
    n = cap_;
  }
  const size_t pos = (size_t)((head_ - n) % cap_);
  const size_t first = n < cap_ - pos ? n : cap_ - pos;
  memcpy(buf_ + pos, p, first);
  if (n > first) memcpy(buf_, p + first, n - first);
}

size_t RingLog::read(uint64_t since, char *out, size_t max, uint64_t *next, bool *gap) const {
  const uint64_t oldest = head_ > cap_ ? head_ - cap_ : 0;
  const bool dropped = since < oldest;
  uint64_t start = dropped ? oldest : since;
  if (start > head_) start = head_;   // reader from the future (e.g. the board rebooted): resync at head
  const uint64_t avail = head_ - start;
  size_t n = avail < (uint64_t)max ? (size_t)avail : max;
  if (out && n) {
    const size_t pos = (size_t)(start % cap_);
    const size_t first = n < cap_ - pos ? n : cap_ - pos;
    memcpy(out, buf_ + pos, first);
    if (n > first) memcpy(out + first, buf_, n - first);
  } else if (!out) {
    n = 0;
  }
  if (next) *next = start + n;
  if (gap) *gap = dropped;
  return n;
}
