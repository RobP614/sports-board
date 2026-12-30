// Host tests: sun and moon. The math (model/astro.*) against U.S. Naval Observatory tables, what the board keeps and
// when it works it out again (model/sky.*), the switch (model/settings.*), the idle card (model/director.*) and its pixels
// (render/cards.*). Registered from test_main.cpp.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unity.h>

#include <string>

#include "../gen/astro_cases.h"
#include "../gen/expected_frames.h"
#include "config.h"
#include "model/astro.h"
#include "model/director.h"
#include "model/localtime.h"
#include "model/settings.h"
#include "model/sky.h"
#include "render/cards.h"

namespace {

int64_t utc(int year, int month, int day, int hour = 0, int minute = 0) {
  struct tm t = {};
  t.tm_year = year - 1900;
  t.tm_mon = month - 1;
  t.tm_mday = day;
  t.tm_hour = hour;
  t.tm_min = minute;
  return (int64_t)timegm(&t);
}

// The board's zone for one test; back to the default afterwards, also when an assert leaves early.
struct Zone {
  explicit Zone(const char *id) { setBoardZone(zoneIndex(id)); }
  ~Zone() { setBoardZone(0); }
};

// ------------------------------------------------------------------ the math
void checkSunEvent(const char *what, const SunCase &c, int wantMin, int64_t got, int64_t day) {
  char msg[160];
  snprintf(msg, sizeof msg, "%s %s %04d-%02d-%02d: USNO %d min, got %lld s after local midnight", what, c.place, c.year,
           c.month, c.day, wantMin, got ? (long long)(got - day) : -1LL);
  if (wantMin < 0) {
    TEST_ASSERT_TRUE_MESSAGE(got == 0, msg);   // no event (or continuous) that day
    return;
  }
  TEST_ASSERT_TRUE_MESSAGE(got != 0, msg);
  const int64_t err = (got - day) - (int64_t)wantMin * 60;
  TEST_ASSERT_TRUE_MESSAGE(err >= -90 && err <= 90, msg);
}

void test_sky_sun_times_match_usno() {
  int n = 0;
  for (const SunCase &c : SUN_CASES) {
    const int64_t d = utc(c.year, c.month, c.day) - c.tzHours * 3600;
    const SunTimes s = sunTimes(d, d + 86400, c.lat, c.lon);
    checkSunEvent("sunrise", c, c.rise, s.rise, d);
    checkSunEvent("sunset", c, c.set, s.set, d);
    n++;
  }
  TEST_ASSERT_EQUAL_INT(180, n);
}

double norm360(double x) {
  x = fmod(x, 360.0);
  return x < 0 ? x + 360.0 : x;
}

// The next time (>= from) the elongation equals `target` degrees (0 new, 90, 180 full, 270), within about a minute.
int64_t nextPhase(int64_t from, double target) {
  const double rate = 360.0 / 29.530588853;   // degrees a day
  double t = from + norm360(target - moonPhase(from).angle) / rate * 86400.0;
  for (int i = 0; i < 8; i++) t += (norm360(target - moonPhase(llround(t)).angle + 180.0) - 180.0) / rate * 86400.0;
  return llround(t);
}

void test_sky_moon_phases_match_usno() {
  for (const MoonPhaseCase &p : MOON_PHASE_CASES) {
    const int64_t want = utc(p.year, p.month, p.day, p.hour, p.minute);
    const int64_t got = nextPhase(want - 5 * 86400, p.phase * 90.0);
    char msg[96];
    snprintf(msg, sizeof msg, "phase %d on %04d-%02d-%02d %02d:%02d UTC: off by %lld s", p.phase, p.year, p.month, p.day,
             p.hour, p.minute, (long long)(got - want));
    TEST_ASSERT_TRUE_MESSAGE(llabs(got - want) <= 900, msg);
    const MoonPhase ph = moonPhase(want);
    if (p.phase == 0) TEST_ASSERT_TRUE_MESSAGE(ph.illum < 0.01, msg);
    if (p.phase == 2) TEST_ASSERT_TRUE_MESSAGE(ph.illum > 0.99, msg);
    if (p.phase == 1 || p.phase == 3) TEST_ASSERT_FLOAT_WITHIN_MESSAGE(0.02, 0.5, (float)ph.illum, msg);
  }
}

void test_sky_moon_illumination_and_waxing() {
  // Meeus, Astronomical Algorithms, example 48.a: 1992 April 12, 0h TD (TD - UT = 59 s): k = 0.6786, waxing.
  const MoonPhase m = moonPhase(utc(1992, 4, 12) - 59);
  TEST_ASSERT_FLOAT_WITHIN(0.01, 0.6786, (float)m.illum);
  TEST_ASSERT_TRUE(m.waxing());
  TEST_ASSERT_FALSE(moonPhase(utc(2026, 12, 27)).waxing());   // USNO: full on 2026-12-24
}

// Polar day and night: neither event. Utqiagvik, 71.29 N 156.79 W.
void test_sky_polar_day_and_night() {
  for (const int64_t d : {utc(2026, 6, 21, 8), utc(2026, 12, 21, 9)}) {
    const SunTimes s = sunTimes(d, d + 86400, 71.29, -156.79);
    TEST_ASSERT_TRUE(s.rise == 0 && s.set == 0);
  }
}

// ------------------------------------------------------------------ what is kept, and when it is worked out
Place placeAt(double lat, double lon, const char *zip = "10001") {
  Place p;
  strcpy(p.zip, zip);
  strcpy(p.name, "Somewhere, NY");
  p.lat = (int16_t)lround(lat * 100);
  p.lon = (int16_t)lround(lon * 100);
  return p;
}
const Place NYC = placeAt(40.71, -74.01);
const Place DC = placeAt(38.89, -77.03);

// The time as the card shows it: to the nearest minute, in the board's zone.
std::string shown(int64_t t) {
  char s[16] = "--";
  if (t) formatTime12(t + 30, s, sizeof s);
  return s;
}

// Minutes after midnight of "7:23 AM".
int minutesOf(const char *s) {
  int h = 0, m = 0;
  char ap = 0;
  if (sscanf(s, "%d:%d %c", &h, &m, &ap) != 3) return -1;
  return (h % 12 + (ap == 'P' ? 12 : 0)) * 60 + m;
}

void test_sky_today_then_tomorrow_after_sunset() {
  SkyKeeper k;
  k.set(DC, true);
  const int64_t day = localToEpoch(2026, 12, 21, 0, 0, 0), next = localToEpoch(2026, 12, 21, 0, 0, 0, 1),
                after = localToEpoch(2026, 12, 21, 0, 0, 0, 2);
  const SunTimes today = sunTimes(day, next, 38.89, -77.03), tomorrow = sunTimes(next, after, 38.89, -77.03);
  const SkyView &v = k.view(day + 12 * 3600);
  TEST_ASSERT_TRUE(v.have);
  TEST_ASSERT_EQUAL_STRING(shown(today.rise).c_str(), v.rise);
  TEST_ASSERT_EQUAL_STRING(shown(today.set).c_str(), v.set);
  // USNO, Washington DC, 2026-12-21: 7:23 and 16:50.
  TEST_ASSERT_INT_WITHIN(1, 7 * 60 + 23, minutesOf(v.rise));
  TEST_ASSERT_INT_WITHIN(1, 16 * 60 + 50, minutesOf(v.set));
  TEST_ASSERT_EQUAL_STRING(shown(today.set).c_str(), k.view(today.set).set);
  TEST_ASSERT_EQUAL_STRING(shown(today.rise).c_str(), k.view(today.set).rise);
  TEST_ASSERT_EQUAL_STRING(shown(tomorrow.rise).c_str(), k.view(today.set + 1).rise);
  TEST_ASSERT_EQUAL_STRING(shown(tomorrow.set).c_str(), k.view(today.set + 1).set);
  TEST_ASSERT_EQUAL_UINT32(1, k.sunRuns());   // both days were worked out at once
  // Back before sunset (a corrected clock): today's again.
  TEST_ASSERT_EQUAL_STRING(shown(today.rise).c_str(), k.view(day + 12 * 3600).rise);
}

void test_sky_worked_out_once_per_day_place_and_zone() {
  SkyKeeper k;
  k.set(NYC, true);
  const int64_t day = localToEpoch(2026, 12, 6, 0, 0, 0);
  for (int i = 0; i < 2000; i++) k.view(day + i * 40);   // 22 hours of frames
  TEST_ASSERT_EQUAL_UINT32(1, k.sunRuns());
  k.view(day + 86399);
  TEST_ASSERT_EQUAL_UINT32(1, k.sunRuns());
  k.view(day + 86400);   // local midnight
  TEST_ASSERT_EQUAL_UINT32(2, k.sunRuns());
  k.set(NYC, true);      // the same settings again
  k.view(day + 86401);
  TEST_ASSERT_EQUAL_UINT32(2, k.sunRuns());
  k.set(DC, true);
  const std::string dc = k.view(day + 86402).rise;
  TEST_ASSERT_EQUAL_UINT32(3, k.sunRuns());
  {
    const Zone z("America/Chicago");
    const std::string chi = k.view(day + 86402 + 3600).rise;
    TEST_ASSERT_EQUAL_UINT32(4, k.sunRuns());
    TEST_ASSERT_EQUAL_INT(60, minutesOf(dc.c_str()) - minutesOf(chi.c_str()));   // an hour earlier on the wall
  }
  k.view(day + 86403);
  TEST_ASSERT_EQUAL_UINT32(5, k.sunRuns());
}

void test_sky_moon_at_most_once_a_minute() {
  SkyKeeper k;
  k.set(NYC, true);
  const int64_t t = utc(2026, 12, 16, 12);
  for (int i = 0; i < 60; i++) k.view(t + i);
  TEST_ASSERT_EQUAL_UINT32(1, k.moonRuns());
  k.view(t + 60);
  TEST_ASSERT_EQUAL_UINT32(2, k.moonRuns());
  k.view(t - 3600);   // the clock was set back
  TEST_ASSERT_EQUAL_UINT32(3, k.moonRuns());
}

void test_sky_moon_percentage() {
  const struct {
    int64_t at;
    int lo, hi;
    bool waxing;
  } cases[] = {{utc(2026, 12, 24, 1, 28), 100, 100, false},   // USNO full moon (either side of 180)
               {utc(2026, 12, 9, 0, 52), 0, 0, false},        // USNO new moon
               {utc(2026, 12, 17, 5, 43), 48, 52, true},      // first quarter
               {utc(2026, 12, 30, 18, 59), 48, 68, false}};
  for (const auto &c : cases) {
    SkyKeeper k;
    k.set(NYC, true);
    const SkyView &v = k.view(c.at);
    TEST_ASSERT_TRUE(v.moonPct >= c.lo && v.moonPct <= c.hi);
    TEST_ASSERT_EQUAL_INT((int)lround(moonPhase(c.at).illum * 100), v.moonPct);
    if (c.lo != c.hi) TEST_ASSERT_EQUAL(c.waxing, v.waxing);
  }
}

// The day runs from local midnight to local midnight: 23 h in March, 25 h in November.
void test_sky_daylight_saving_days() {
  const struct {
    int year, month, day, hours;
  } cases[] = {{2027, 3, 14, 23}, {2026, 11, 1, 25}};
  for (const auto &c : cases) {
    const int64_t day = localToEpoch(c.year, c.month, c.day, 0, 0, 0), next = localToEpoch(c.year, c.month, c.day, 0, 0, 0, 1);
    TEST_ASSERT_EQUAL_INT(c.hours, (int)((next - day) / 3600));
    SkyKeeper k;
    k.set(NYC, true);
    const SunTimes today = sunTimes(day, next, 40.71, -74.01);
    TEST_ASSERT_EQUAL_STRING(shown(today.rise).c_str(), k.view(day).rise);
    TEST_ASSERT_EQUAL_STRING(shown(today.set).c_str(), k.view(day).set);
    k.view(next - 1);
    TEST_ASSERT_EQUAL_UINT32(1, k.sunRuns());   // still the same day at 23:59:59
    k.view(next);
    TEST_ASSERT_EQUAL_UINT32(2, k.sunRuns());
  }
  // NYC on the March day: sunrise a little after 7 by the new clock.
  SkyKeeper k;
  k.set(NYC, true);
  const SkyView &v = k.view(localToEpoch(2027, 3, 14, 12, 0, 0));
  TEST_ASSERT_INT_WITHIN(20, 7 * 60 + 10, minutesOf(v.rise));
  TEST_ASSERT_INT_WITHIN(20, 19 * 60, minutesOf(v.set));
}

// A board zone west (or east) of the place: the sun can rise before the board's midnight or set after it.
void test_sky_zone_far_from_the_place() {
  {
    const Zone z("Pacific/Honolulu");   // New York rises at 23:25 and sets at 14:31 by this clock in June
    SkyKeeper k;
    k.set(NYC, true);
    const SkyView &v = k.view(localToEpoch(2026, 6, 21, 3, 0, 0));
    TEST_ASSERT_INT_WITHIN(5, 23 * 60 + 25, minutesOf(v.rise));
    TEST_ASSERT_INT_WITHIN(5, 14 * 60 + 31, minutesOf(v.set));
  }
  {
    const Zone z("America/Los_Angeles");
    SkyKeeper k;
    k.set(NYC, true);
    const SkyView &v = k.view(localToEpoch(2026, 12, 6, 3, 0, 0));
    TEST_ASSERT_INT_WITHIN(10, 4 * 60 + 5, minutesOf(v.rise));
    TEST_ASSERT_INT_WITHIN(10, 13 * 60 + 29, minutesOf(v.set));
  }
  {
    SkyKeeper k;   // Honolulu seen from Eastern time: the sun sets after midnight
    k.set(placeAt(21.31, -157.86), true);
    const SkyView &v = k.view(localToEpoch(2026, 6, 21, 0, 5, 0));
    TEST_ASSERT_INT_WITHIN(10, 11 * 60 + 50, minutesOf(v.rise));
    TEST_ASSERT_INT_WITHIN(10, 1 * 60 + 16, minutesOf(v.set));
  }
}

// Alaska: in June Fairbanks sets after midnight; Utqiagvik has no sunrise in December.
void test_sky_alaska() {
  const Zone z("America/Anchorage");
  SkyKeeper k;
  k.set(placeAt(64.84, -147.72), true);
  const SkyView &june = k.view(localToEpoch(2026, 6, 21, 0, 10, 0));
  TEST_ASSERT_INT_WITHIN(15, 2 * 60 + 58, minutesOf(june.rise));
  TEST_ASSERT_INT_WITHIN(15, 47, minutesOf(june.set));
  k.set(placeAt(71.29, -156.79), true);
  const SkyView &dec = k.view(localToEpoch(2026, 12, 21, 12, 0, 0));
  TEST_ASSERT_TRUE(dec.have);
  TEST_ASSERT_EQUAL_STRING("--", dec.rise);
  TEST_ASSERT_EQUAL_STRING("--", dec.set);
}

void test_sky_nothing_without_place_switch_or_clock() {
  SkyKeeper k;
  const int64_t now = utc(2026, 12, 6, 17);
  TEST_ASSERT_FALSE(k.view(now).have);
  k.set(NYC, false);
  TEST_ASSERT_FALSE(k.view(now).have);
  k.set(NYC, true);
  TEST_ASSERT_FALSE(k.view(0).have);
  TEST_ASSERT_EQUAL_UINT32(0, k.sunRuns());
  TEST_ASSERT_EQUAL_UINT32(0, k.moonRuns());
  TEST_ASSERT_TRUE(k.view(now).have);
  k.set(Place(), true);   // removed: at once
  TEST_ASSERT_FALSE(k.view(now + 1).have);
}

void test_sky_status_line() {
  char line[64];
  SkyKeeper k;
  const int64_t now = utc(2026, 12, 24, 1, 28);
  skyStatusLine(line, sizeof line, k, now);
  TEST_ASSERT_EQUAL_STRING("sky: none (no ZIP code saved)", line);
  k.set(NYC, false);
  skyStatusLine(line, sizeof line, k, now);
  TEST_ASSERT_EQUAL_STRING("sky: none (switched off)", line);
  k.set(NYC, true);
  skyStatusLine(line, sizeof line, k, 0);
  TEST_ASSERT_EQUAL_STRING("sky: none (the clock is not set)", line);
  skyStatusLine(line, sizeof line, k, now);
  TEST_ASSERT_EQUAL_STRING("sky: on moon=100%", line);
  TEST_ASSERT_EQUAL_UINT32(0, k.sunRuns());   // the line needs the moon only
}

// ------------------------------------------------------------------ settings
bool load(SettingsDoc &d, const char *j) { return d.load(j, strlen(j)); }
bool patch(SettingsDoc &d, const char *j, SettingsError &e) { return d.patch(j, strlen(j), e); }
std::string text(const SettingsDoc &d) {
  static char buf[SETTINGS_JSON_MAX + 1];
  return std::string(buf, d.toJson(buf, sizeof buf));
}
bool has(const std::string &s, const char *part) { return s.find(part) != std::string::npos; }

void test_sky_settings() {
  SettingsDoc d;
  SettingsError e;
  TEST_ASSERT_TRUE(d.get().skyShow);
  TEST_ASSERT_TRUE(has(text(d), "\"sky\":{\"show\":true}"));
  // A document saved before there was a `sky` loads with it on.
  TEST_ASSERT_TRUE(load(d, "{\"v\":1,\"weather\":{\"show\":false}}"));
  TEST_ASSERT_TRUE(d.get().skyShow);
  TEST_ASSERT_FALSE(d.get().weatherShow);
  TEST_ASSERT_TRUE(has(text(d), "\"sky\":{\"show\":true}"));
  // Independent of the weather switch.
  TEST_ASSERT_TRUE(patch(d, "{\"sky\":{\"show\":false}}", e));
  TEST_ASSERT_FALSE(d.get().skyShow);
  TEST_ASSERT_TRUE(patch(d, "{\"weather\":{\"show\":true}}", e));
  TEST_ASSERT_TRUE(d.get().weatherShow);
  TEST_ASSERT_FALSE(d.get().skyShow);
  SettingsDoc again;
  TEST_ASSERT_TRUE(load(again, text(d).c_str()));
  TEST_ASSERT_FALSE(again.get().skyShow);
  TEST_ASSERT_FALSE(patch(d, "{\"sky\":{\"show\":0}}", e));
  TEST_ASSERT_EQUAL_STRING("sky.show", e.key);
  TEST_ASSERT_TRUE(safeModeSettings(d.get()).skyShow);   // the default; safe mode has no place, so nothing shows
  d.reset();
  TEST_ASSERT_TRUE(d.get().skyShow);
}

// ------------------------------------------------------------------ the card in the rotation
constexpr int64_t NOW = 1796605200;   // Sunday 2026-12-06, 8:00 PM Eastern
constexpr Team CHI = Team::NhlChi, VGK = Team::NhlVgk;
const IdleExtras SKY = {false, false, true};
const IdleExtras ALL = {true, true, true};

TeamBlock &addTeam(KeptBoard &k, Team t, GameState st, int64_t nextStart = NOW + 2 * 86400) {
  TeamBlock &b = *k.b.add(t);
  b.hk = HockeyState();
  b.hk.valid = b.hk.detail = true;
  b.hk.state = st;
  b.hk.hasNext = st != GameState::In;
  b.hk.nextStart = st != GameState::In ? nextStart : 0;
  strcpy(b.hk.oppAbbr, "SEA");
  strcpy(b.hk.nextAbbr, "SEA");
  k.freshMs[&b - k.b.blocks] = 1000;
  return b;
}

void assertCards(const Card *out, int n, const CardKind *want, int m, const char *what) {
  TEST_ASSERT_EQUAL_INT_MESSAGE(m, n, what);
  for (int i = 0; i < m; i++) TEST_ASSERT_EQUAL_INT_MESSAGE((int)want[i], (int)out[i].kind, what);
}

void test_sky_playlist_places_the_card() {
  static KeptBoard k;
  k = KeptBoard();
  addTeam(k, CHI, GameState::None);
  PhaseTracker p;
  p.update(k, NOW, 1000);
  Card out[MAX_CARDS];
  const CardKind all[] = {CardKind::Next, CardKind::Weather, CardKind::Forecast, CardKind::Sky, CardKind::Clock};
  assertCards(out, buildIdlePlaylist(p, NOW, CHI, out, ALL), all, 5, "all");
  TEST_ASSERT_TRUE(out[3].team == Team::None);
  TEST_ASSERT_EQUAL_UINT32(8000, out[3].dwellMs);
  const CardKind alone[] = {CardKind::Next, CardKind::Sky, CardKind::Clock};
  assertCards(out, buildIdlePlaylist(p, NOW, CHI, out, SKY), alone, 3, "without the weather");
}

void test_sky_playlist_with_a_full_list_fits() {
  static KeptBoard k;
  k = KeptBoard();
  const Team six[] = {CHI, VGK, Team::NhlUta, Team::NhlLak, Team::NhlTbl, Team::NhlFla};
  for (Team t : six) addTeam(k, t, GameState::None);
  PhaseTracker p;
  p.update(k, NOW, 1000);
  Card out[MAX_CARDS + 1];
  out[MAX_CARDS].kind = CardKind::Peek;   // a guard
  TEST_ASSERT_EQUAL_INT(MAX_CARDS - 1, buildIdlePlaylist(p, NOW, CHI, out, ALL));   // without an alert
  TEST_ASSERT_EQUAL_INT(MAX_TEAMS + 5, MAX_CARDS);   // one more for the weather alerts
  TEST_ASSERT_TRUE(out[MAX_CARDS - 2].kind == CardKind::Clock);
  TEST_ASSERT_TRUE(out[MAX_CARDS].kind == CardKind::Peek);
}

void test_sky_board_without_teams() {
  static KeptBoard k;
  k = KeptBoard();
  PhaseTracker p;
  p.update(k, NOW, 1000);
  Director d;
  uint32_t ms = 1000;
  const CardKind cycle[] = {CardKind::Sky, CardKind::Clock};
  for (int i = 0; i < 6; i++) {
    const Card c = d.tick(p, k.b.list(), NOW, ms, SKY);
    TEST_ASSERT_EQUAL_INT((int)cycle[i % 2], (int)c.kind);
    TEST_ASSERT_TRUE(c.team == Team::None);
    TEST_ASSERT_FALSE(d.isFeatured(Team::Bills));
    ms += c.dwellMs;
  }
  d.tick(p, k.b.list(), NOW, ms, SKY);
  const Card c = d.tick(p, k.b.list(), NOW, ms + 100);   // switched off mid-card
  TEST_ASSERT_TRUE(c.kind == CardKind::Clock);
  TEST_ASSERT_EQUAL_UINT32(CLOCK_ONLY_MS, c.dwellMs);
}

void test_sky_card_leaves_at_once() {
  static KeptBoard k;
  k = KeptBoard();
  addTeam(k, CHI, GameState::None);
  addTeam(k, VGK, GameState::None, NOW + 3 * 86400);
  PhaseTracker p;
  p.update(k, NOW, 1000);
  Director d;
  uint32_t ms = 1000;
  Card c = d.tick(p, k.b.list(), NOW, ms, SKY);
  while (c.kind != CardKind::Sky) {
    ms += c.dwellMs;
    c = d.tick(p, k.b.list(), NOW, ms, SKY);
  }
  TEST_ASSERT_TRUE(cardFits(c, p, SKY));
  TEST_ASSERT_FALSE(cardFits(c, p));
  TEST_ASSERT_FALSE(cardFits(c, p, IdleExtras{true, true, false}));
  k.b.find(VGK)->hk.state = GameState::In;
  p.update(k, NOW, ms + 100);
  TEST_ASSERT_FALSE(cardFits(c, p, SKY));
  uint32_t t = ms + 100;
  const Card live = d.tick(p, k.b.list(), NOW, t, SKY);
  TEST_ASSERT_TRUE(live.kind == CardKind::Live && live.team == VGK);
  k.b.find(VGK)->hk.brk = true;
  p.update(k, NOW, t + 100);
  t += 100;
  for (int i = 0; i < 8; i++) {
    const Card x = d.tick(p, k.b.list(), NOW, t, SKY);
    TEST_ASSERT_TRUE(x.kind != CardKind::Sky);
    t += x.dwellMs;
  }
}

void test_sky_not_in_the_focus_or_a_held_final() {
  static KeptBoard k;
  k = KeptBoard();
  addTeam(k, CHI, GameState::None, NOW + PREGAME_FOCUS_S);
  PhaseTracker p;
  p.update(k, NOW, 1000);
  Card out[MAX_CARDS];
  const CardKind focus[] = {CardKind::Today};
  assertCards(out, buildIdlePlaylist(p, NOW, CHI, out, SKY), focus, 1, "pre-game focus");

  k = KeptBoard();
  addTeam(k, CHI, GameState::Post).hk.endTs = NOW - 60;
  PhaseTracker q;
  q.update(k, NOW, 1000);
  const CardKind held[] = {CardKind::Final};
  assertCards(out, buildIdlePlaylist(q, NOW, CHI, out, SKY), held, 1, "held final");
}

// ------------------------------------------------------------------ pixels
SkyView sky(const char *rise, const char *set, int pct = 0, bool waxing = true) {
  SkyView v;
  v.have = true;
  snprintf(v.rise, sizeof v.rise, "%s", rise);
  snprintf(v.set, sizeof v.set, "%s", set);
  v.moonPct = (uint8_t)pct;
  v.waxing = waxing;
  return v;
}

// The card drawn `el` ms into its slot.
const Frame &drawn(const SkyView *v, uint32_t el) {
  static Frame f;
  static KeptBoard k;
  static PhaseTracker p;
  static AltTracker alt;
  f.clear(0x123456);
  const uint32_t start = 0xFFFFF000u;   // the slot's pages also work across the millis wrap
  renderCard(f, Card{CardKind::Sky, Team::None, 8000}, k, p, alt, NOW, start + el, start, nullptr, v);
  return f;
}

void assertPixels(const Frame &f, const uint8_t *want, const char *what) {
  for (int i = 0; i < FRAME_W * FRAME_H * 3; i++)
    if (f.rgb[i] != want[i]) {
      char msg[80];
      snprintf(msg, sizeof msg, "%s at x=%d y=%d", what, i / 3 % FRAME_W, i / 3 / FRAME_W);
      TEST_FAIL_MESSAGE(msg);
    }
}

#define ASSERT_SKY(v, el, name) assertPixels(drawn(&v, el), EXPECTED_##name, #name)

void test_sky_sun_page_matches_the_mockups() {
  const SkyView day = sky("7:46 AM", "4:49 PM");
  ASSERT_SKY(day, 0, sun);
  ASSERT_SKY(day, 3999, sun);
  ASSERT_SKY(day, 8000, sun);
  const SkyView wide = sky("11:02 AM", "10:46 PM");   // would touch RISE and SET: the short form
  ASSERT_SKY(wide, 0, sun_wide);
  const SkyView none = sky("--", "--");
  ASSERT_SKY(none, 0, sun_none);
}

void test_sky_moon_page_matches_the_mockups() {
  const SkyView waning = sky("--", "--", 62, false);
  ASSERT_SKY(waning, 4000, moon_waning);
  ASSERT_SKY(waning, 7999, moon_waning);
  const SkyView crescent = sky("--", "--", 5, true);
  ASSERT_SKY(crescent, 4000, moon_crescent);
  const SkyView quarter = sky("--", "--", 50, true);
  ASSERT_SKY(quarter, 4000, moon_quarter);
  const SkyView gibbous = sky("--", "--", 97, true);
  ASSERT_SKY(gibbous, 4000, moon_gibbous);
  for (const bool waxing : {false, true}) {
    const SkyView full = sky("--", "--", 100, waxing);
    ASSERT_SKY(full, 4000, moon_full);
    const SkyView fresh = sky("--", "--", 0, waxing);
    ASSERT_SKY(fresh, 4000, moon_new);
  }
}

void test_sky_card_without_values_is_blank() {
  Frame blank;
  blank.clear();
  const SkyView none;
  TEST_ASSERT_EQUAL_MEMORY(blank.rgb, drawn(nullptr, 0).rgb, sizeof blank.rgb);
  TEST_ASSERT_EQUAL_MEMORY(blank.rgb, drawn(&none, 0).rgb, sizeof blank.rgb);
}

}  // namespace

void runSkyTests() {
  RUN_TEST(test_sky_sun_times_match_usno);
  RUN_TEST(test_sky_moon_phases_match_usno);
  RUN_TEST(test_sky_moon_illumination_and_waxing);
  RUN_TEST(test_sky_polar_day_and_night);
  RUN_TEST(test_sky_today_then_tomorrow_after_sunset);
  RUN_TEST(test_sky_worked_out_once_per_day_place_and_zone);
  RUN_TEST(test_sky_moon_at_most_once_a_minute);
  RUN_TEST(test_sky_moon_percentage);
  RUN_TEST(test_sky_daylight_saving_days);
  RUN_TEST(test_sky_zone_far_from_the_place);
  RUN_TEST(test_sky_alaska);
  RUN_TEST(test_sky_nothing_without_place_switch_or_clock);
  RUN_TEST(test_sky_status_line);
  RUN_TEST(test_sky_settings);
  RUN_TEST(test_sky_playlist_places_the_card);
  RUN_TEST(test_sky_playlist_with_a_full_list_fits);
  RUN_TEST(test_sky_board_without_teams);
  RUN_TEST(test_sky_card_leaves_at_once);
  RUN_TEST(test_sky_not_in_the_focus_or_a_held_final);
  RUN_TEST(test_sky_sun_page_matches_the_mockups);
  RUN_TEST(test_sky_moon_page_matches_the_mockups);
  RUN_TEST(test_sky_card_without_values_is_blank);
}
