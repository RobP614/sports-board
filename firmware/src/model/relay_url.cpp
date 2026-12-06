#include "relay_url.h"

#include <stdio.h>

void boardUrl(char *buf, size_t n, const char *base, const char *mockName) {
  if (!buf || n == 0) return;
  if (mockName && *mockName) snprintf(buf, n, "%s/board?mock=1&bills=%s", base ? base : "", mockName);
  else snprintf(buf, n, "%s/board", base ? base : "");
}

void boardListUrl(char *buf, size_t n, const char *base) { boardUrl(buf, n, base, "list"); }

void boardMockUrl(char *buf, size_t n, const char *base, const char *query) {
  if (!buf || n == 0) return;
  snprintf(buf, n, "%s/board?mock=1&%s", base ? base : "", query ? query : "");
}
