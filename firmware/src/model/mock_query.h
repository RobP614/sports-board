#pragma once
// Serial `m` argument parser (pure, no Arduino deps, native-testable).
//   "nhl.chi=live ahl.roc=int_away" -> "teams=nhl.chi,ahl.roc&cases=live,int_away"
//   "td"                            -> "teams=nfl.buf&cases=td"   (a bare name is a Bills case)
// Tokens are space separated `<team id>=<case>`: up to MAX_TEAMS teams, shown in this order; a team given twice takes the
// last value. Case names are lowercase letters, digits, - and _, 1..32 chars; the relay knows which exist.
#include <stddef.h>

bool mockCaseNameValid(const char *name);
// Writes the relay query (without "?mock=1&") to buf. Returns false (buf empty) for an empty argument, an unknown team,
// too many teams, an invalid case name, a bare name mixed with other tokens, or a buffer that is too small.
bool mockQueryParse(const char *args, char *buf, size_t n);
// True once a test screen started at `sinceMs` has run `timeoutMs` by `nowMs` (millis(); safe across the wrap).
#include <stdint.h>
inline bool testScreenExpired(uint32_t sinceMs, uint32_t nowMs, uint32_t timeoutMs) {
  return (uint32_t)(nowMs - sinceMs) >= timeoutMs;
}
