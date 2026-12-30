// Host tests: the weather feature. The saved place and switch (model/settings.*), the relay reply and its rules
// (model/local_wx.*), the two idle cards (model/director.*) and their pixels (render/cards.*).
// Registered from test_main.cpp.
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <string>

#include "../gen/expected_frames.h"
#include "config.h"
#include "model/director.h"
#include "model/local_wx.h"
#include "model/relay_url.h"
#include "model/settings.h"
#include "render/cards.h"

namespace {

bool load(SettingsDoc &d, const char *j) { return d.load(j, strlen(j)); }
bool patch(SettingsDoc &d, const char *j, SettingsError &e) { return d.patch(j, strlen(j), e); }
std::string text(const SettingsDoc &d) {
  static char buf[SETTINGS_JSON_MAX + 1];
  return std::string(buf, d.toJson(buf, sizeof buf));
}
bool has(const std::string &s, const char *part) { return s.find(part) != std::string::npos; }

const char NYC[] = "{\"place\":{\"zip\":\"10001\",\"name\":\"New York, NY\",\"lat\":40.71,\"lon\":-74.01}}";
const char NO_PLACE[] = "\"place\":{\"zip\":\"\",\"name\":\"\",\"lat\":0,\"lon\":0}";

void assertNoPlace(const Settings &s, const char *what) {
  TEST_ASSERT_EQUAL_STRING_MESSAGE("", s.place.zip, what);
  TEST_ASSERT_EQUAL_STRING_MESSAGE("", s.place.name, what);
  TEST_ASSERT_EQUAL_INT_MESSAGE(0, s.place.lat, what);
  TEST_ASSERT_EQUAL_INT_MESSAGE(0, s.place.lon, what);
}

// ------------------------------------------------------------------ settings
void test_wx_settings_default() {
  SettingsDoc d;
  assertNoPlace(d.get(), "new");
  TEST_ASSERT_TRUE(d.get().weatherShow);
  TEST_ASSERT_TRUE(has(text(d), NO_PLACE));
  TEST_ASSERT_TRUE(has(text(d), "\"weather\":{\"show\":true}"));
}

void test_wx_settings_place_saved_and_removed() {
  SettingsDoc d;
  SettingsError e;
  TEST_ASSERT_TRUE(patch(d, NYC, e));
  TEST_ASSERT_EQUAL_STRING("10001", d.get().place.zip);
  TEST_ASSERT_EQUAL_STRING("New York, NY", d.get().place.name);
  TEST_ASSERT_EQUAL_INT(4071, d.get().place.lat);
  TEST_ASSERT_EQUAL_INT(-7401, d.get().place.lon);
  TEST_ASSERT_TRUE(has(text(d), "\"place\":{\"zip\":\"10001\",\"name\":\"New York, NY\",\"lat\":40.71,\"lon\":-74.01}"));
  SettingsDoc again;
  TEST_ASSERT_TRUE(load(again, text(d).c_str()));
  TEST_ASSERT_EQUAL_STRING(text(d).c_str(), text(again).c_str());
  TEST_ASSERT_EQUAL_INT(-7401, again.get().place.lon);
  // More decimals are cut to two, the edges of the ranges are fine.
  TEST_ASSERT_TRUE(patch(d, "{\"place\":{\"zip\":\"99999\",\"name\":\"X\",\"lat\":-89.996,\"lon\":180}}", e));
  TEST_ASSERT_EQUAL_INT(-9000, d.get().place.lat);
  TEST_ASSERT_EQUAL_INT(18000, d.get().place.lon);
  // Remove: the other three are stored as their defaults, whatever they say.
  TEST_ASSERT_TRUE(patch(d, "{\"place\":{\"zip\":\"\",\"name\":\"Old\",\"lat\":1,\"lon\":2}}", e));
  assertNoPlace(d.get(), "removed");
  TEST_ASSERT_TRUE(has(text(d), NO_PLACE));
}

void test_wx_settings_place_refused() {
  SettingsDoc d;
  SettingsError e;
  TEST_ASSERT_TRUE(patch(d, NYC, e));
  const std::string before = text(d);
  const char *bad[] = {
      "null", "5", "\"10001\"", "[]", "{}",
      "{\"zip\":\"10002\"}",                                                    // not the whole group
      "{\"zip\":\"\"}",
      "{\"zip\":\"10002\",\"name\":\"A\",\"lat\":1}",
      "{\"name\":\"A\",\"lat\":1,\"lon\":2}",
      "{\"zip\":10002,\"name\":\"A\",\"lat\":1,\"lon\":2}",
      "{\"zip\":\"1000\",\"name\":\"A\",\"lat\":1,\"lon\":2}",
      "{\"zip\":\"100011\",\"name\":\"A\",\"lat\":1,\"lon\":2}",
      "{\"zip\":\"1000a\",\"name\":\"A\",\"lat\":1,\"lon\":2}",
      "{\"zip\":\"10002\",\"name\":\"\",\"lat\":1,\"lon\":2}",
      "{\"zip\":\"10002\",\"name\":\"12345678901234567890123456789012345678901\",\"lat\":1,\"lon\":2}",
      "{\"zip\":\"10002\",\"name\":\"Caf\\u00e9\",\"lat\":1,\"lon\":2}",
      "{\"zip\":\"10002\",\"name\":\"A\\nB\",\"lat\":1,\"lon\":2}",
      "{\"zip\":\"10002\",\"name\":\"A\\u0000B\",\"lat\":1,\"lon\":2}",
      "{\"zip\":\"10002\",\"name\":7,\"lat\":1,\"lon\":2}",
      "{\"zip\":\"10002\",\"name\":\"A\",\"lat\":\"1\",\"lon\":2}",
      "{\"zip\":\"10002\",\"name\":\"A\",\"lat\":true,\"lon\":2}",
      "{\"zip\":\"10002\",\"name\":\"A\",\"lat\":null,\"lon\":2}",
      "{\"zip\":\"10002\",\"name\":\"A\",\"lat\":90.1,\"lon\":2}",
      "{\"zip\":\"10002\",\"name\":\"A\",\"lat\":-91,\"lon\":2}",
      "{\"zip\":\"10002\",\"name\":\"A\",\"lat\":1,\"lon\":180.01}",
      "{\"zip\":\"10002\",\"name\":\"A\",\"lat\":1,\"lon\":1e30}",
  };
  for (const char *v : bad) {
    char j[200];
    snprintf(j, sizeof j, "{\"brightness\":{\"day\":50},\"place\":%s}", v);
    TEST_ASSERT_FALSE_MESSAGE(patch(d, j, e), v);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("place.zip", e.key, v);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("Enter a 5-digit ZIP code.", e.msg, v);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(before.c_str(), text(d).c_str(), v);   // all or nothing
    TEST_ASSERT_EQUAL_STRING_MESSAGE("10001", d.get().place.zip, v);
  }
  // A change that does not name the place keeps it.
  TEST_ASSERT_TRUE(patch(d, "{\"brightness\":{\"day\":50}}", e));
  TEST_ASSERT_EQUAL_STRING("10001", d.get().place.zip);
  TEST_ASSERT_EQUAL_INT(4071, d.get().place.lat);
}

void test_wx_settings_damaged_place_loads_as_none() {
  const char *bad[] = {"5", "null", "{\"zip\":\"10001\"}", "{\"zip\":\"10001\",\"name\":\"\",\"lat\":1,\"lon\":2}",
                       "{\"zip\":\"10001\",\"name\":\"A\",\"lat\":999,\"lon\":2}"};
  for (const char *v : bad) {
    char j[160];
    snprintf(j, sizeof j, "{\"v\":1,\"brightness\":{\"day\":50},\"place\":%s}", v);
    SettingsDoc d;
    TEST_ASSERT_TRUE_MESSAGE(load(d, j), v);
    assertNoPlace(d.get(), v);
    TEST_ASSERT_TRUE_MESSAGE(has(text(d), NO_PLACE), v);
    TEST_ASSERT_EQUAL_UINT8(50, d.get().dayPct);
  }
}

void test_wx_settings_show_reset_and_safe_mode() {
  SettingsDoc d;
  SettingsError e;
  TEST_ASSERT_TRUE(patch(d, NYC, e));
  TEST_ASSERT_TRUE(patch(d, "{\"weather\":{\"show\":false}}", e));
  TEST_ASSERT_FALSE(d.get().weatherShow);
  TEST_ASSERT_EQUAL_STRING("10001", d.get().place.zip);
  TEST_ASSERT_FALSE(patch(d, "{\"weather\":{\"show\":1}}", e));
  TEST_ASSERT_EQUAL_STRING("weather.show", e.key);

  const Settings safe = safeModeSettings(d.get());
  assertNoPlace(safe, "safe mode");

  d.reset();
  assertNoPlace(d.get(), "reset");
  TEST_ASSERT_TRUE(d.get().weatherShow);
  TEST_ASSERT_TRUE(has(text(d), NO_PLACE));
}

// An oversized document from another version is cut down to what this one knows: the place is part of that.
void test_wx_settings_oversized_keeps_place() {
  std::string j = "{\"v\":1,\"place\":{\"zip\":\"10001\",\"name\":\"New York, NY\",\"lat\":40.71,\"lon\":-74.01},"
                  "\"weather\":{\"show\":false},\"other\":\"";
  j.append(SETTINGS_JSON_MAX, 'x');
  j += "\"}";
  SettingsDoc d;
  TEST_ASSERT_TRUE(load(d, j.c_str()));
  TEST_ASSERT_TRUE(has(text(d), "\"zip\":\"10001\""));
  TEST_ASSERT_TRUE(has(text(d), "\"show\":false"));
  TEST_ASSERT_FALSE(has(text(d), "xxxx"));
}

// The board's log (serial / web `C`) never prints the ZIP, the town or where it is.
void test_wx_settings_log_hides_the_place() {
  static char buf[SETTINGS_JSON_MAX + 1];
  SettingsDoc d;
  SettingsError e;
  TEST_ASSERT_TRUE(d.toLog(buf, sizeof buf) > 0);
  TEST_ASSERT_TRUE(has(buf, "\"place\":\"none\""));
  TEST_ASSERT_TRUE(patch(d, NYC, e));
  TEST_ASSERT_TRUE(d.toLog(buf, sizeof buf) > 0);
  TEST_ASSERT_TRUE(has(buf, "\"place\":\"set\""));
  TEST_ASSERT_TRUE(has(buf, "\"brightness\""));
  for (const char *secret : {"10001", "New York", "40.71", "74.01"}) TEST_ASSERT_FALSE_MESSAGE(has(buf, secret), secret);
  TEST_ASSERT_EQUAL_STRING("10001", d.get().place.zip);   // printing changes nothing
}

// ------------------------------------------------------------------ the relay's reply
// A real reply (relay/src/local.ts).
const char REPLY[] =
    "{\"v\":1,\"ts\":1798658248,\"poll\":900,\"wx\":{\"at\":1798658248,\"cur\":{\"t\":39,\"feels\":34,\"rh\":78,"
    "\"wind\":3,\"code\":1,\"day\":true},\"daily\":[{\"dow\":\"WED\",\"hi\":40,\"lo\":30,\"code\":3,\"pop\":0},"
    "{\"dow\":\"THU\",\"hi\":35,\"lo\":29,\"code\":3,\"pop\":3},{\"dow\":\"FRI\",\"hi\":43,\"lo\":33,\"code\":3,"
    "\"pop\":1}]}}";

bool parse(const char *j, LocalReply &r) { return parseLocal(j, strlen(j), r); }

void test_wx_parse_real_reply() {
  LocalReply r;
  TEST_ASSERT_TRUE(parse(REPLY, r));
  TEST_ASSERT_EQUAL_INT(900, r.pollS);
  const LocalWx &w = r.wx;
  TEST_ASSERT_TRUE(w.have);
  TEST_ASSERT_TRUE(w.at == 1798658248);
  TEST_ASSERT_EQUAL_INT(39, w.temp);
  TEST_ASSERT_TRUE(w.haveFeels && w.haveRh && w.haveWind && w.day);
  TEST_ASSERT_EQUAL_INT(34, w.feels);
  TEST_ASSERT_EQUAL_INT(78, w.rh);
  TEST_ASSERT_EQUAL_INT(3, w.wind);
  TEST_ASSERT_EQUAL_INT(1, w.code);
  TEST_ASSERT_EQUAL_INT(3, w.days);
  TEST_ASSERT_EQUAL_STRING("THU", w.daily[1].dow);
  TEST_ASSERT_EQUAL_INT(35, w.daily[1].hi);
  TEST_ASSERT_EQUAL_INT(29, w.daily[1].lo);
  TEST_ASSERT_EQUAL_INT(3, w.daily[1].pop);
  TEST_ASSERT_EQUAL_INT(0, w.daily[0].pop);
}

void test_wx_parse_odd_values() {
  LocalReply r;
  // Optional numbers may be null or missing; unknown keys (later steps add alerts) are ignored.
  TEST_ASSERT_TRUE(parse("{\"v\":1,\"alerts\":[1],\"wx\":{\"at\":5,\"cur\":{\"t\":-12.4,\"feels\":null,\"rh\":\"7\","
                         "\"wind\":-1,\"code\":73,\"day\":false,\"x\":1},\"daily\":[{\"dow\":\"MON\",\"hi\":null,"
                         "\"code\":71,\"pop\":null},{\"dow\":\"TUE\"},{\"dow\":\"WED\",\"code\":1}]}}",
                         r));
  TEST_ASSERT_EQUAL_INT(900, r.pollS);
  TEST_ASSERT_EQUAL_INT(-12, r.wx.temp);
  TEST_ASSERT_FALSE(r.wx.haveFeels || r.wx.haveRh || r.wx.haveWind || r.wx.day);
  TEST_ASSERT_EQUAL_INT(1, r.wx.days);   // the list ends at the first day without a name and a code
  TEST_ASSERT_FALSE(r.wx.daily[0].haveHi || r.wx.daily[0].haveLo);
  TEST_ASSERT_EQUAL_INT(-1, r.wx.daily[0].pop);

  TEST_ASSERT_TRUE(parse("{\"v\":1,\"wx\":{\"at\":5,\"cur\":{\"t\":1,\"code\":0},\"daily\":null}}", r));
  TEST_ASSERT_EQUAL_INT(0, r.wx.days);
  TEST_ASSERT_TRUE(r.wx.day);

  TEST_ASSERT_TRUE(parse("{\"v\":1,\"poll\":300,\"wx\":null}", r));
  TEST_ASSERT_FALSE(r.wx.have);
  TEST_ASSERT_EQUAL_INT(300, r.pollS);
}

void test_wx_parse_poll_is_kept_in_range() {
  const struct {
    const char *poll;
    int want;
  } cases[] = {{"0", 300}, {"5", 300}, {"600", 600}, {"3600", 3600}, {"86400", 3600}, {"-9", 900},
               {"\"60\"", 900}, {"null", 900}, {"1e30", 900}};
  for (const auto &c : cases) {
    char j[80];
    snprintf(j, sizeof j, "{\"v\":1,\"poll\":%s,\"wx\":null}", c.poll);
    LocalReply r;
    TEST_ASSERT_TRUE_MESSAGE(parse(j, r), c.poll);
    TEST_ASSERT_EQUAL_INT_MESSAGE(c.want, r.pollS, c.poll);
  }
}

void test_wx_parse_refuses_what_is_not_a_reply() {
  const char *bad[] = {
      "", "{", "[]", "5", "null", "\"x\"", "{}", "{\"error\":\"x\"}", "{\"v\":2,\"wx\":null}", "{\"v\":1}",
      "{\"v\":1,\"wx\":5}", "{\"v\":1,\"wx\":{}}", "{\"v\":1,\"wx\":[]}",
      "{\"v\":1,\"wx\":{\"cur\":{\"t\":1,\"code\":0}}}",
      "{\"v\":1,\"wx\":{\"at\":0,\"cur\":{\"t\":1,\"code\":0}}}",
      "{\"v\":1,\"wx\":{\"at\":\"5\",\"cur\":{\"t\":1,\"code\":0}}}",
      "{\"v\":1,\"wx\":{\"at\":5,\"cur\":{\"code\":0}}}",
      "{\"v\":1,\"wx\":{\"at\":5,\"cur\":{\"t\":null,\"code\":0}}}",
      "{\"v\":1,\"wx\":{\"at\":5,\"cur\":{\"t\":99999,\"code\":0}}}",
      "{\"v\":1,\"wx\":{\"at\":5,\"cur\":{\"t\":1}}}",
  };
  for (const char *j : bad) {
    LocalReply r;
    r.pollS = 1234;
    TEST_ASSERT_FALSE_MESSAGE(parse(j, r), j);
    TEST_ASSERT_EQUAL_INT_MESSAGE(1234, r.pollS, j);
  }
  LocalReply r;
  TEST_ASSERT_FALSE(parseLocal(nullptr, 0, r));
  std::string big(REPLY);
  big.insert(big.size() - 1, ",\"pad\":\"" + std::string(WX_BODY_MAX, 'x') + "\"");
  TEST_ASSERT_FALSE(parse(big.c_str(), r));
  // Cut off anywhere: never a crash, never usable.
  for (size_t n = 0; n < strlen(REPLY); n++) TEST_ASSERT_FALSE(parseLocal(REPLY, n, r));
}

void test_wx_fresh_for_two_hours() {
  LocalReply r;
  TEST_ASSERT_TRUE(parse(REPLY, r));
  const int64_t at = r.wx.at;
  TEST_ASSERT_TRUE(wxFresh(r.wx, at));
  TEST_ASSERT_TRUE(wxFresh(r.wx, at + 7200));
  TEST_ASSERT_FALSE(wxFresh(r.wx, at + 7201));
  TEST_ASSERT_TRUE(wxFresh(r.wx, at - 600));
  TEST_ASSERT_FALSE(wxFresh(r.wx, at - 601));
  TEST_ASSERT_FALSE(wxFresh(r.wx, 0));   // no clock
  TEST_ASSERT_FALSE(wxFresh(LocalWx(), at));
}

// ------------------------------------------------------------------ when to fetch
Place nyc() {
  Place p;
  strcpy(p.zip, "10001");
  strcpy(p.name, "New York, NY");
  p.lat = 4071;
  p.lon = -7401;
  return p;
}

void test_wx_may_fetch_rules() {
  WxKeeper k;
  LocalReply r;
  TEST_ASSERT_TRUE(parse(REPLY, r));
  TEST_ASSERT_FALSE(k.mayFetch(false, false, 1000));   // no place
  k.set(nyc(), false);
  TEST_ASSERT_FALSE(k.mayFetch(false, false, 1000));   // switched off
  k.set(nyc(), true);
  TEST_ASSERT_FALSE(k.mayFetch(true, false, 1000));    // a mock
  TEST_ASSERT_FALSE(k.mayFetch(false, true, 1000));    // a game is live
  TEST_ASSERT_TRUE(k.mayFetch(false, false, 1000));    // at once
  k.done(k.generation(), true, r, 1000);
  TEST_ASSERT_TRUE(k.wx().have);
  TEST_ASSERT_FALSE(k.mayFetch(false, false, 1000 + 899999));
  TEST_ASSERT_TRUE(k.mayFetch(false, false, 1000 + 900000));
  k.done(k.generation(), false, r, 2000000);   // a failure: the kept weather stays, again in 5 min
  TEST_ASSERT_TRUE(k.wx().have);
  TEST_ASSERT_FALSE(k.mayFetch(false, false, 2000000 + 299999));
  TEST_ASSERT_TRUE(k.mayFetch(false, false, 2000000 + 300000));
  k.set(nyc(), true);   // the same settings again change nothing
  k.done(k.generation(), true, r, 3000000);
  k.set(nyc(), true);
  TEST_ASSERT_FALSE(k.mayFetch(false, false, 3000001));
  LocalReply none;
  k.done(k.generation(), true, none, 4000000);   // "wx": null = nothing
  TEST_ASSERT_FALSE(k.wx().have);
}

void test_wx_new_place_or_switch_drops_and_refetches() {
  WxKeeper k;
  LocalReply r;
  TEST_ASSERT_TRUE(parse(REPLY, r));
  k.set(nyc(), true);
  k.done(k.generation(), true, r, 1000);

  const uint32_t asked = k.generation();
  Place other = nyc();
  strcpy(other.zip, "99999");
  other.lat = 3000;
  k.set(other, true);
  TEST_ASSERT_FALSE(k.wx().have);   // at once
  TEST_ASSERT_TRUE(k.mayFetch(false, false, 1001));
  TEST_ASSERT_EQUAL_INT(3000, k.lat());
  TEST_ASSERT_EQUAL_INT(-7401, k.lon());
  k.done(asked, true, r, 2000);   // the reply for the old place is dropped
  TEST_ASSERT_FALSE(k.wx().have);
  TEST_ASSERT_TRUE(k.mayFetch(false, false, 2001));

  k.done(k.generation(), true, r, 3000);
  k.set(other, false);
  TEST_ASSERT_FALSE(k.wx().have);
  k.set(other, true);
  TEST_ASSERT_TRUE(k.mayFetch(false, false, 3001));   // switched on: at once
  k.done(k.generation(), true, r, 4000);
  k.set(Place(), true);
  TEST_ASSERT_FALSE(k.wx().have);
  TEST_ASSERT_FALSE(k.mayFetch(false, false, 4001));
}

// millis() passes 2^31 after 24.9 days and starts again at 0 after 49.7.
void test_wx_timing_survives_long_uptime() {
  LocalReply r;
  TEST_ASSERT_TRUE(parse(REPLY, r));
  for (const uint32_t t : {0x7FFFFF00u, 0xFFFFFF00u}) {
    WxKeeper k;
    k.set(nyc(), true);
    TEST_ASSERT_TRUE(k.mayFetch(false, false, t));
    k.done(k.generation(), true, r, t);
    TEST_ASSERT_FALSE(k.mayFetch(false, false, t + 1000));
    TEST_ASSERT_TRUE(k.mayFetch(false, false, t + 900000));
    TEST_ASSERT_TRUE(k.mayFetch(false, false, t + 900000 + 0x80000000u));   // stays due until someone acts
  }
}

void test_wx_status_line() {
  char line[100];
  WxKeeper k;
  LocalReply r;
  TEST_ASSERT_TRUE(parse(REPLY, r));
  const int64_t at = r.wx.at;
  wxStatusLine(line, sizeof line, k, at, 1000);
  TEST_ASSERT_EQUAL_STRING("weather: none (no ZIP code saved)", line);
  k.set(nyc(), false);
  wxStatusLine(line, sizeof line, k, at, 1000);
  TEST_ASSERT_EQUAL_STRING("weather: none (switched off)", line);
  k.set(nyc(), true);
  wxStatusLine(line, sizeof line, k, at, 1000);
  TEST_ASSERT_EQUAL_STRING("weather: none (nothing from the relay) next=0s", line);
  k.done(k.generation(), true, r, 1000);
  wxStatusLine(line, sizeof line, k, at + 120, 121000);
  TEST_ASSERT_EQUAL_STRING("weather: 39F code=1 age=120s next=780s", line);
  wxStatusLine(line, sizeof line, k, 0, 121000);
  TEST_ASSERT_EQUAL_STRING("weather: none (the clock is not set) next=780s", line);
  wxStatusLine(line, sizeof line, k, at + 7300, 121000);
  TEST_ASSERT_EQUAL_STRING("weather: 39F code=1 age=7300s next=780s (too old to show)", line);
}

void test_wx_url() {
  char u[128];
  localUrl(u, sizeof u, "https://r.example", 4071, -7401);
  TEST_ASSERT_EQUAL_STRING("https://r.example/v2/local?lat=40.71&lon=-74.01", u);
  localUrl(u, sizeof u, "", -5, 18000);
  TEST_ASSERT_EQUAL_STRING("/v2/local?lat=-0.05&lon=180.00", u);
  localUrl(u, sizeof u, "", -9000, 0);
  TEST_ASSERT_EQUAL_STRING("/v2/local?lat=-90.00&lon=0.00", u);
}

// ------------------------------------------------------------------ the cards in the rotation
constexpr int64_t NOW = 1796605200;   // Sunday 2026-12-06, 8:00 PM Eastern
constexpr Team CHI = Team::NhlChi, VGK = Team::NhlVgk;
const IdleExtras BOTH = {true, true};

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

void test_wx_playlist_places_the_cards() {
  static KeptBoard k;
  k = KeptBoard();
  addTeam(k, CHI, GameState::None);
  PhaseTracker p;
  p.update(k, NOW, 1000);
  Card out[MAX_CARDS];
  const CardKind both[] = {CardKind::Next, CardKind::Weather, CardKind::Forecast, CardKind::Clock};
  assertCards(out, buildIdlePlaylist(p, NOW, CHI, out, BOTH), both, 4, "both");
  TEST_ASSERT_TRUE(out[1].team == Team::None && out[2].team == Team::None);
  TEST_ASSERT_EQUAL_UINT32(8000, out[1].dwellMs);
  TEST_ASSERT_EQUAL_UINT32(8000, out[2].dwellMs);
  TEST_ASSERT_EQUAL_UINT32(IDLE_CLOCK_MS, out[3].dwellMs);
  const CardKind now_[] = {CardKind::Next, CardKind::Weather, CardKind::Clock};
  assertCards(out, buildIdlePlaylist(p, NOW, CHI, out, {true, false}), now_, 3, "no days");
  const CardKind none[] = {CardKind::Next, CardKind::Clock};
  assertCards(out, buildIdlePlaylist(p, NOW, CHI, out), none, 2, "no weather");
}

void test_wx_playlist_with_a_full_list_fits() {
  static KeptBoard k;
  k = KeptBoard();
  const Team six[] = {CHI, VGK, Team::NhlUta, Team::NhlLak, Team::NhlTbl, Team::NhlFla};
  for (Team t : six) addTeam(k, t, GameState::None);
  PhaseTracker p;
  p.update(k, NOW, 1000);
  Card out[MAX_CARDS];
  TEST_ASSERT_EQUAL_INT(MAX_TEAMS + 3, buildIdlePlaylist(p, NOW, CHI, out, BOTH));
  TEST_ASSERT_TRUE(out[MAX_TEAMS + 2].kind == CardKind::Clock);
}

void test_wx_board_without_teams() {
  static KeptBoard k;
  k = KeptBoard();
  PhaseTracker p;
  p.update(k, NOW, 1000);
  Director d;
  uint32_t ms = 1000;
  const CardKind cycle[] = {CardKind::Weather, CardKind::Forecast, CardKind::Clock};
  for (int i = 0; i < 9; i++) {
    const Card c = d.tick(p, k.b.list(), NOW, ms, BOTH);
    TEST_ASSERT_EQUAL_INT((int)cycle[i % 3], (int)c.kind);
    TEST_ASSERT_TRUE(c.team == Team::None);
    TEST_ASSERT_EQUAL_UINT32(c.kind == CardKind::Clock ? IDLE_CLOCK_MS : 8000, c.dwellMs);
    ms += c.dwellMs - 1;
    TEST_ASSERT_TRUE(sameCard(c, d.tick(p, k.b.list(), NOW, ms, BOTH)));
    ms++;
  }
  // The weather goes away on its own card: the clock alone, for its long turn.
  d.tick(p, k.b.list(), NOW, ms, BOTH);
  const Card c = d.tick(p, k.b.list(), NOW, ms + 100);
  TEST_ASSERT_TRUE(c.kind == CardKind::Clock);
  TEST_ASSERT_EQUAL_UINT32(CLOCK_ONLY_MS, c.dwellMs);
}

void test_wx_cycle_keeps_the_clock_advancing() {
  static KeptBoard k;
  k = KeptBoard();
  addTeam(k, CHI, GameState::None);
  addTeam(k, VGK, GameState::None, NOW + 3 * 86400);
  PhaseTracker p;
  p.update(k, NOW, 1000);
  Director d;
  uint32_t ms = 1000;
  const CardKind cycle[] = {CardKind::Next, CardKind::Next, CardKind::Weather, CardKind::Forecast, CardKind::Clock};
  for (int i = 0; i < 15; i++) {
    const Card c = d.tick(p, k.b.list(), NOW, ms, BOTH);
    TEST_ASSERT_EQUAL_INT((int)cycle[i % 5], (int)c.kind);
    if (c.kind == CardKind::Clock) TEST_ASSERT_TRUE(c.team == (i / 5 % 2 ? VGK : CHI));
    if (c.kind == CardKind::Weather) {
      TEST_ASSERT_TRUE(d.featured() == Team::None);
      TEST_ASSERT_FALSE(d.isFeatured(CHI) || d.isFeatured(VGK));
    }
    ms += c.dwellMs;
  }
}

// Stale weather, a switch off or a game going live: the card leaves at once.
void test_wx_card_leaves_at_once() {
  static KeptBoard k;
  k = KeptBoard();
  addTeam(k, CHI, GameState::None);
  addTeam(k, VGK, GameState::None, NOW + 3 * 86400);
  PhaseTracker p;
  p.update(k, NOW, 1000);
  for (const CardKind onScreen : {CardKind::Weather, CardKind::Forecast}) {
    Director d;
    uint32_t ms = 1000;
    Card c = d.tick(p, k.b.list(), NOW, ms, BOTH);
    while (c.kind != onScreen) {
      ms += c.dwellMs;
      c = d.tick(p, k.b.list(), NOW, ms, BOTH);
    }
    TEST_ASSERT_TRUE(cardFits(c, p, BOTH));
    TEST_ASSERT_FALSE(cardFits(c, p));
    const Card gone = d.tick(p, k.b.list(), NOW, ms + 100);
    TEST_ASSERT_TRUE(gone.kind != CardKind::Weather && gone.kind != CardKind::Forecast);
  }
  Director d;
  uint32_t ms = 1000;
  Card c = d.tick(p, k.b.list(), NOW, ms, BOTH);
  while (c.kind != CardKind::Weather) {
    ms += c.dwellMs;
    c = d.tick(p, k.b.list(), NOW, ms, BOTH);
  }
  k.b.find(VGK)->hk.state = GameState::In;
  p.update(k, NOW, ms + 100);
  TEST_ASSERT_FALSE(cardFits(c, p, BOTH));
  const Card live = d.tick(p, k.b.list(), NOW, ms + 100, BOTH);
  TEST_ASSERT_TRUE(live.kind == CardKind::Live && live.team == VGK);
  // A whole live cycle, breaks included, never shows the weather.
  k.b.find(VGK)->hk.brk = true;
  p.update(k, NOW, ms + 200);
  uint32_t t = ms + 200;
  for (int i = 0; i < 8; i++) {
    const Card x = d.tick(p, k.b.list(), NOW, t, BOTH);
    TEST_ASSERT_TRUE(x.kind != CardKind::Weather && x.kind != CardKind::Forecast);
    t += x.dwellMs;
  }
}

void test_wx_not_in_the_focus_or_a_held_final() {
  static KeptBoard k;
  k = KeptBoard();
  addTeam(k, CHI, GameState::None, NOW + PREGAME_FOCUS_S);
  PhaseTracker p;
  p.update(k, NOW, 1000);
  Card out[MAX_CARDS];
  const CardKind focus[] = {CardKind::Today};
  assertCards(out, buildIdlePlaylist(p, NOW, CHI, out, BOTH), focus, 1, "pre-game focus");

  k = KeptBoard();
  addTeam(k, CHI, GameState::Post).hk.endTs = NOW - 60;
  PhaseTracker q;
  q.update(k, NOW, 1000);
  const CardKind held[] = {CardKind::Final};
  assertCards(out, buildIdlePlaylist(q, NOW, CHI, out, BOTH), held, 1, "held final");
}

// ------------------------------------------------------------------ pixels
void test_wx_icon_kinds() {
  const struct {
    int code;
    WxIcon day, night;
  } cases[] = {{0, WxIcon::Clear, WxIcon::ClearNight},   {1, WxIcon::Clear, WxIcon::ClearNight},
               {2, WxIcon::Partly, WxIcon::PartlyNight}, {3, WxIcon::Cloudy, WxIcon::Cloudy},
               {45, WxIcon::Fog, WxIcon::Fog},           {48, WxIcon::Fog, WxIcon::Fog},
               {51, WxIcon::Drizzle, WxIcon::Drizzle},   {57, WxIcon::Drizzle, WxIcon::Drizzle},
               {61, WxIcon::Rain, WxIcon::Rain},         {67, WxIcon::Rain, WxIcon::Rain},
               {71, WxIcon::Snow, WxIcon::Snow},         {77, WxIcon::Snow, WxIcon::Snow},
               {80, WxIcon::Rain, WxIcon::Rain},         {82, WxIcon::Rain, WxIcon::Rain},
               {85, WxIcon::Snow, WxIcon::Snow},         {86, WxIcon::Snow, WxIcon::Snow},
               {95, WxIcon::Thunder, WxIcon::Thunder},   {99, WxIcon::Thunder, WxIcon::Thunder},
               {4, WxIcon::Cloudy, WxIcon::Cloudy},      {60, WxIcon::Cloudy, WxIcon::Cloudy}};
  for (const auto &c : cases) {
    TEST_ASSERT_EQUAL_INT_MESSAGE((int)c.day, (int)wmoKind(c.code, true), "day");
    TEST_ASSERT_EQUAL_INT_MESSAGE((int)c.night, (int)wmoKind(c.code, false), "night");
  }
}

LocalWx weather(int t, int code, int wind, int feels, int rh, bool day = true) {
  LocalWx w;
  w.have = true;
  w.at = NOW;
  w.temp = (int16_t)t;
  w.code = (uint8_t)code;
  w.day = day;
  w.haveWind = wind >= 0;
  w.wind = (int16_t)wind;
  w.haveFeels = feels != 999;
  w.feels = (int16_t)feels;
  w.haveRh = rh >= 0;
  w.rh = (uint8_t)rh;
  return w;
}

void addDay(LocalWx &w, const char *dow, int hi, int lo, int code, int pop) {
  WxDay &d = w.daily[w.days++];
  strcpy(d.dow, dow);
  d.haveHi = hi != 999;
  d.haveLo = lo != 999;
  d.hi = (int16_t)hi;
  d.lo = (int16_t)lo;
  d.code = (uint8_t)code;
  d.pop = (int8_t)pop;
}

// The card drawn `el` ms into its slot.
const Frame &drawn(CardKind kind, const LocalWx *w, uint32_t el) {
  static Frame f;
  static KeptBoard k;
  static PhaseTracker p;
  static AltTracker alt;
  f.clear(0x123456);
  const uint32_t start = 0xFFFFF000u;   // the slot's pages also work across the millis wrap
  renderCard(f, Card{kind, Team::None, 8000}, k, p, alt, NOW, start + el, start, w);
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

#define ASSERT_CARD(kind, w, el, name) assertPixels(drawn(kind, &w, el), EXPECTED_##name, #name)

void test_wx_weather_now_matches_the_mockups() {
  const LocalWx snow = weather(28, 73, 14, 17, 71);
  ASSERT_CARD(CardKind::Weather, snow, 0, weather_snow);
  ASSERT_CARD(CardKind::Weather, snow, 3999, weather_snow);
  ASSERT_CARD(CardKind::Weather, snow, 4000, weather_snow_p2);
  ASSERT_CARD(CardKind::Weather, snow, 7999, weather_snow_p2);
  ASSERT_CARD(CardKind::Weather, snow, 8000, weather_snow);
  const LocalWx rain = weather(45, 61, -1, 44, 100);
  ASSERT_CARD(CardKind::Weather, rain, 0, weather_rain);
  ASSERT_CARD(CardKind::Weather, rain, 4000, weather_rain_p2);
  const LocalWx sunny = weather(77, 0, 100, 999, -1);
  ASSERT_CARD(CardKind::Weather, sunny, 0, weather_sunny);
  ASSERT_CARD(CardKind::Weather, sunny, 4000, weather_sunny);   // nothing for page 2: page 1 stays
  const LocalWx hot = weather(103, 2, 8, 104, -1);
  ASSERT_CARD(CardKind::Weather, hot, 0, weather_3digit);
  const LocalWx cold = weather(-12, 0, 5, -31, 60, false);
  ASSERT_CARD(CardKind::Weather, cold, 4000, weather_negative);
  const LocalWx chilly = weather(-5, 2, 3, -5, -1, false);
  ASSERT_CARD(CardKind::Weather, chilly, 0, weather_negative1);
  const LocalWx wide = weather(-103, 45, 0, 999, -1);
  ASSERT_CARD(CardKind::Weather, wide, 0, weather_wide);
}

void test_wx_forecast_matches_the_mockups() {
  LocalWx w = weather(28, 73, 14, 17, 71);
  addDay(w, "THU", 31, 22, 73, 70);
  addDay(w, "FRI", 36, 27, 3, 20);
  addDay(w, "SAT", 41, 30, 61, 80);
  ASSERT_CARD(CardKind::Forecast, w, 0, forecast);
  ASSERT_CARD(CardKind::Forecast, w, 4000, forecast_p2);
  ASSERT_CARD(CardKind::Forecast, w, 8000, forecast);

  LocalWx cold = weather(-2, 71, 1, 999, -1);
  addDay(cold, "SUN", -2, -12, 71, 100);
  addDay(cold, "MON", 999, 5, 0, -1);
  addDay(cold, "WED", 101, 78, 95, 5);
  ASSERT_CARD(CardKind::Forecast, cold, 0, forecast_cold);
  ASSERT_CARD(CardKind::Forecast, cold, 4000, forecast_cold_p2);

  LocalWx one = weather(28, 73, 14, 17, 71);
  addDay(one, "THU", 31, 22, 73, -1);
  ASSERT_CARD(CardKind::Forecast, one, 0, forecast_one);
  ASSERT_CARD(CardKind::Forecast, one, 4000, forecast_one);   // no chance known for any day: one page
}

void test_wx_card_without_weather_is_blank() {
  Frame blank;
  blank.clear();
  const LocalWx none;
  for (const CardKind kind : {CardKind::Weather, CardKind::Forecast}) {
    TEST_ASSERT_EQUAL_MEMORY(blank.rgb, drawn(kind, nullptr, 0).rgb, sizeof blank.rgb);
    TEST_ASSERT_EQUAL_MEMORY(blank.rgb, drawn(kind, &none, 0).rgb, sizeof blank.rgb);
  }
}

}  // namespace

void runWeatherTests() {
  RUN_TEST(test_wx_playlist_places_the_cards);
  RUN_TEST(test_wx_playlist_with_a_full_list_fits);
  RUN_TEST(test_wx_board_without_teams);
  RUN_TEST(test_wx_cycle_keeps_the_clock_advancing);
  RUN_TEST(test_wx_card_leaves_at_once);
  RUN_TEST(test_wx_not_in_the_focus_or_a_held_final);
  RUN_TEST(test_wx_icon_kinds);
  RUN_TEST(test_wx_weather_now_matches_the_mockups);
  RUN_TEST(test_wx_forecast_matches_the_mockups);
  RUN_TEST(test_wx_card_without_weather_is_blank);
  RUN_TEST(test_wx_parse_real_reply);
  RUN_TEST(test_wx_parse_odd_values);
  RUN_TEST(test_wx_parse_poll_is_kept_in_range);
  RUN_TEST(test_wx_parse_refuses_what_is_not_a_reply);
  RUN_TEST(test_wx_fresh_for_two_hours);
  RUN_TEST(test_wx_may_fetch_rules);
  RUN_TEST(test_wx_new_place_or_switch_drops_and_refetches);
  RUN_TEST(test_wx_timing_survives_long_uptime);
  RUN_TEST(test_wx_status_line);
  RUN_TEST(test_wx_url);
  RUN_TEST(test_wx_settings_default);
  RUN_TEST(test_wx_settings_place_saved_and_removed);
  RUN_TEST(test_wx_settings_place_refused);
  RUN_TEST(test_wx_settings_damaged_place_loads_as_none);
  RUN_TEST(test_wx_settings_show_reset_and_safe_mode);
  RUN_TEST(test_wx_settings_oversized_keeps_place);
  RUN_TEST(test_wx_settings_log_hides_the_place);
}
