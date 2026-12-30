#include "astro.h"

#include <math.h>

#include <initializer_list>

namespace {

constexpr double PI_D = 3.14159265358979323846;
constexpr double RAD = PI_D / 180.0;
constexpr double DEG = 180.0 / PI_D;
constexpr double SUN_RISESET_ALT = -0.833;

double jdOf(double epoch) { return epoch / 86400.0 + 2440587.5; }
double norm360(double x) {
  x = fmod(x, 360.0);
  return x < 0 ? x + 360.0 : x;
}
double norm180(double x) {   // [-180, 180)
  x = norm360(x + 180.0);
  return x - 180.0;
}
double sind(double d) { return sin(d * RAD); }
double cosd(double d) { return cos(d * RAD); }

struct SunState {
  double decl;     // deg
  double eotMin;   // equation of time, minutes
  double appLon;   // apparent ecliptic longitude, deg
  double distAu;
};

// NOAA solar calculator equations (Meeus ch. 25, low accuracy, about 0.01 deg).
SunState sunState(double jd) {
  const double T = (jd - 2451545.0) / 36525.0;
  const double L0 = norm360(280.46646 + T * (36000.76983 + T * 0.0003032));
  const double M = 357.52911 + T * (35999.05029 - 0.0001537 * T);
  const double e = 0.016708634 - T * (0.000042037 + 0.0000001267 * T);
  const double C = sind(M) * (1.914602 - T * (0.004817 + 0.000014 * T)) + sind(2 * M) * (0.019993 - 0.000101 * T) +
                   sind(3 * M) * 0.000289;
  const double trueLon = L0 + C;
  const double v = M + C;
  const double R = (1.000001018 * (1 - e * e)) / (1 + e * cosd(v));
  const double omega = 125.04 - 1934.136 * T;
  const double appLon = trueLon - 0.00569 - 0.00478 * sind(omega);
  const double eps0 = 23.0 + (26.0 + (21.448 - T * (46.815 + T * (0.00059 - T * 0.001813))) / 60.0) / 60.0;
  const double eps = eps0 + 0.00256 * cosd(omega);
  SunState s;
  s.decl = asin(sind(eps) * sind(appLon)) * DEG;
  const double y = tan(eps / 2 * RAD) * tan(eps / 2 * RAD);
  s.eotMin = 4.0 * DEG *
             (y * sind(2 * L0) - 2 * e * sind(M) + 4 * e * y * sind(M) * cosd(2 * L0) - 0.5 * y * y * sind(4 * L0) -
              1.25 * e * e * sind(2 * M));
  s.appLon = norm360(appLon);
  s.distAu = R;
  return s;
}

// True solar hour angle, degrees in [-180, 180): 0 at the sun's transit.
double sunHourAngle(double epoch, double lon, double eotMin) {
  double utcMin = fmod(epoch, 86400.0);
  if (utcMin < 0) utcMin += 86400.0;
  utcMin /= 60.0;
  return norm180((utcMin + eotMin + 4.0 * lon) / 4.0 - 180.0);
}

// The time the sun passes the horizon going up (rising) or down on the solar day around `transit`; false when it does
// not (polar day or night).
bool horizonCrossing(double transit, double lat, double lon, bool rising, int64_t &out) {
  double t = transit;
  for (int i = 0; i < 6; i++) {
    const SunState s = sunState(jdOf(t));
    const double c = (sind(SUN_RISESET_ALT) - sind(lat) * sind(s.decl)) / (cosd(lat) * cosd(s.decl));
    if (c > 1 || c < -1) return false;
    const double H = acos(c) * DEG;
    const double target = rising ? -H : H;
    t += norm180(target - sunHourAngle(t, lon, s.eotMin)) * 240.0;
  }
  out = (int64_t)floor(t + 0.5);
  return true;
}

// The moon's ecliptic longitude and latitude of date (degrees) and its distance in Earth radii.
struct MoonPos {
  double lonEcl, latEcl, distEr;
};
MoonPos moonPosition(int64_t epoch) {
  const double d = jdOf((double)epoch) - 2451543.5;   // Schlyter's day number (2000 Jan 0.0 UT)
  const double N = norm360(125.1228 - 0.0529538083 * d);
  const double i = 5.1454;
  const double w = norm360(318.0634 + 0.1643573223 * d);
  const double a = 60.2666;
  const double e = 0.054900;
  const double M = norm360(115.3654 + 13.0649929509 * d);
  double E = M + DEG * e * sind(M) * (1.0 + e * cosd(M));
  for (int k = 0; k < 5; k++) E = E - (E - DEG * e * sind(E) - M) / (1 - e * cosd(E));
  const double xv = a * (cosd(E) - e), yv = a * sqrt(1 - e * e) * sind(E);
  const double v = atan2(yv, xv) * DEG;
  double r = sqrt(xv * xv + yv * yv);
  const double xh = r * (cosd(N) * cosd(v + w) - sind(N) * sind(v + w) * cosd(i));
  const double yh = r * (sind(N) * cosd(v + w) + cosd(N) * sind(v + w) * cosd(i));
  const double zh = r * (sind(v + w) * sind(i));
  double lon = atan2(yh, xh) * DEG;
  double lat = atan2(zh, sqrt(xh * xh + yh * yh)) * DEG;
  // perturbations
  const double Ms = norm360(356.0470 + 0.9856002585 * d);
  const double ws = 282.9404 + 4.70935e-5 * d;
  const double Ls = Ms + ws;
  const double Lm = N + w + M;
  const double Mm = M;
  const double D = Lm - Ls;
  const double F = Lm - N;
  lon += -1.274 * sind(Mm - 2 * D) + 0.658 * sind(2 * D) - 0.186 * sind(Ms) - 0.059 * sind(2 * Mm - 2 * D) -
         0.057 * sind(Mm - 2 * D + Ms) + 0.053 * sind(Mm + 2 * D) + 0.046 * sind(2 * D - Ms) + 0.041 * sind(Mm - Ms) -
         0.035 * sind(D) - 0.031 * sind(Mm + Ms) - 0.015 * sind(2 * F - 2 * D) + 0.011 * sind(Mm - 4 * D);
  lat += -0.173 * sind(F - 2 * D) - 0.055 * sind(Mm - F - 2 * D) - 0.046 * sind(Mm + F - 2 * D) +
         0.033 * sind(F + 2 * D) + 0.017 * sind(2 * Mm + F);
  r += -0.58 * cosd(Mm - 2 * D) - 0.46 * cosd(2 * D);
  return {norm360(lon), lat, r};
}

}  // namespace

SunTimes sunTimes(int64_t dayStart, int64_t dayEnd, double lat, double lon) {
  // the sun's transit nearest the middle of the local day
  double transit = (dayStart + dayEnd) / 2.0;
  for (int i = 0; i < 3; i++) {
    const SunState s = sunState(jdOf(transit));
    transit -= sunHourAngle(transit, lon, s.eotMin) * 240.0;
  }
  SunTimes out;
  for (const bool rising : {true, false}) {
    for (const int off : {0, -1, 1}) {   // that solar day's event, else the one before or after if it falls in this day
      int64_t t = 0;
      if (horizonCrossing(transit + off * 86400.0, lat, lon, rising, t) && t >= dayStart && t < dayEnd) {
        (rising ? out.rise : out.set) = t;
        break;
      }
    }
  }
  return out;
}

MoonPhase moonPhase(int64_t epoch) {
  MoonPhase ph;
  const MoonPos m = moonPosition(epoch);
  const SunState s = sunState(jdOf((double)epoch));
  ph.angle = norm360(m.lonEcl - s.appLon);
  // Meeus 48.2 / 48.3: geocentric elongation psi, phase angle i, k = (1 + cos i) / 2
  const double cpsi = cosd(m.latEcl) * cosd(m.lonEcl - s.appLon);
  const double psi = acos(cpsi < -1 ? -1 : cpsi > 1 ? 1 : cpsi);
  const double Rkm = s.distAu * 149597870.7, Dkm = m.distEr * 6378.14;
  const double iang = atan2(Rkm * sin(psi), Dkm - Rkm * cos(psi));
  ph.illum = (1 + cos(iang)) / 2;
  return ph;
}
