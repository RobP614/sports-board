#pragma once
// Relay URL builders for GET /board (pure and String-free, so they are native-testable).
#include <stddef.h>

// base + "/board", or base + "/board?mock=1&bills=" + mockName when mockName is non-null and non-empty.
// Output is always NUL-terminated and truncated to n (n == 0 writes nothing).
void boardUrl(char *buf, size_t n, const char *base, const char *mockName);
// base + "/board?mock=1&bills=list": the relay answers 400 with the valid mock case names.
void boardListUrl(char *buf, size_t n, const char *base);
// base + "/board?mock=1&" + query (query from mockQueryParse, e.g. "bills=td&sabres=none&roc=none").
void boardMockUrl(char *buf, size_t n, const char *base, const char *query);
