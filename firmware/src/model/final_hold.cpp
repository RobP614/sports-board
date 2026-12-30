#include "final_hold.h"

#include <string.h>

#include "config.h"
#include "due.h"

int64_t finalHoldS(bool win) { return win ? FINAL_HOLD_WIN_S : FINAL_HOLD_LOSS_S; }

uint32_t finalWindowLeftMs(int64_t endTs, int64_t now, uint32_t seenAtMs, uint32_t nowMs, int64_t windowS) {
  if (windowS <= 0) return 0;
  if (endTs > 0 && now > 0) {
    const int64_t end = endTs < now ? endTs : now;
    const int64_t left = end + windowS - now;
    return left > 0 ? (uint32_t)(left * 1000) : 0;
  }
  if (seenAtMs == 0) return 0;
  const uint32_t windowMs = (uint32_t)(windowS * 1000);
  const uint32_t age = elapsedMs(nowMs, seenAtMs);
  return age < windowMs ? windowMs - age : 0;
}

bool isWinReplayId(const char *id) {
  if (!id) return false;
  static const char kTag[] = "-final-r";
  const char *p = strstr(id, kTag);
  if (!p) return false;
  const char *digits = p + sizeof kTag - 1;
  if (!*digits) return false;
  for (const char *c = digits; *c; c++)
    if (*c < '0' || *c > '9') return false;
  return true;
}

bool boardHasLiveGame(const KeptBoard &k) {
  for (int i = 0; i < k.b.n; i++)
    if (k.b.blocks[i].live()) return true;
  return false;
}
