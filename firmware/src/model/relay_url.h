#pragma once
// Relay URL builders for GET /v2/board (pure and String-free, so they are native-testable). Output is always
// NUL-terminated and truncated to n (n == 0 writes nothing).
#include <stddef.h>

#include "team_map.h"

// Room for a mock request with six teams and the longest case names, after a base of up to 100 characters.
constexpr size_t BOARD_URL_MAX = 400;

// base + "/v2/local?lat=40.71&lon=-74.01"; lat / lon in hundredths of a degree.
void localUrl(char *buf, size_t n, const char *base, int lat, int lon);
// base + "/v2/alerts?lat=40.71&lon=-74.01", the same way.
void alertsUrl(char *buf, size_t n, const char *base, int lat, int lon);
// base + "/v2/board?teams=nhl.chi,nfl.buf" (an empty list: "...?teams=").
void boardUrl(char *buf, size_t n, const char *base, const TeamList &teams);
// base + a mock request with the case "list", which does not exist: the relay answers 400 with the valid case names.
void boardListUrl(char *buf, size_t n, const char *base);
// base + "/v2/board?mock=1&" + query (query from mockQueryParse, e.g. "teams=nfl.buf&cases=td").
void boardMockUrl(char *buf, size_t n, const char *base, const char *query);
