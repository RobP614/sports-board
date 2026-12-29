#include "localtime.h"

#include <stdio.h>
#include <string.h>

#include <atomic>

static const ZoneInfo ZONES[] = {
    {"America/New_York", "EST5EDT,M3.2.0,M11.1.0", "Eastern", -5 * 3600, true},
    {"America/Chicago", "CST6CDT,M3.2.0,M11.1.0", "Central", -6 * 3600, true},
    {"America/Denver", "MST7MDT,M3.2.0,M11.1.0", "Mountain", -7 * 3600, true},
    {"America/Phoenix", "MST7", "Arizona", -7 * 3600, false},
    {"America/Los_Angeles", "PST8PDT,M3.2.0,M11.1.0", "Pacific", -8 * 3600, true},
    {"America/Anchorage", "AKST9AKDT,M3.2.0,M11.1.0", "Alaska", -9 * 3600, true},
    {"Pacific/Honolulu", "HST10", "Hawaii", -10 * 3600, false},
};
static constexpr int ZONE_COUNT = (int)(sizeof ZONES / sizeof ZONES[0]);
static std::atomic<uint8_t> current{0};

const ZoneInfo *zones(size_t &count) {
  count = (size_t)ZONE_COUNT;
  return ZONES;
}

int zoneIndex(const char *id) {
  if (!id) return -1;
  for (int i = 0; i < ZONE_COUNT; i++)
    if (!strcmp(ZONES[i].id, id)) return i;
  return -1;
}

void setBoardZone(int index) {
  if (index >= 0 && index < ZONE_COUNT) current.store((uint8_t)index);
}

const ZoneInfo &boardZone() { return ZONES[current.load()]; }

// Howard Hinnant's civil-date algorithms.
static int64_t daysFromCivil(int64_t y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

static void civilFromDays(int64_t z, int &y, int &m, int &d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const int64_t doe = z - era * 146097;
  const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t yy = yoe + era * 400;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int64_t mp = (5 * doy + 2) / 153;
  d = (int)(doy - (153 * mp + 2) / 5 + 1);
  m = (int)(mp < 10 ? mp + 3 : mp - 9);
  y = (int)(yy + (m <= 2));
}

static int weekdayOfDays(int64_t days) {
  int w = (int)((days + 4) % 7);   // 1970-01-01 was a Thursday
  return w < 0 ? w + 7 : w;
}

// Day-of-month of the n-th (1-based) Sunday of a month.
static int nthSunday(int year, int month, int n) {
  const int w1 = weekdayOfDays(daysFromCivil(year, month, 1));
  const int firstSunday = 1 + (7 - w1) % 7;
  return firstSunday + 7 * (n - 1);
}

// Daylight time from 02:00 standard on the second Sunday of March to 02:00 daylight on the first Sunday of November.
static bool dstAtUtc(const ZoneInfo &z, int64_t epoch) {
  if (!z.dst) return false;
  int y, m, d;
  civilFromDays(epoch >= 0 ? epoch / 86400 : (epoch - 86399) / 86400, y, m, d);
  const int64_t start = daysFromCivil(y, 3, nthSunday(y, 3, 2)) * 86400 + 2 * 3600 - z.stdOffsetS;
  const int64_t end = daysFromCivil(y, 11, nthSunday(y, 11, 1)) * 86400 + 1 * 3600 - z.stdOffsetS;
  return epoch >= start && epoch < end;
}

LocalTime toLocal(int64_t epoch) {
  const ZoneInfo &z = boardZone();   // read once: another task may be changing it
  LocalTime t;
  t.dst = dstAtUtc(z, epoch);
  const int64_t local = epoch + z.stdOffsetS + (t.dst ? 3600 : 0);
  int64_t days = local >= 0 ? local / 86400 : (local - 86399) / 86400;
  int64_t sod = local - days * 86400;
  civilFromDays(days, t.year, t.month, t.day);
  t.hour = (int)(sod / 3600);
  t.minute = (int)(sod % 3600 / 60);
  t.second = (int)(sod % 60);
  t.wday = weekdayOfDays(days);
  return t;
}

int64_t localToEpoch(int year, int month, int day, int hour, int minute, int second, int dayOffset) {
  const ZoneInfo &z = boardZone();
  const int64_t local = (daysFromCivil(year, month, day) + dayOffset) * 86400 + hour * 3600 + minute * 60 + second;
  // If the wall time read as daylight time lands inside daylight time it was that, otherwise standard time.
  const int64_t std = local - z.stdOffsetS, dst = std - 3600;
  return dstAtUtc(z, dst) ? dst : std;
}

void formatDay(int64_t epoch, char *out, size_t n) {
  static const char *const DAYS[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  const LocalTime t = toLocal(epoch);
  snprintf(out, n, "%s %d/%d", DAYS[t.wday], t.month, t.day);
}

void formatTime12(int64_t epoch, char *out, size_t n) {
  const LocalTime t = toLocal(epoch);
  snprintf(out, n, "%d:%02d %s", hour12(t.hour), t.minute, isPm(t.hour) ? "PM" : "AM");
}
