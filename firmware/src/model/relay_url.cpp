#include "relay_url.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// base + path + "?lat=40.71&lon=-74.01"
static void placeUrl(char *buf, size_t n, const char *base, const char *path, int lat, int lon) {
  if (!buf || n == 0) return;
  snprintf(buf, n, "%s%s?lat=%s%d.%02d&lon=%s%d.%02d", base ? base : "", path, lat < 0 ? "-" : "", abs(lat) / 100,
           abs(lat) % 100, lon < 0 ? "-" : "", abs(lon) / 100, abs(lon) % 100);
}

void localUrl(char *buf, size_t n, const char *base, int lat, int lon) { placeUrl(buf, n, base, "/v2/local", lat, lon); }

void alertsUrl(char *buf, size_t n, const char *base, int lat, int lon) {
  placeUrl(buf, n, base, "/v2/alerts", lat, lon);
}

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
