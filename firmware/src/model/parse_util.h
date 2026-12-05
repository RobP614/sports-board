#pragma once
// Small helpers shared by the relay block parsers (header-only, internal to src/model).
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// Copies src into dst (size bytes, always NUL-terminated); a null src gives "".
static inline void copyStr(char *dst, size_t size, const char *src) {
  if (!src) src = "";
  size_t n = strlen(src);
  if (n >= size) n = size - 1;
  memcpy(dst, src, n);
  dst[n] = 0;
}

// "RRGGBB" or "#RRGGBB" -> 0xRRGGBB; anything else gives def.
static inline uint32_t parseHex(const char *s, uint32_t def) {
  if (!s) return def;
  if (*s == '#') s++;
  if (strlen(s) != 6) return def;
  char *end = nullptr;
  unsigned long v = strtoul(s, &end, 16);
  if (!end || *end) return def;
  return (uint32_t)v;
}
