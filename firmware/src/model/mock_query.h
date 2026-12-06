#pragma once
// Serial `m` argument parser (pure, no Arduino deps, native-testable).
//   "td"                      -> "bills=td&sabres=none&roc=none"   (a bare name is a Bills case)
//   "roc=live_away sabres=live" -> "bills=none&sabres=live&roc=live_away"
// Tokens are space separated `bills=<case>`, `sabres=<case>` or `roc=<case>` (or one bare Bills case); a team given twice
// takes the last value. Case names are lowercase letters, digits, - and _, 1..32 chars.
#include <stddef.h>

bool mockCaseNameValid(const char *name);
// Writes the relay query (without "?mock=1&") to buf. Returns false (buf empty) for an empty argument, an unknown team,
// an invalid case name, a bare name mixed with other tokens, or a buffer that is too small.
bool mockQueryParse(const char *args, char *buf, size_t n);
// True once a test screen started at `sinceMs` has run `timeoutMs` by `nowMs` (millis(); safe across the wrap).
#include <stdint.h>
inline bool testScreenExpired(uint32_t sinceMs, uint32_t nowMs, uint32_t timeoutMs) {
  return (uint32_t)(nowMs - sinceMs) >= timeoutMs;
}
