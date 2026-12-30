#pragma once
// Sunrise, sunset and the moon's phase, worked out on the board. Portable, no libraries. Ported from the sister project.
//
//   sun    NOAA solar calculator equations (Meeus, Astronomical Algorithms ch. 25, low precision): declination and
//          equation of time, iterated to the crossing of -0.833 deg (refraction + semi-diameter).
//   moon   Paul Schlyter's "How to compute planetary positions" lunar theory (main perturbations, about 2 arcmin),
//          illuminated fraction from the elongation (Meeus ch. 48).
//
// Longitudes are degrees EAST (west negative), latitudes degrees north. Times are UTC epoch seconds. Tested in
// test/test_native/test_sky.cpp against U.S. Naval Observatory tables (test/gen/astro_cases.h).
//
// The chip has no double-precision FPU, so these run in software: call them when something changed, not per frame.
// sunTimes evaluates the sun's position 15 times (a few more where an event falls outside the middle day), moonPhase
// once (and the moon's position once).
#include <stdint.h>

struct SunTimes {
  int64_t rise = 0, set = 0;   // 0 = no such event in that local day
};
// Sunrise and sunset on the local day [dayStart, dayEnd) (epochs of local midnight and of the next one, so days of 23 and
// 25 h work). The day's zone may be far from the place: the sun can then rise before midnight or set after it, and the
// event of the solar day before or after is the one inside this day.
SunTimes sunTimes(int64_t dayStart, int64_t dayEnd, double lat, double lon);

struct MoonPhase {
  double angle;   // elongation east of the sun, 0..360: 0 new, 90 first quarter, 180 full, 270 last quarter
  double illum;   // illuminated fraction 0..1
  bool waxing() const { return angle < 180.0; }
};
MoonPhase moonPhase(int64_t epoch);
