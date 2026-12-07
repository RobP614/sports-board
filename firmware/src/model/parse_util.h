#pragma once
// Small helpers shared by the relay block parsers (header-only, internal to src/model).
#include <ArduinoJson.h>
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

// Optional "endTs" (SPEC 7.1): a positive integer epoch; missing, null, wrongly typed or <= 0 gives 0 (not sent).
static inline int64_t readEndTs(JsonVariantConst v) {
  if (!v.is<int64_t>()) return 0;
  const int64_t t = v.as<int64_t>();
  return t > 0 ? t : 0;
}
