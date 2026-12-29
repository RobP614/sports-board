#pragma once
// Pure US local time conversion with no libc timezone state, so screen selection can be unit tested with an injected
// "now". The board has one current zone, picked from a fixed table; every zone uses the US daylight rule (second Sunday
// of March 02:00 to first Sunday of November 02:00, local) or has no daylight time.
#include <stddef.h>
#include <stdint.h>

struct LocalTime {
  int year, month, day;   // month 1..12
  int hour, minute, second;
  int wday;               // 0 = Sunday
  bool dst;
};

struct ZoneInfo {
  const char *id;         // IANA name, stored in the settings
  const char *posix;      // the same rule for libc (setenv TZ), used for log lines only
  const char *label;      // for the settings page
  int32_t stdOffsetS;     // standard time minus UTC
  bool dst;
};

const ZoneInfo *zones(size_t &count);   // index 0 is America/New_York, the default
int zoneIndex(const char *id);          // -1 if unknown
// The board's zone. The loop task sets it, the OTA task reads it too: an atomic index into the constant table.
void setBoardZone(int index);           // out of range is ignored
const ZoneInfo &boardZone();

LocalTime toLocal(int64_t epoch);
// Epoch for a wall-clock time in the board's zone. `dayOffset` days are added to the date (may be negative). The hour
// that repeats in the fall reads as its first pass (daylight time).
int64_t localToEpoch(int year, int month, int day, int hour, int minute, int second, int dayOffset = 0);
// 12-hour clock pieces: hour 1..12 and pm flag.
inline int hour12(int hour24) { return hour24 % 12 == 0 ? 12 : hour24 % 12; }
inline bool isPm(int hour24) { return hour24 >= 12; }

// The relay's day and time texts, in the board's zone.
void formatDay(int64_t epoch, char *out, size_t n);      // "SUN 12/6"
void formatTime12(int64_t epoch, char *out, size_t n);   // "8:00 PM"
