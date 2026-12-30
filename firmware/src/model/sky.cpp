#include "sky.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "astro.h"

namespace {

// The time to the nearest minute, as sunrise tables give it; "--" for no event.
void eventTime(int64_t t, char *out, size_t n) {
  if (t) formatTime12(t + 30, out, n);
  else snprintf(out, n, "--");
}

}  // namespace

void SkyKeeper::set(const Place &p, bool show) {
  if (strcmp(p.zip, place_.zip) != 0 || p.lat != place_.lat || p.lon != place_.lon) zone_ = nullptr;
  place_ = p;
  show_ = show;
}

// Today and tomorrow from local midnight to local midnight, so the change at sunset needs no more work.
void SkyKeeper::sun(int64_t now) {
  zone_ = &boardZone();
  const LocalTime t = toLocal(now);
  int64_t edge[3];
  for (int i = 0; i < 3; i++) edge[i] = localToEpoch(t.year, t.month, t.day, 0, 0, 0, i);
  dayStart_ = edge[0];
  dayEnd_ = edge[1];
  for (int i = 0; i < 2; i++) {
    const SunTimes s = sunTimes(edge[i], edge[i + 1], place_.lat / 100.0, place_.lon / 100.0);
    eventTime(s.rise, rise_[i], sizeof rise_[i]);
    eventTime(s.set, sets_[i], sizeof sets_[i]);
    if (i == 0) set_ = s.set;
  }
  sunRuns_++;
}

const SkyView &SkyKeeper::view(int64_t now) {
  view_.have = hasPlace() && show_ && now != 0;
  if (!view_.have) return view_;
  if (zone_ != &boardZone() || now < dayStart_ || now >= dayEnd_) sun(now);
  const int day = set_ && now > set_ ? 1 : 0;   // after today's sunset: tomorrow's times
  memcpy(view_.rise, rise_[day], sizeof view_.rise);
  memcpy(view_.set, sets_[day], sizeof view_.set);
  moon(now);
  return view_;
}

void SkyKeeper::moon(int64_t now) {
  if (!moonAt_ || now < moonAt_ || now - moonAt_ >= 60) {
    const MoonPhase m = moonPhase(now);
    view_.moonPct = (uint8_t)lround(m.illum * 100);
    view_.waxing = m.waxing();
    moonAt_ = now;
    moonRuns_++;
  }
}

uint8_t SkyKeeper::moonPct(int64_t now) {
  moon(now);
  return view_.moonPct;
}

void skyStatusLine(char *out, size_t n, SkyKeeper &k, int64_t now) {
  if (!k.hasPlace()) snprintf(out, n, "sky: none (no ZIP code saved)");
  else if (!k.shown()) snprintf(out, n, "sky: none (switched off)");
  else if (now == 0) snprintf(out, n, "sky: none (the clock is not set)");
  else snprintf(out, n, "sky: on moon=%u%%", (unsigned)k.moonPct(now));
}
