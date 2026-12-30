#include "relay_url.h"

#include <stdio.h>
#include <string.h>

void boardUrl(char *buf, size_t n, const char *base, const TeamList &teams) {
  if (!buf || n == 0) return;
  snprintf(buf, n, "%s/v2/board?teams=", base ? base : "");
  for (int i = 0; i < teams.n; i++) {
    const size_t len = strlen(buf);
    snprintf(buf + len, n - len, "%s%s", i ? "," : "", catalog(teams.t[i]).id);
  }
}

void boardListUrl(char *buf, size_t n, const char *base) { boardMockUrl(buf, n, base, "teams=nfl.buf&cases=list"); }

void boardMockUrl(char *buf, size_t n, const char *base, const char *query) {
  if (!buf || n == 0) return;
  snprintf(buf, n, "%s/v2/board?mock=1&%s", base ? base : "", query ? query : "");
}
