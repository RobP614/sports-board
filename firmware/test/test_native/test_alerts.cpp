// Host tests: weather alerts between games. The switch (model/settings.*), the relay reply and what the board keeps of it
// (model/alerts.*), the two cards (model/director.*), the loop that decides what counts as shown, and the pixels and row
// wrapping (render/cards.*). Registered from test_main.cpp.
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <initializer_list>
#include <string>

#include "../gen/expected_frames.h"
#include "colors.h"
#include "config.h"
#include "model/alerts.h"
#include "model/director.h"
#include "model/localtime.h"
#include "model/mock_session.h"
#include "model/relay_url.h"
#include "model/settings.h"
#include "render/cards.h"

namespace {

constexpr int64_t NOW = 1796605200;   // Sunday 2026-12-06, 8:00 PM Eastern
constexpr Team CHI = Team::NhlChi, VGK = Team::NhlVgk;
constexpr AlertLevel WARN = AlertLevel::Warning, WATCH = AlertLevel::Watch, ADVISORY = AlertLevel::Advisory;

bool load(SettingsDoc &d, const char *j) { return d.load(j, strlen(j)); }
bool patch(SettingsDoc &d, const char *j, SettingsError &e) { return d.patch(j, strlen(j), e); }
std::string text(const SettingsDoc &d) {
  static char buf[SETTINGS_JSON_MAX + 1];
  return std::string(buf, d.toJson(buf, sizeof buf));
}
bool has(const std::string &s, const char *part) { return s.find(part) != std::string::npos; }

Place nyc() {
  Place p;
  strcpy(p.zip, "10001");
  strcpy(p.name, "New York, NY");
  p.lat = 4071;
  p.lon = -7401;
  return p;
}

Alert mk(const char *id, const char *event, AlertLevel level, int64_t until = NOW + 7200, int64_t from = NOW - 600) {
  Alert a;
  snprintf(a.id, sizeof a.id, "%s", id);
  snprintf(a.event, sizeof a.event, "%s", event);
  a.level = level;
  a.from = from;
  a.until = until;
  return a;
}
const Alert STORM = mk("KOKX.WS.W.0008", "WINTER STORM WARNING", WARN);
const Alert WIND = mk("KOKX.WI.Y.0002", "WIND ADVISORY", ADVISORY);
const Alert FLOOD = mk("KOKX.FA.A.0001", "FLOOD WATCH", WATCH);

AlertsReply reply(std::initializer_list<Alert> alerts, int64_t at = NOW - 40) {
  AlertsReply r;
  r.known = true;
  r.at = at;
  for (const Alert &a : alerts) r.list.a[r.list.n++] = a;
  return r;
}

void give(AlertKeeper &k, const AlertsReply &r, uint32_t ms = 1000) { k.done(k.generation(), true, r, ms); }

// ------------------------------------------------------------------ settings
void test_al_settings() {
  SettingsDoc d;
  SettingsError e;
  TEST_ASSERT_TRUE(d.get().alertsShow);
  TEST_ASSERT_TRUE(has(text(d), "\"sky\":{\"show\":true},\"alerts\":{\"show\":true}"));
  // A document saved before there were alerts loads with them on.
  TEST_ASSERT_TRUE(load(d, "{\"v\":1,\"weather\":{\"show\":false},\"sky\":{\"show\":false}}"));
  TEST_ASSERT_TRUE(d.get().alertsShow);
  TEST_ASSERT_TRUE(has(text(d), "\"alerts\":{\"show\":true}"));
  // Independent of the other two.
  TEST_ASSERT_TRUE(patch(d, "{\"alerts\":{\"show\":false}}", e));
  TEST_ASSERT_FALSE(d.get().alertsShow);
  TEST_ASSERT_TRUE(patch(d, "{\"weather\":{\"show\":true},\"sky\":{\"show\":true}}", e));
  TEST_ASSERT_FALSE(d.get().alertsShow);
  SettingsDoc again;
  TEST_ASSERT_TRUE(load(again, text(d).c_str()));
  TEST_ASSERT_FALSE(again.get().alertsShow);
  TEST_ASSERT_FALSE(patch(d, "{\"alerts\":{\"show\":\"on\"}}", e));
  TEST_ASSERT_EQUAL_STRING("alerts.show", e.key);
  TEST_ASSERT_TRUE(safeModeSettings(d.get()).alertsShow);   // the default; safe mode has no place, so nothing shows
  d.reset();
  TEST_ASSERT_TRUE(d.get().alertsShow);
}

// ------------------------------------------------------------------ the reply
const char REPLY[] =
    "{\"v\":1,\"ts\":1796605200,\"poll\":120,\"at\":1796605160,\"alerts\":["
    "{\"id\":\"KOKX.WS.W.0008\",\"event\":\"WINTER STORM WARNING\",\"level\":\"warning\",\"fast\":false,"
    "\"from\":1796601600,\"until\":1796688000},"
    "{\"id\":\"KOKX.SV.W.0001\",\"event\":\"SEVERE THUNDERSTORM WARNING\",\"level\":\"warning\",\"fast\":true,"
    "\"from\":1796605000,\"until\":0},"
    "{\"id\":\"Air Stagnation Advisory\",\"event\":\"AIR STAGNATION ADVISORY\",\"level\":\"advisory\"}]}";

bool parse(const char *j, AlertsReply &r) { return parseAlerts(j, strlen(j), r); }

void test_al_parse_reply() {
  AlertsReply r;
  TEST_ASSERT_TRUE(parse(REPLY, r));
  TEST_ASSERT_EQUAL_INT(120, r.pollS);
  TEST_ASSERT_TRUE(r.known);
  TEST_ASSERT_EQUAL_INT64(1796605160, r.at);
  TEST_ASSERT_EQUAL_INT(3, r.list.n);
  const Alert &a = r.list.a[0];
  TEST_ASSERT_EQUAL_STRING("KOKX.WS.W.0008", a.id);
  TEST_ASSERT_EQUAL_STRING("WINTER STORM WARNING", a.event);
  TEST_ASSERT_EQUAL_INT((int)WARN, (int)a.level);
  TEST_ASSERT_FALSE(a.fast);
  TEST_ASSERT_EQUAL_INT64(1796601600, a.from);
  TEST_ASSERT_EQUAL_INT64(1796688000, a.until);
  TEST_ASSERT_TRUE(r.list.a[1].fast);
  TEST_ASSERT_EQUAL_INT64(0, r.list.a[1].until);
  TEST_ASSERT_EQUAL_INT((int)ADVISORY, (int)r.list.a[2].level);
  TEST_ASSERT_EQUAL_INT64(0, r.list.a[2].from);
}

void test_al_parse_none_unknown_and_poll() {
  AlertsReply r;
  TEST_ASSERT_TRUE(parse("{\"v\":1,\"at\":5,\"alerts\":[]}", r));
  TEST_ASSERT_TRUE(r.known);
  TEST_ASSERT_EQUAL_INT(0, r.list.n);
  TEST_ASSERT_EQUAL_INT(120, r.pollS);
  TEST_ASSERT_TRUE(parse("{\"v\":1,\"poll\":300,\"at\":0,\"alerts\":null}", r));
  TEST_ASSERT_FALSE(r.known);
  TEST_ASSERT_EQUAL_INT(300, r.pollS);
  const struct {
    const char *poll;
    int want;
  } cases[] = {{"0", 60}, {"59", 60}, {"60", 60}, {"600", 600}, {"3600", 600}, {"-1", 120}, {"\"60\"", 120}};
  for (const auto &c : cases) {
    char j[80];
    snprintf(j, sizeof j, "{\"v\":1,\"poll\":%s,\"at\":5,\"alerts\":[]}", c.poll);
    TEST_ASSERT_TRUE_MESSAGE(parse(j, r), c.poll);
    TEST_ASSERT_EQUAL_INT_MESSAGE(c.want, r.pollS, c.poll);
  }
}

void test_al_parse_odd_entries() {
  AlertsReply r;
  // No id, no event, an unknown level, not an object, and a repeated id are left out; at most three are kept.
  TEST_ASSERT_TRUE(parse(
      "{\"v\":1,\"at\":5,\"x\":1,\"alerts\":[{\"event\":\"A WARNING\",\"level\":\"warning\"},"
      "{\"id\":\"b\",\"level\":\"warning\"},{\"id\":\"c\",\"event\":\"C STATEMENT\",\"level\":\"statement\"},7,"
      "{\"id\":\"\",\"event\":\"D WATCH\",\"level\":\"watch\"},"
      "{\"id\":\"e\",\"event\":\"E WATCH\",\"level\":\"watch\",\"from\":\"5\",\"until\":null,\"fast\":1,\"y\":{}},"
      "{\"id\":\"e\",\"event\":\"E AGAIN WATCH\",\"level\":\"watch\"},"
      "{\"id\":\"f\",\"event\":\"F WATCH\",\"level\":\"watch\",\"from\":-3,\"until\":-3},"
      "{\"id\":\"g\",\"event\":\"G WATCH\",\"level\":\"watch\"},{\"id\":\"h\",\"event\":\"H WATCH\",\"level\":\"watch\"}]}",
      r));
  TEST_ASSERT_EQUAL_INT(3, r.list.n);
  TEST_ASSERT_EQUAL_STRING("e", r.list.a[0].id);
  TEST_ASSERT_EQUAL_STRING("E WATCH", r.list.a[0].event);
  TEST_ASSERT_EQUAL_INT64(0, r.list.a[0].from);
  TEST_ASSERT_EQUAL_INT64(0, r.list.a[0].until);
  TEST_ASSERT_FALSE(r.list.a[0].fast);
  TEST_ASSERT_EQUAL_STRING("f", r.list.a[1].id);
  TEST_ASSERT_EQUAL_INT64(0, r.list.a[1].until);
  TEST_ASSERT_EQUAL_STRING("g", r.list.a[2].id);
  // Too long a name is cut, the same way every time.
  const std::string lng(80, 'A');
  const std::string j = "{\"v\":1,\"at\":5,\"alerts\":[{\"id\":\"" + lng + "\",\"event\":\"" + lng + "\",\"level\":\"watch\"}]}";
  TEST_ASSERT_TRUE(parse(j.c_str(), r));
  TEST_ASSERT_EQUAL_INT(40, (int)strlen(r.list.a[0].id));
  TEST_ASSERT_EQUAL_INT(40, (int)strlen(r.list.a[0].event));
}

void test_al_parse_refuses_what_is_not_a_reply() {
  const char *bad[] = {"", "{", "[]", "5", "null", "{}", "{\"error\":\"x\"}", "{\"v\":2,\"alerts\":null}",
                       "{\"v\":1}", "{\"v\":1,\"at\":5}", "{\"v\":1,\"at\":5,\"alerts\":5}",
                       "{\"v\":1,\"at\":5,\"alerts\":{}}", "{\"v\":1,\"alerts\":[]}", "{\"v\":1,\"at\":0,\"alerts\":[]}",
                       "{\"v\":1,\"at\":\"5\",\"alerts\":[]}"};
  for (const char *j : bad) {
    AlertsReply r;
    r.pollS = 1234;
    TEST_ASSERT_FALSE_MESSAGE(parse(j, r), j);
    TEST_ASSERT_EQUAL_INT_MESSAGE(1234, r.pollS, j);
  }
  AlertsReply r;
  TEST_ASSERT_FALSE(parseAlerts(nullptr, 0, r));
  std::string big(REPLY);
  big.insert(big.size() - 1, ",\"pad\":\"" + std::string(ALERT_BODY_MAX, 'x') + "\"");
  TEST_ASSERT_FALSE(parse(big.c_str(), r));
  for (size_t n = 0; n < strlen(REPLY); n++) TEST_ASSERT_FALSE(parseAlerts(REPLY, n, r));
}

// ------------------------------------------------------------------ when to ask
void test_al_may_fetch_rules() {
  AlertKeeper k;
  const AlertsReply r = reply({STORM});
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, false, 1000));   // no place
  k.set(nyc(), false);
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, false, 1000));   // switched off
  k.set(nyc(), true);
  TEST_ASSERT_FALSE(k.mayFetch(false, false, false, false, 1000));  // the last score poll was not good
  TEST_ASSERT_FALSE(k.mayFetch(true, true, false, false, 1000));    // a mock
  TEST_ASSERT_TRUE(k.mayFetch(true, false, false, false, 1000));    // at once
  k.done(k.generation(), true, r, 1000);
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, false, 1000 + 119999));
  TEST_ASSERT_TRUE(k.mayFetch(true, false, false, false, 1000 + 120000));
  AlertList l;
  k.done(k.generation(), false, AlertsReply(), 200000);   // a failure: the alerts stay, again in 2 min
  TEST_ASSERT_TRUE(k.active(l, NOW));
  TEST_ASSERT_EQUAL_INT(1, l.n);
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, false, 200000 + 119999));
  TEST_ASSERT_TRUE(k.mayFetch(true, false, false, false, 200000 + 120000));
  AlertsReply unknown;
  unknown.pollS = 600;
  k.done(k.generation(), true, unknown, 400000);   // "alerts": null: they stay
  TEST_ASSERT_TRUE(k.active(l, NOW));
  TEST_ASSERT_EQUAL_INT(1, l.n);
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, false, 400000 + 599999));
  k.set(nyc(), true);   // the same settings again change nothing
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, false, 400000 + 599999));
  k.done(k.generation(), true, reply({}), 2000000);   // "[]": none
  TEST_ASSERT_TRUE(k.active(l, NOW));
  TEST_ASSERT_EQUAL_INT(0, l.n);
}

// While a game is live only in the pass where the score poll has just succeeded; a game ending asks nothing extra.
void test_al_fetch_while_live() {
  AlertKeeper k;
  k.set(nyc(), true);
  TEST_ASSERT_FALSE(k.mayFetch(true, false, true, false, 1000));   // due, but the next score poll may be about to start
  TEST_ASSERT_FALSE(k.mayFetch(false, false, true, false, 1000));
  TEST_ASSERT_TRUE(k.mayFetch(true, false, true, true, 1000));
  TEST_ASSERT_FALSE(k.mayFetch(true, true, true, true, 1000));     // a mock never fetches
  k.done(k.generation(), true, reply({}), 1000);
  TEST_ASSERT_FALSE(k.mayFetch(true, false, true, true, 1000 + 119999));
  TEST_ASSERT_TRUE(k.mayFetch(true, false, true, true, 1000 + 120000));
  k.done(k.generation(), false, AlertsReply(), 200000);
  TEST_ASSERT_FALSE(k.mayFetch(true, false, true, true, 200000 + 119999));
  TEST_ASSERT_TRUE(k.mayFetch(true, false, true, true, 200000 + 120000));
  k.done(k.generation(), true, reply({}), 400000);
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, true, 401000));   // the game ended: what is kept is fresh
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, false, 401000));
}

void test_al_new_place_or_switch_drops_and_refetches() {
  AlertKeeper k;
  k.set(nyc(), true);
  give(k, reply({STORM}));
  const uint32_t asked = k.generation();
  Place other = nyc();
  strcpy(other.zip, "99999");
  other.lat = 3000;
  k.set(other, true);
  TEST_ASSERT_FALSE(k.have());   // at once
  TEST_ASSERT_TRUE(k.mayFetch(true, false, false, false, 1001));
  TEST_ASSERT_EQUAL_INT(3000, k.lat());
  TEST_ASSERT_EQUAL_INT(-7401, k.lon());
  k.done(asked, true, reply({STORM}), 2000);   // the reply for the old place is dropped
  TEST_ASSERT_FALSE(k.have());
  TEST_ASSERT_TRUE(k.mayFetch(true, false, false, false, 2001));
  give(k, reply({STORM}), 3000);
  k.set(other, false);
  TEST_ASSERT_FALSE(k.have());
  k.set(other, true);
  TEST_ASSERT_TRUE(k.mayFetch(true, false, false, false, 3001));   // switched on: at once
  give(k, reply({STORM}), 4000);
  k.set(Place(), true);
  TEST_ASSERT_FALSE(k.have());
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, false, 4001));
}

// millis() passes 2^31 after 24.9 days and starts again at 0 after 49.7.
void test_al_timing_survives_long_uptime() {
  for (const uint32_t t : {0x7FFFFF00u, 0xFFFFFF00u}) {
    AlertKeeper k;
    k.set(nyc(), true);
    TEST_ASSERT_TRUE(k.mayFetch(true, false, false, false, t));
    give(k, reply({STORM}), t);
    TEST_ASSERT_FALSE(k.mayFetch(true, false, false, false, t + 1000));
    TEST_ASSERT_TRUE(k.mayFetch(true, false, false, false, t + 120000));
    TEST_ASSERT_TRUE(k.mayFetch(true, false, false, false, t + 120000 + 0x80000000u));   // stays due until someone acts
    AlertView v;
    TEST_ASSERT_TRUE(k.toggleSamples(NOW, t) == SampleToggle::RealAlert);   // STORM has not been shown
    k.seen(STORM.id, t);
    TEST_ASSERT_TRUE(k.toggleSamples(NOW, t) == SampleToggle::Started);
    k.view(v, NOW, t + ALERT_SAMPLE_MS - 1);
    TEST_ASSERT_TRUE(k.sampling());
    k.view(v, NOW, t + ALERT_SAMPLE_MS);
    TEST_ASSERT_FALSE(k.sampling());
  }
}

// ------------------------------------------------------------------ what is on, and what is new
void test_al_alerts_leave_at_until_and_after_twenty_minutes() {
  AlertKeeper k;
  k.set(nyc(), true);
  AlertView v;
  k.view(v, NOW, 1000);
  TEST_ASSERT_EQUAL_INT(0, v.n);
  give(k, reply({mk("a", "A WARNING", WARN, NOW + 100), mk("b", "B WATCH", WATCH, 0)}, NOW));
  k.view(v, NOW + 99, 1000);
  TEST_ASSERT_EQUAL_INT(2, v.n);
  k.view(v, NOW + 100, 1000);
  TEST_ASSERT_EQUAL_INT(1, v.n);
  TEST_ASSERT_EQUAL_STRING("b", v.a[0].id);
  k.view(v, NOW + ALERT_MAX_AGE_S, 1000);
  TEST_ASSERT_EQUAL_INT(1, v.n);
  k.view(v, NOW + ALERT_MAX_AGE_S + 1, 1000);
  TEST_ASSERT_EQUAL_INT(0, v.n);
  k.view(v, NOW - ALERT_AHEAD_MAX_S, 1000);
  TEST_ASSERT_EQUAL_INT(2, v.n);
  k.view(v, NOW - ALERT_AHEAD_MAX_S - 1, 1000);
  TEST_ASSERT_EQUAL_INT(0, v.n);
  k.view(v, 0, 1000);   // no clock
  TEST_ASSERT_EQUAL_INT(0, v.n);
}

void test_al_new_until_seen_by_id() {
  AlertKeeper k;
  k.set(nyc(), true);
  AlertView v;
  give(k, reply({STORM, WIND}));
  k.view(v, NOW, 1000);
  TEST_ASSERT_EQUAL_INT(2, v.newCount());
  k.seen(WIND.id, 1000);
  k.view(v, NOW, 1000);
  TEST_ASSERT_TRUE(v.isNew[0]);
  TEST_ASSERT_FALSE(v.isNew[1]);
  // The list moved on under the card: the id still finds its alert.
  give(k, reply({FLOOD, STORM, WIND}));
  k.seen(STORM.id, 1000);
  k.view(v, NOW, 1000);
  TEST_ASSERT_TRUE(v.isNew[0]);
  TEST_ASSERT_FALSE(v.isNew[1]);
  TEST_ASSERT_FALSE(v.isNew[2]);
  // An update under the same id changes in place and is not new.
  Alert later = STORM;
  later.until = NOW + 30000;
  snprintf(later.event, sizeof later.event, "BLIZZARD WARNING");
  give(k, reply({later}));
  k.view(v, NOW, 1000);
  TEST_ASSERT_EQUAL_INT(0, v.newCount());
  TEST_ASSERT_EQUAL_INT64(NOW + 30000, v.a[0].until);
  TEST_ASSERT_EQUAL_STRING("BLIZZARD WARNING", v.a[0].event);
  // Removed from the place and back: still not new.
  k.set(Place(), true);
  k.set(nyc(), true);
  give(k, reply({STORM}));
  k.view(v, NOW, 1000);
  TEST_ASSERT_EQUAL_INT(0, v.newCount());
}

void test_al_sixteen_ids_are_remembered() {
  AlertKeeper k;
  k.set(nyc(), true);
  char id[8];
  for (int i = 0; i < ALERT_SEEN_MAX; i++) {
    snprintf(id, sizeof id, "id%d", i);
    k.seen(id, 1000);
    k.seen(id, 1000);   // shown twice takes one place
  }
  AlertView v;
  give(k, reply({mk("id0", "A WATCH", WATCH), mk("id15", "B WATCH", WATCH)}));
  k.view(v, NOW, 1000);
  TEST_ASSERT_EQUAL_INT(0, v.newCount());
  k.seen("one more", 1000);
  k.view(v, NOW, 1000);
  TEST_ASSERT_TRUE(v.isNew[0]);    // the oldest made room
  TEST_ASSERT_FALSE(v.isNew[1]);
}

// ------------------------------------------------------------------ samples (serial A)
void test_al_samples() {
  AlertKeeper k;   // no place: the samples work without one
  AlertView v;
  TEST_ASSERT_TRUE(k.toggleSamples(0, 1000) == SampleToggle::NoClock);
  TEST_ASSERT_FALSE(k.sampling());
  TEST_ASSERT_TRUE(k.toggleSamples(NOW, 1000) == SampleToggle::Started);
  k.view(v, NOW, 1000);
  TEST_ASSERT_EQUAL_INT(3, v.n);
  TEST_ASSERT_EQUAL_INT(3, v.newCount());
  TEST_ASSERT_EQUAL_STRING("TEST STORM WARNING", v.a[0].event);
  TEST_ASSERT_EQUAL_STRING("TEST STORM WATCH", v.a[1].event);
  TEST_ASSERT_EQUAL_STRING("TEST WIND ADVISORY", v.a[2].event);
  TEST_ASSERT_EQUAL_INT((int)WARN, (int)v.a[0].level);
  TEST_ASSERT_EQUAL_INT((int)WATCH, (int)v.a[1].level);
  TEST_ASSERT_EQUAL_INT((int)ADVISORY, (int)v.a[2].level);
  TEST_ASSERT_TRUE(v.a[0].until > NOW + 180);
  TEST_ASSERT_TRUE(v.a[1].from > NOW + 180);   // shows FROM
  TEST_ASSERT_EQUAL_INT64(0, v.a[2].until);    // shows FURTHER NOTICE
  for (int i = 0; i < 3; i++) k.seen(v.a[i].id, 1000);
  k.view(v, NOW + 1, 2000);
  TEST_ASSERT_EQUAL_INT(3, v.n);
  TEST_ASSERT_EQUAL_INT(0, v.newCount());
  TEST_ASSERT_TRUE(k.toggleSamples(NOW + 1, 3000) == SampleToggle::Ended);
  k.view(v, NOW + 1, 3000);
  TEST_ASSERT_EQUAL_INT(0, v.n);
  TEST_ASSERT_TRUE(k.toggleSamples(NOW, 4000) == SampleToggle::Started);
  k.view(v, NOW, 4000);
  TEST_ASSERT_EQUAL_INT(3, v.newCount());   // new again
  k.view(v, NOW, 4000 + ALERT_SAMPLE_MS);
  TEST_ASSERT_FALSE(k.sampling());
  TEST_ASSERT_EQUAL_INT(0, v.n);
}

void test_al_samples_keep_the_real_alerts_aside() {
  AlertKeeper k;
  k.set(nyc(), true);
  give(k, reply({STORM}));
  k.seen(STORM.id, 1000);
  AlertView v;
  TEST_ASSERT_TRUE(k.toggleSamples(NOW, 1000) == SampleToggle::Started);
  k.view(v, NOW, 1000);
  TEST_ASSERT_EQUAL_INT(3, v.n);
  TEST_ASSERT_TRUE(has(v.a[0].event, "TEST"));
  give(k, reply({STORM}), 2000);   // fetched as usual, and a known one does not end them
  k.view(v, NOW, 2000);
  TEST_ASSERT_TRUE(k.sampling());
  give(k, reply({STORM, WIND}), 3000);   // a real new one does
  k.view(v, NOW, 3000);
  TEST_ASSERT_FALSE(k.sampling());
  TEST_ASSERT_EQUAL_INT(2, v.n);
  TEST_ASSERT_EQUAL_STRING(STORM.id, v.a[0].id);
  TEST_ASSERT_TRUE(v.isNew[1]);   // not marked seen meanwhile
  TEST_ASSERT_TRUE(k.toggleSamples(NOW, 4000) == SampleToggle::RealAlert);
  TEST_ASSERT_FALSE(k.sampling());
}

void test_al_status_line() {
  char line[100];
  AlertKeeper k;
  alertStatusLine(line, sizeof line, k, NOW, 1000);
  TEST_ASSERT_EQUAL_STRING("alerts: none (no ZIP code saved)", line);
  k.set(nyc(), false);
  alertStatusLine(line, sizeof line, k, NOW, 1000);
  TEST_ASSERT_EQUAL_STRING("alerts: none (switched off)", line);
  k.set(nyc(), true);
  alertStatusLine(line, sizeof line, k, NOW, 1000);
  TEST_ASSERT_EQUAL_STRING("alerts: none (nothing from the relay) next=0s", line);
  give(k, reply({STORM, WIND}, NOW - 40));
  alertStatusLine(line, sizeof line, k, NOW, 41000);
  TEST_ASSERT_EQUAL_STRING("alerts: 1 warning 0 watch 1 advisory age=40s next=80s", line);
  alertStatusLine(line, sizeof line, k, 0, 41000);
  TEST_ASSERT_EQUAL_STRING("alerts: none (the clock is not set) next=80s", line);
  alertStatusLine(line, sizeof line, k, NOW + 1300, 41000);
  TEST_ASSERT_EQUAL_STRING("alerts: none (too old to show) age=1340s next=80s", line);
  k.seen(STORM.id, 1000);
  k.seen(WIND.id, 1000);
  k.toggleSamples(NOW, 1000);
  alertStatusLine(line, sizeof line, k, NOW, 41000);
  TEST_ASSERT_EQUAL_STRING("alerts: showing samples (A ends them)", line);
}

void test_al_url() {
  char u[128];
  alertsUrl(u, sizeof u, "https://r.example", 4071, -7401);
  TEST_ASSERT_EQUAL_STRING("https://r.example/v2/alerts?lat=40.71&lon=-74.01", u);
  alertsUrl(u, sizeof u, "", -5, 18000);
  TEST_ASSERT_EQUAL_STRING("/v2/alerts?lat=-0.05&lon=180.00", u);
}

// ------------------------------------------------------------------ the cards in the rotation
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

IdleExtras extras(int alerts, int alertsNew, bool all = false) {
  IdleExtras x;
  x.weather = x.forecast = x.sky = all;
  x.alerts = (uint8_t)alerts;
  x.alertsNew = (uint8_t)alertsNew;
  x.alertNewMs = alertsNew > 2 ? alertsNew * IDLE_ALERT_MS : ALERT_NEW_MIN_MS;
  return x;
}

void test_al_playlist_places_the_cards() {
  static KeptBoard k;
  k = KeptBoard();
  addTeam(k, CHI, GameState::None);
  PhaseTracker p;
  p.update(k, NOW, 1000);
  Card out[MAX_CARDS];
  const CardKind inTurn[] = {CardKind::Next,   CardKind::Alert, CardKind::Weather,
                             CardKind::Forecast, CardKind::Sky,  CardKind::Clock};
  assertCards(out, buildIdlePlaylist(p, NOW, CHI, out, extras(2, 0, true)), inTurn, 6, "in turn");
  TEST_ASSERT_TRUE(out[1].team == Team::None);
  TEST_ASSERT_EQUAL_UINT32(16000, out[1].dwellMs);
  buildIdlePlaylist(p, NOW, CHI, out, extras(1, 0));
  TEST_ASSERT_EQUAL_UINT32(8000, out[1].dwellMs);
  const CardKind takeover[] = {CardKind::AlertNew};
  const struct {
    int fresh;
    uint32_t dwell;
  } cases[] = {{1, 16000}, {2, 16000}, {3, 24000}};
  for (const auto &c : cases) {
    assertCards(out, buildIdlePlaylist(p, NOW, CHI, out, extras(3, c.fresh, true)), takeover, 1, "new");
    TEST_ASSERT_TRUE(out[0].team == Team::None);
    TEST_ASSERT_EQUAL_UINT32(c.dwell, out[0].dwellMs);
  }
}

void test_al_playlist_focus_held_final_and_full_list() {
  static KeptBoard k;
  k = KeptBoard();
  addTeam(k, CHI, GameState::None, NOW + PREGAME_FOCUS_S);
  PhaseTracker p;
  p.update(k, NOW, 1000);
  Card out[MAX_CARDS + 1];
  const CardKind focus[] = {CardKind::Today, CardKind::Alert};
  assertCards(out, buildIdlePlaylist(p, NOW, CHI, out, extras(1, 0, true)), focus, 2, "pre-game focus");
  const CardKind takeover[] = {CardKind::AlertNew};
  assertCards(out, buildIdlePlaylist(p, NOW, CHI, out, extras(1, 1)), takeover, 1, "new, in the focus");

  k = KeptBoard();
  addTeam(k, CHI, GameState::Post).hk.endTs = NOW - 60;
  PhaseTracker q;
  q.update(k, NOW, 1000);
  const CardKind held[] = {CardKind::Final};
  assertCards(out, buildIdlePlaylist(q, NOW, CHI, out, extras(2, 0, true)), held, 1, "not in a held final");
  assertCards(out, buildIdlePlaylist(q, NOW, CHI, out, extras(2, 1)), takeover, 1, "new, over a held final");

  k = KeptBoard();
  const Team six[] = {CHI, VGK, Team::NhlUta, Team::NhlLak, Team::NhlTbl, Team::NhlFla};
  for (Team t : six) addTeam(k, t, GameState::None);
  PhaseTracker r;
  r.update(k, NOW, 1000);
  out[MAX_CARDS].kind = CardKind::Peek;   // a guard
  TEST_ASSERT_EQUAL_INT(MAX_CARDS, buildIdlePlaylist(r, NOW, CHI, out, extras(3, 0, true)));
  TEST_ASSERT_EQUAL_INT(MAX_TEAMS + 5, MAX_CARDS);
  TEST_ASSERT_TRUE(out[MAX_CARDS - 1].kind == CardKind::Clock);
  TEST_ASSERT_TRUE(out[MAX_CARDS].kind == CardKind::Peek);
}

void test_al_a_new_alert_is_a_boundary_at_once() {
  static KeptBoard k;
  k = KeptBoard();
  addTeam(k, CHI, GameState::None);
  addTeam(k, VGK, GameState::None, NOW + 3 * 86400);
  PhaseTracker p;
  p.update(k, NOW, 1000);
  // From every card of the cycle, and the rotation then starts from its top with the same clock team.
  for (const CardKind at : {CardKind::Next, CardKind::Weather, CardKind::Forecast, CardKind::Sky, CardKind::Clock}) {
    Director d;
    uint32_t ms = 1000;
    Card c = d.tick(p, k.b.list(), NOW, ms, extras(0, 0, true));
    while (c.kind != at) {
      ms += c.dwellMs;
      c = d.tick(p, k.b.list(), NOW, ms, extras(0, 0, true));
    }
    const Team clock = d.clockTeam();
    ms += 100;
    c = d.tick(p, k.b.list(), NOW, ms, extras(1, 1, true));
    TEST_ASSERT_EQUAL_INT((int)CardKind::AlertNew, (int)c.kind);
    TEST_ASSERT_EQUAL_UINT32(ms, d.cardStartMs());
    TEST_ASSERT_TRUE(d.featured() == Team::None);
    TEST_ASSERT_FALSE(d.isFeatured(CHI));
    c = d.tick(p, k.b.list(), NOW, ms + 15999, extras(1, 1, true));
    TEST_ASSERT_EQUAL_INT((int)CardKind::AlertNew, (int)c.kind);
    TEST_ASSERT_EQUAL_UINT32(ms, d.cardStartMs());
    c = d.tick(p, k.b.list(), NOW, ms + 16000, extras(1, 0, true));
    TEST_ASSERT_EQUAL_INT((int)CardKind::Next, (int)c.kind);
    TEST_ASSERT_TRUE(c.team == CHI);
    TEST_ASSERT_TRUE(d.clockTeam() == clock);
  }
  // A board whose only card is the clock: the takeover does not move its team on either.
  k = KeptBoard();
  addTeam(k, CHI, GameState::None, NOW + 40 * 86400);
  addTeam(k, VGK, GameState::None, NOW + 41 * 86400);
  PhaseTracker q;
  q.update(k, NOW, 1000);
  Director d;
  d.tick(q, k.b.list(), NOW, 1000, extras(0, 0));
  const Team clock = d.clockTeam();
  d.tick(q, k.b.list(), NOW, 2000, extras(1, 1));
  const Card c = d.tick(q, k.b.list(), NOW, 18000, extras(0, 0));
  TEST_ASSERT_EQUAL_INT((int)CardKind::Clock, (int)c.kind);
  TEST_ASSERT_TRUE(c.team == clock);
}

void test_al_over_a_held_final_which_then_goes_on() {
  static KeptBoard k;
  k = KeptBoard();
  addTeam(k, CHI, GameState::Post).hk.endTs = NOW - 60;
  PhaseTracker p;
  p.update(k, NOW, 1000);
  Director d;
  uint32_t ms = 1000;
  Card c = d.tick(p, k.b.list(), NOW, ms, extras(0, 0));
  TEST_ASSERT_EQUAL_INT((int)CardKind::Final, (int)c.kind);
  const uint32_t left = c.dwellMs;
  TEST_ASSERT_EQUAL_UINT32((FINAL_HOLD_LOSS_S - 60) * 1000, left);
  ms += 5000;
  p.update(k, NOW + 5, ms);
  c = d.tick(p, k.b.list(), NOW + 5, ms, extras(1, 1));
  TEST_ASSERT_EQUAL_INT((int)CardKind::AlertNew, (int)c.kind);
  ms += 16000;
  p.update(k, NOW + 21, ms);
  c = d.tick(p, k.b.list(), NOW + 21, ms, extras(1, 0));
  TEST_ASSERT_EQUAL_INT((int)CardKind::Final, (int)c.kind);
  TEST_ASSERT_UINT32_WITHIN(1000, left - 21000, c.dwellMs);   // what is left of it, alone
  c = d.tick(p, k.b.list(), NOW + 30, ms + 9000, extras(1, 0));
  TEST_ASSERT_EQUAL_INT((int)CardKind::Final, (int)c.kind);
  // The hold ends while the alert card is up: the rotation from its top, the final's normal card first.
  d.tick(p, k.b.list(), NOW + 30, ms + 10000, extras(1, 1));
  ms += 26000;
  const int64_t after = NOW + FINAL_HOLD_LOSS_S;
  p.update(k, after, ms);
  c = d.tick(p, k.b.list(), after, ms, extras(1, 0));
  TEST_ASSERT_EQUAL_INT((int)CardKind::Final, (int)c.kind);
  TEST_ASSERT_EQUAL_UINT32(IDLE_FINAL_MS, c.dwellMs);
  ms += c.dwellMs;
  p.update(k, after + 10, ms);
  c = d.tick(p, k.b.list(), after + 10, ms, extras(1, 0));
  TEST_ASSERT_EQUAL_INT((int)CardKind::Alert, (int)c.kind);
}

void test_al_cards_leave_at_once() {
  static KeptBoard k;
  k = KeptBoard();
  addTeam(k, CHI, GameState::None);
  addTeam(k, VGK, GameState::None, NOW + 3 * 86400);
  PhaseTracker p;
  p.update(k, NOW, 1000);
  for (const CardKind kind : {CardKind::Alert, CardKind::AlertNew}) {
    const IdleExtras on = extras(1, kind == CardKind::AlertNew ? 1 : 0);
    const Card c{kind, Team::None, 8000};
    TEST_ASSERT_TRUE(cardFits(c, p, on));
    TEST_ASSERT_FALSE(cardFits(c, p));   // the last alert ended
    IdleExtras over = on;
    over.alertOver = true;
    TEST_ASSERT_FALSE(cardFits(c, p, over));
  }
  // The in-turn card never shows over a game in play; in a break it may. The takeover may show over either.
  static KeptBoard g;
  g = KeptBoard();
  addTeam(g, CHI, GameState::In);
  PhaseTracker live;
  live.update(g, NOW, 1000);
  TEST_ASSERT_FALSE(cardFits({CardKind::Alert, Team::None, 8000}, live, extras(1, 0)));
  TEST_ASSERT_TRUE(cardFits({CardKind::AlertNew, Team::None, 8000}, live, extras(1, 1)));
  g.b.blocks[0].hk.brk = true;
  live.update(g, NOW, 1100);
  TEST_ASSERT_TRUE(cardFits({CardKind::Alert, Team::None, 8000}, live, extras(1, 0)));
}

// ------------------------------------------------------------------ the loop: what is shown, and what counts as seen
// What a pass of the loop says about each new card: "kind team dwell(s) featured;".
const Team SIX[] = {CHI, VGK, Team::NhlUta, Team::NhlLak, Team::NhlTbl, Team::NhlFla};
struct Trace {
  std::string s;
  uint32_t start = 0;
  void note(const Card &c, uint32_t startMs, Team f) {
    if (startMs == start) return;
    start = startMs;
    char b[32];
    snprintf(b, sizeof b, "%c%d.%u.%d;", "-LPFTANCWXSaA"[(int)c.kind], c.team == Team::None ? 9 : teamAt(c.team),
             (unsigned)(c.dwellMs / 1000), f == Team::None ? 9 : teamAt(f));
    // A lone game in play restarts its card every second: once is enough.
    if (s.size() < strlen(b) || s.compare(s.size() - strlen(b), std::string::npos, b)) s += b;
  }
  static int teamAt(Team t) {
    for (int i = 0; i < 6; i++)
      if (SIX[i] == t) return i;
    return 8;
  }
};

// The display loop's order (main.cpp): finished, view, update, offer, tick, card.
struct Sim {
  KeptBoard k;
  PhaseTracker p;
  Director d;
  AlertKeeper keeper;
  AlertShow show;
  AlertScreen screen;
  AlertView v;
  Card card;
  Trace trace;
  uint32_t ms = 1000;
  int64_t now = NOW;
  bool screenFree = true;   // nothing else is on the panel (main.cpp's answer from the pass before)
  bool animating = false;   // an animation is on
  bool mock = false;
  int newCards = 0;         // new-alert slots started

  explicit Sim(uint32_t at = 1000) : ms(at) {
    addTeam(k, CHI, GameState::None);
    keeper.set(nyc(), true);
  }
  void pass() {
    for (int i = 0; i < k.b.n; i++)
      if (k.b.blocks[i].hk.state == GameState::In) k.freshMs[i] = ms;   // polled: never stale
    p.update(k, now, ms);
    const bool live = p.anyLive();
    const bool free = screen.free(!screenFree, animating, live, ms);
    if (show.finished(ms, live, free)) {
      const AlertList l = show.listed();
      for (int i = 0; i < l.n; i++) keeper.seen(l.a[i].id, ms);
    }
    keeper.view(v, now, ms, live, mock);
    show.update(v);
    IdleExtras x;
    show.offer(x, v, live, free);
    const Card before = card;
    const uint32_t beforeStart = d.cardStartMs();
    card = d.tick(p, k.b.list(), now, ms, x);
    show.card(card, d.cardStartMs(), v);
    trace.note(card, d.cardStartMs(), d.featured());
    if (card.kind == CardKind::AlertNew && (before.kind != CardKind::AlertNew || beforeStart != d.cardStartMs()))
      newCards++;
  }
  void run(uint32_t forMs) {
    for (uint32_t t = 0; t < forMs; t += 100) {
      ms += 100;
      pass();
    }
  }
  uint32_t el() const { return ms - d.cardStartMs(); }
  const char *drawn() const {
    const Alert *a = show.at(el());
    return a ? a->id : "-";
  }
  std::string listed() const {
    std::string out;
    const AlertList l = show.listed();
    for (int i = 0; i < l.n; i++) out += std::string(l.a[i].id) + ";";
    return out;
  }
  bool isNew(const char *id) {
    AlertView now_;
    keeper.view(now_, now, ms);
    for (int i = 0; i < now_.n; i++)
      if (!strcmp(now_.a[i].id, id)) return now_.isNew[i];
    TEST_FAIL_MESSAGE(id);
    return false;
  }
  HockeyState &hk(Team t) { return k.b.find(t)->hk; }
  void goLive(Team t, bool brk = false) {
    if (!k.b.find(t)) addTeam(k, t, GameState::None);
    hk(t).state = GameState::In;
    hk(t).hasNext = false;
    hk(t).brk = brk;
  }
  // The final, `ago` s after the end (within 20 min = held).
  void end(Team t, int64_t ago) {
    hk(t).state = GameState::Post;
    hk(t).endTs = now - ago;
  }
};

#define ASSERT_KIND(k, s) TEST_ASSERT_EQUAL_INT((int)CardKind::k, (int)(s).card.kind)

// ------------------------------------------------------------------ during games: nothing changes without an alert
// `live` games on the board (the first of SIX); a lone one has a second team with a next game.
void liveBoard(KeptBoard &k, int live) {
  k = KeptBoard();
  for (int i = 0; i < live; i++) addTeam(k, SIX[i], GameState::In);
  if (live == 1) addTeam(k, VGK, GameState::None);
}

// In play for 90 s, every game in a break for 90 s, the second one back for 50 s, then all of them.
template <typename Pass>
void liveScript(KeptBoard &k, int live, Pass pass) {
  uint32_t ms = 1000;
  auto run = [&](uint32_t forMs) {
    for (uint32_t t = 0; t < forMs; t += 100) {
      ms += 100;
      for (int i = 0; i < k.b.n; i++) k.freshMs[i] = ms;
      pass(ms);
    }
  };
  liveBoard(k, live);
  run(90000);
  for (int i = 0; i < live; i++) k.b.blocks[i].hk.brk = true;
  run(90000);
  if (live > 1) k.b.blocks[1].hk.brk = false;
  run(50000);
  for (int i = 0; i < live; i++) k.b.blocks[i].hk.brk = false;
  run(50000);
}

const int LIVE_COUNTS[] = {1, 2, 3, 6};
// Taken from the director as it was before alerts could show during games.
const char *const GOLDEN[] = {
    "L0.1.0;L0.12.0;N1.6.0;L0.12.0;N1.6.0;L0.12.0;N1.6.0;L0.12.0;N1.6.0;L0.12.0;N1.6.0;L0.12.0;N1.6.0;L0.12.0;"
    "N1.6.0;L0.12.0;N1.6.0;L0.1.0;",
    "L0.20.0;P1.8.0;L0.20.0;P1.8.0;L0.20.0;P1.8.0;L0.20.0;P1.8.0;L0.20.0;P1.8.0;L0.20.0;P1.8.0;L0.20.0;L1.20.1;"
    "P0.8.1;L1.20.1;L0.20.0;P1.8.0;L0.20.0;",
    "L0.16.0;P1.10.0;P2.8.0;L0.16.0;P1.10.0;P2.8.0;L0.16.0;P1.10.0;P2.8.0;L0.16.0;P1.10.0;P2.8.0;L0.16.0;P1.10.0;"
    "P2.8.0;L0.16.0;L1.16.1;P0.10.1;P2.8.1;L1.16.1;L0.16.0;P1.10.0;P2.8.0;L0.16.0;",
    "L0.16.0;P1.8.0;P2.8.0;P3.8.0;P4.8.0;P5.8.0;L0.16.0;P1.8.0;P2.8.0;P3.8.0;P4.8.0;P5.8.0;L0.16.0;P1.8.0;P2.8.0;"
    "P3.8.0;P4.8.0;P5.8.0;L0.16.0;L1.16.1;P0.8.1;P2.8.1;P3.8.1;P4.8.1;P5.8.0;L0.16.0;P1.8.0;P2.8.0;P3.8.0;"};

void test_al_shown_to_the_end_is_seen() {
  for (const uint32_t at : {1000u, 0x7FFFF000u, 0xFFFFE000u}) {
    static Sim s;
    s = Sim(at);
    give(s.keeper, reply({STORM, WIND}), at);
    s.pass();
    TEST_ASSERT_EQUAL_INT((int)CardKind::AlertNew, (int)s.card.kind);
    TEST_ASSERT_EQUAL_STRING(STORM.id, s.drawn());   // most serious first
    s.run(7900);
    TEST_ASSERT_EQUAL_STRING(STORM.id, s.drawn());
    s.run(100);
    TEST_ASSERT_EQUAL_STRING(WIND.id, s.drawn());
    s.run(7900);
    TEST_ASSERT_TRUE(s.isNew(STORM.id));
    TEST_ASSERT_TRUE(s.isNew(WIND.id));
    s.run(100);
    TEST_ASSERT_FALSE(s.isNew(STORM.id));
    TEST_ASSERT_FALSE(s.isNew(WIND.id));
    TEST_ASSERT_EQUAL_INT((int)CardKind::Next, (int)s.card.kind);   // the rotation from its top
    s.run(IDLE_NEXT_MS);
    TEST_ASSERT_EQUAL_INT((int)CardKind::Alert, (int)s.card.kind);   // and in turn from then on
    TEST_ASSERT_EQUAL_UINT32(16000, s.card.dwellMs);
    TEST_ASSERT_EQUAL_STRING(STORM.id, s.drawn());
    s.run(8000);
    TEST_ASSERT_EQUAL_STRING(WIND.id, s.drawn());
    s.run(100000);
    TEST_ASSERT_EQUAL_INT(1, s.newCards);
  }
}

void test_al_cut_off_comes_back_in_full() {
  static Sim s;
  s = Sim();
  give(s.keeper, reply({STORM}));
  s.screenFree = false;   // an animation: it waits
  s.pass();
  s.run(3000);
  TEST_ASSERT_TRUE(s.card.kind != CardKind::AlertNew);
  s.screenFree = true;
  s.run(100);
  TEST_ASSERT_EQUAL_INT((int)CardKind::AlertNew, (int)s.card.kind);
  s.run(15000);
  s.screenFree = false;   // cut just before its end
  s.run(100);
  TEST_ASSERT_TRUE(s.card.kind != CardKind::AlertNew);
  s.run(5000);
  TEST_ASSERT_TRUE(s.isNew(STORM.id));
  s.screenFree = true;
  s.run(100);
  TEST_ASSERT_EQUAL_INT((int)CardKind::AlertNew, (int)s.card.kind);
  TEST_ASSERT_EQUAL_UINT32(0, s.el());   // from its start
  TEST_ASSERT_EQUAL_UINT32(16000, s.card.dwellMs);
  // The screen is taken in the very pass the card's time runs out: still not seen.
  s.run(15900);
  s.screenFree = false;
  s.run(200);
  TEST_ASSERT_TRUE(s.isNew(STORM.id));
  s.screenFree = true;
  s.run(16100);
  TEST_ASSERT_FALSE(s.isNew(STORM.id));
}

// One ends and another arrives while the new-alert card is up.
void test_al_the_set_changes_under_the_new_card() {
  static Sim s;
  s = Sim();
  const Alert soon = mk("soon", "FROST ADVISORY", ADVISORY, NOW + 4);
  give(s.keeper, reply({STORM, soon}));
  s.pass();
  const uint32_t start = s.d.cardStartMs();
  s.run(2000);
  give(s.keeper, reply({FLOOD, STORM, soon}), s.ms);   // a newcomer, ahead of the others
  s.run(1900);
  TEST_ASSERT_EQUAL_STRING(STORM.id, s.drawn());
  TEST_ASSERT_EQUAL_UINT32(start, s.d.cardStartMs());   // nothing jumps
  s.now = NOW + 4;                                       // the second one ends
  s.run(100);
  TEST_ASSERT_EQUAL_STRING(STORM.id, s.drawn());
  s.run(4000);   // its turn: the one left, never the newcomer
  TEST_ASSERT_EQUAL_STRING(STORM.id, s.drawn());
  s.run(7900);
  TEST_ASSERT_EQUAL_UINT32(start, s.d.cardStartMs());
  s.run(100);
  // The newcomer's card follows at once, and nothing was marked that was not shown.
  TEST_ASSERT_EQUAL_INT((int)CardKind::AlertNew, (int)s.card.kind);
  TEST_ASSERT_EQUAL_STRING(FLOOD.id, s.drawn());
  TEST_ASSERT_EQUAL_UINT32(0, s.el());
  TEST_ASSERT_EQUAL_INT(2, s.newCards);
  TEST_ASSERT_TRUE(s.isNew(FLOOD.id));
  TEST_ASSERT_FALSE(s.isNew(STORM.id));
  give(s.keeper, reply({STORM, mk("soon", "FROST ADVISORY", ADVISORY)}), s.ms);   // it comes back: never shown, so new
  TEST_ASSERT_TRUE(s.isNew("soon"));
}

void test_al_everything_listed_ends_under_the_card() {
  static Sim s;
  s = Sim();
  give(s.keeper, reply({STORM}));
  s.pass();
  s.run(2000);
  give(s.keeper, reply({WIND}), s.ms);
  s.run(100);   // straight to the other one's card: no other card flashes in between
  TEST_ASSERT_EQUAL_INT((int)CardKind::AlertNew, (int)s.card.kind);
  TEST_ASSERT_EQUAL_STRING(WIND.id, s.drawn());
  TEST_ASSERT_EQUAL_UINT32(0, s.el());
  s.run(2000);
  give(s.keeper, reply({}), s.ms);   // the last alert ends: off at once
  s.run(100);
  TEST_ASSERT_TRUE(s.card.kind != CardKind::AlertNew && s.card.kind != CardKind::Alert);
  give(s.keeper, reply({WIND}), s.ms);
  s.run(100);
  TEST_ASSERT_EQUAL_INT((int)CardKind::AlertNew, (int)s.card.kind);   // it was never shown to the end
}

void test_al_a_game_takes_the_card_off() {
  static Sim s;
  s = Sim();
  give(s.keeper, reply({FLOOD}));
  s.pass();
  s.run(2000);
  s.goLive(CHI);
  s.run(100);
  ASSERT_KIND(Live, s);
  s.run(60000);
  TEST_ASSERT_TRUE(s.isNew(FLOOD.id));
}

void test_al_in_turn_card_keeps_its_list() {
  static Sim s;
  s = Sim();
  give(s.keeper, reply({STORM, WIND}));
  s.pass();
  s.run(16000);
  s.run(IDLE_NEXT_MS);
  TEST_ASSERT_EQUAL_INT((int)CardKind::Alert, (int)s.card.kind);
  s.run(1000);
  give(s.keeper, reply({mk(STORM.id, "BLIZZARD WARNING", WARN, NOW + 999)}), s.ms);   // updated in place, one gone
  s.run(100);
  TEST_ASSERT_EQUAL_INT((int)CardKind::Alert, (int)s.card.kind);
  TEST_ASSERT_EQUAL_STRING("BLIZZARD WARNING", s.show.at(s.el())->event);
  TEST_ASSERT_EQUAL_INT64(NOW + 999, s.show.at(s.el())->until);
  s.run(8000);
  TEST_ASSERT_EQUAL_STRING(STORM.id, s.drawn());   // the second turn: what is left
}

void test_al_samples_through_the_loop() {
  static Sim s;
  s = Sim();
  s.keeper.set(Place(), true);
  s.pass();
  TEST_ASSERT_TRUE(s.keeper.toggleSamples(s.now, s.ms) == SampleToggle::Started);
  s.run(100);
  TEST_ASSERT_EQUAL_INT((int)CardKind::AlertNew, (int)s.card.kind);
  TEST_ASSERT_EQUAL_UINT32(24000, s.card.dwellMs);
  s.run(24000);
  TEST_ASSERT_EQUAL_INT((int)CardKind::Next, (int)s.card.kind);
  s.run(IDLE_NEXT_MS);
  TEST_ASSERT_EQUAL_INT((int)CardKind::Alert, (int)s.card.kind);
  s.run(1000);
  s.keeper.toggleSamples(s.now, s.ms);   // A again
  s.run(100);
  TEST_ASSERT_TRUE(s.card.kind != CardKind::Alert);
  // A real new alert ends them, also while their card is up.
  s.keeper.set(nyc(), true);
  s.keeper.toggleSamples(s.now, s.ms);
  s.run(100);
  TEST_ASSERT_EQUAL_INT((int)CardKind::AlertNew, (int)s.card.kind);
  s.run(1000);
  give(s.keeper, reply({STORM}), s.ms);
  s.run(100);
  TEST_ASSERT_FALSE(s.keeper.sampling());
  TEST_ASSERT_EQUAL_INT((int)CardKind::AlertNew, (int)s.card.kind);
  TEST_ASSERT_EQUAL_STRING(STORM.id, s.drawn());
  TEST_ASSERT_EQUAL_UINT32(16000, s.card.dwellMs);
}

void test_al_slot_clock_starts_again_with_the_director_slot() {
  SlotClock c;
  const Card a{CardKind::AlertNew, Team::None, 16000};
  c.update(a, false, 1000, 1000);
  c.update(a, false, 17000, 1000);
  TEST_ASSERT_EQUAL_UINT32(1000, c.startMs());
  c.update(a, false, 17100, 17100);   // one new-alert card right after another
  TEST_ASSERT_EQUAL_UINT32(17100, c.startMs());
}

// ------------------------------------------------------------------ during a game
Alert fastOne(const char *id = "KOKX.TO.W.0001", const char *event = "TORNADO WARNING") {
  Alert a = mk(id, event, WARN);
  a.fast = true;
  return a;
}
const Alert TORNADO = fastOne();

// A board with one live game in play, a second team with a next game if asked.
Sim &liveSim(Sim &s, uint32_t at = 1000, bool other = false) {
  s = Sim(at);
  s.goLive(CHI);
  if (other) addTeam(s.k, VGK, GameState::None);
  return s;
}

void test_al_live_new_fast_warning_and_again_after_ten_minutes() {
  for (const uint32_t at : {1000u, 0x7FFFF000u, 0xFFFFE000u, 0xFFF70000u}) {
    static Sim s;
    liveSim(s, at);
    s.run(3000);
    ASSERT_KIND(Live, s);
    give(s.keeper, reply({TORNADO}), s.ms);
    s.run(100);   // over the live screen at once
    ASSERT_KIND(AlertNew, s);
    TEST_ASSERT_EQUAL_UINT32(16000, s.card.dwellMs);
    TEST_ASSERT_TRUE(s.d.featured() == CHI);
    TEST_ASSERT_TRUE(s.d.isFeatured(CHI));
    s.run(15900);
    ASSERT_KIND(AlertNew, s);
    TEST_ASSERT_TRUE(s.isNew(TORNADO.id));
    s.run(100);
    ASSERT_KIND(Live, s);
    TEST_ASSERT_FALSE(s.isNew(TORNADO.id));
    s.run(ALERT_AGAIN_MS - 100);
    TEST_ASSERT_EQUAL_INT(1, s.newCards);
    s.run(100);
    ASSERT_KIND(AlertNew, s);
    TEST_ASSERT_EQUAL_UINT32(8000, s.card.dwellMs);   // due again, not new
    s.run(8000);
    ASSERT_KIND(Live, s);
    s.run(ALERT_AGAIN_MS - 100);
    TEST_ASSERT_EQUAL_INT(2, s.newCards);
    s.run(200);
    TEST_ASSERT_EQUAL_INT(3, s.newCards);
  }
}

void test_al_live_other_warning_once_then_in_breaks() {
  static Sim s;
  liveSim(s);
  s.run(2000);
  give(s.keeper, reply({STORM}), s.ms);
  s.run(100);
  ASSERT_KIND(AlertNew, s);
  TEST_ASSERT_EQUAL_UINT32(8000, s.card.dwellMs);
  s.run(8000);
  ASSERT_KIND(Live, s);
  TEST_ASSERT_FALSE(s.isNew(STORM.id));
  s.run(ALERT_AGAIN_MS + 60000);
  ASSERT_KIND(Live, s);
  TEST_ASSERT_EQUAL_INT(1, s.newCards);
  // A break with no other cards: the break screen and the alert card take turns.
  s.trace = Trace();
  s.hk(CHI).brk = true;
  s.run(46000);
  TEST_ASSERT_EQUAL_STRING("L0.1.0;L0.12.0;a9.8.0;L0.12.0;a9.8.0;L0.12.0;", s.trace.s.c_str());
  while (s.card.kind != CardKind::Alert) s.run(100);
  TEST_ASSERT_EQUAL_STRING("KOKX.WS.W.0008;", s.listed().c_str());
}

// In a break with other cards the alert card is one of them: one per cycle.
void test_al_live_in_turn_among_the_other_cards() {
  static Sim s;
  liveSim(s);
  addTeam(s.k, VGK, GameState::None);
  addTeam(s.k, Team::NhlUta, GameState::None, NOW + 3 * 86400);
  s.keeper.seen(STORM.id, s.ms);
  give(s.keeper, reply({STORM, WIND, mk("KOKX.FF.W.0002", "FLOOD WARNING", WARN)}), s.ms);
  s.keeper.seen("KOKX.FF.W.0002", s.ms);
  s.hk(CHI).brk = true;
  s.pass();
  s.run(84000);
  TEST_ASSERT_EQUAL_STRING("L0.12.0;N1.6.0;L0.12.0;N2.6.0;L0.12.0;a9.16.0;L0.12.0;N1.6.0;L0.12.0;", s.trace.s.c_str());
  TEST_ASSERT_TRUE(s.isNew(WIND.id));   // an advisory is not on it
}

void test_al_live_several_games_all_in_a_break() {
  static Sim s;
  liveSim(s);
  s.goLive(VGK);
  s.goLive(Team::NhlUta);
  s.keeper.seen(STORM.id, s.ms);
  give(s.keeper, reply({STORM}), s.ms);
  s.run(36000);
  TEST_ASSERT_TRUE(s.trace.s.find('a') == std::string::npos);   // games in play
  for (Team t : {CHI, VGK, Team::NhlUta}) s.hk(t).brk = true;
  while (s.card.kind != CardKind::Alert) s.run(100);
  TEST_ASSERT_EQUAL_UINT32(8000, s.card.dwellMs);
  s.trace = Trace();
  s.trace.start = s.d.cardStartMs();   // from the card after this one
  s.run(51000);
  TEST_ASSERT_EQUAL_STRING("L0.16.0;P1.10.0;P2.8.0;a9.8.0;L0.16.0;", s.trace.s.c_str());

  // All six in a break: the longest list there is, the alert card last.
  liveSim(s);
  for (Team t : SIX) s.goLive(t, true);
  s.keeper.seen(STORM.id, s.ms);
  give(s.keeper, reply({STORM}), s.ms);
  s.run(65000);
  TEST_ASSERT_EQUAL_STRING("L0.16.0;P1.8.0;P2.8.0;P3.8.0;P4.8.0;P5.8.0;a9.8.0;L0.16.0;", s.trace.s.c_str());

  // One live game among six teams: five others and the alert card, in turn.
  liveSim(s);
  for (int i = 1; i < 6; i++) addTeam(s.k, SIX[i], GameState::None, NOW + (i + 1) * 86400);
  s.hk(CHI).brk = true;
  s.keeper.seen(STORM.id, s.ms);
  give(s.keeper, reply({STORM}), s.ms);
  s.pass();
  s.run(111000);
  TEST_ASSERT_EQUAL_STRING(
      "L0.12.0;N1.6.0;L0.12.0;N2.6.0;L0.12.0;N3.6.0;L0.12.0;N4.6.0;L0.12.0;N5.6.0;L0.12.0;a9.8.0;L0.12.0;",
      s.trace.s.c_str());
}

void test_al_live_watch_and_advisory_wait_for_the_end() {
  for (const bool held : {true, false}) {
    static Sim s;
    liveSim(s, 1000, true);
    give(s.keeper, reply({FLOOD, WIND}), s.ms);
    s.pass();
    s.run(30000);
    s.hk(CHI).brk = true;
    s.run(60000);
    TEST_ASSERT_TRUE(s.trace.s.find('a') == std::string::npos);
    TEST_ASSERT_TRUE(s.trace.s.find('A') == std::string::npos);
    TEST_ASSERT_EQUAL_INT(0, s.newCards);
    TEST_ASSERT_TRUE(s.isNew(FLOOD.id));
    TEST_ASSERT_TRUE(s.isNew(WIND.id));
    s.end(CHI, held ? 10 : 3600);
    s.run(100);
    ASSERT_KIND(AlertNew, s);
    TEST_ASSERT_EQUAL_UINT32(16000, s.card.dwellMs);
    TEST_ASSERT_EQUAL_STRING("KOKX.FA.A.0001;KOKX.WI.Y.0002;", s.listed().c_str());
    s.run(16000);
    if (held) {
      ASSERT_KIND(Final, s);
    } else {
      TEST_ASSERT_TRUE(s.card.kind == CardKind::Final || s.card.kind == CardKind::Next);
    }
    TEST_ASSERT_FALSE(s.isNew(FLOOD.id));
    TEST_ASSERT_FALSE(s.isNew(WIND.id));
  }
}

void test_al_live_an_animation_cuts_the_card_off() {
  for (const uint32_t at : {1000u, 0x7FFF8000u, 0xFFFF8000u}) {
    static Sim s;
    liveSim(s, at);
    s.run(2000);
    give(s.keeper, reply({TORNADO}), s.ms);
    s.run(100);
    ASSERT_KIND(AlertNew, s);
    s.run(5000);
    s.animating = true;
    s.run(100);
    ASSERT_KIND(Live, s);
    s.run(12000);
    s.animating = false;
    s.run(HK_SCORER_WINDOW_MS);   // the pass that sees it over, and 29.9 s after it
    ASSERT_KIND(Live, s);
    TEST_ASSERT_TRUE(s.isNew(TORNADO.id));
    s.run(100);
    ASSERT_KIND(AlertNew, s);
    TEST_ASSERT_EQUAL_UINT32(0, s.el());
    TEST_ASSERT_EQUAL_UINT32(16000, s.card.dwellMs);
    s.run(16000);
    TEST_ASSERT_FALSE(s.isNew(TORNADO.id));
    // The repeat, cut off, stays due and comes back after the 30 s.
    s.run(ALERT_AGAIN_MS);
    ASSERT_KIND(AlertNew, s);
    s.run(4000);
    s.animating = true;
    s.run(3000);
    s.animating = false;
    s.run(HK_SCORER_WINDOW_MS);
    ASSERT_KIND(Live, s);
    s.run(100);
    ASSERT_KIND(AlertNew, s);
    TEST_ASSERT_EQUAL_UINT32(8000, s.card.dwellMs);
    // The short hold after one takes the screen as well.
    s.run(2000);
    s.screenFree = false;
    s.run(100);
    ASSERT_KIND(Live, s);
    s.screenFree = true;
    s.run(100);
    ASSERT_KIND(AlertNew, s);
  }
}

void test_al_screen_is_taken_for_thirty_seconds_after_an_animation() {
  TEST_ASSERT_EQUAL_UINT32(HK_SCORER_WINDOW_MS, ALERT_AFTER_ANIM_MS);
  for (const uint32_t t : {1000u, 0x7FFFFFF0u, 0xFFFFFFF0u}) {
    AlertScreen a;
    TEST_ASSERT_TRUE(a.free(false, false, true, t));
    TEST_ASSERT_FALSE(a.free(true, false, true, t + 10));
    TEST_ASSERT_FALSE(a.free(false, true, true, t + 20));
    TEST_ASSERT_FALSE(a.free(false, false, true, t + 1000));             // it just ended
    TEST_ASSERT_FALSE(a.free(false, false, true, t + 1000 + 29999));
    TEST_ASSERT_TRUE(a.free(false, false, true, t + 1000 + 30000));
    TEST_ASSERT_TRUE(a.free(false, false, true, t + 1000 + 0x80000000u));   // and stays so
    // Only while a game is live; a game going live inside the time still counts.
    AlertScreen b;
    TEST_ASSERT_FALSE(b.free(false, true, false, t));
    TEST_ASSERT_TRUE(b.free(false, false, false, t + 100));
    TEST_ASSERT_FALSE(b.free(false, false, true, t + 200));
    TEST_ASSERT_TRUE(b.free(false, false, false, t + 300));
  }
}

void test_al_a_game_goes_live_under_an_idle_card() {
  static Sim s;
  s = Sim();
  give(s.keeper, reply({STORM, FLOOD}));
  s.pass();
  s.run(3000);
  ASSERT_KIND(AlertNew, s);
  s.goLive(CHI);
  s.run(100);   // made again by the rules of a game: the warning alone, from its start
  ASSERT_KIND(AlertNew, s);
  TEST_ASSERT_EQUAL_UINT32(0, s.el());
  TEST_ASSERT_EQUAL_UINT32(8000, s.card.dwellMs);
  TEST_ASSERT_EQUAL_STRING("KOKX.WS.W.0008;", s.listed().c_str());
  TEST_ASSERT_TRUE(s.d.featured() == CHI);
  s.run(8000);
  ASSERT_KIND(Live, s);
  TEST_ASSERT_FALSE(s.isNew(STORM.id));
  TEST_ASSERT_TRUE(s.isNew(FLOOD.id));

  // The in-turn card, with a warning and a watch: the game takes it off at once.
  s = Sim();
  give(s.keeper, reply({STORM, FLOOD}));
  s.pass();
  while (s.card.kind != CardKind::Alert) s.run(100);
  s.goLive(CHI);
  s.run(100);
  ASSERT_KIND(Live, s);
  // ... also straight into a break, where the card is in the list too: from the list's top.
  s = Sim();
  addTeam(s.k, VGK, GameState::None);
  give(s.keeper, reply({STORM}));
  s.pass();
  while (s.card.kind != CardKind::Alert) s.run(100);
  s.goLive(CHI, true);
  s.run(100);
  ASSERT_KIND(Live, s);
}

void test_al_a_game_ends_under_a_card() {
  static Sim s;
  liveSim(s);
  s.pass();
  give(s.keeper, reply({STORM, FLOOD}), s.ms);
  s.run(3000);
  ASSERT_KIND(AlertNew, s);
  TEST_ASSERT_EQUAL_STRING("KOKX.WS.W.0008;", s.listed().c_str());
  s.end(CHI, 3600);
  s.run(100);
  ASSERT_KIND(AlertNew, s);
  TEST_ASSERT_EQUAL_UINT32(0, s.el());
  TEST_ASSERT_EQUAL_UINT32(16000, s.card.dwellMs);
  TEST_ASSERT_EQUAL_STRING("KOKX.WS.W.0008;KOKX.FA.A.0001;", s.listed().c_str());
  TEST_ASSERT_TRUE(s.isNew(STORM.id));

  // Under the in-turn card of a break: the idle rotation, from its top.
  liveSim(s, 1000, true);
  s.keeper.seen(STORM.id, s.ms);
  give(s.keeper, reply({STORM}), s.ms);
  s.hk(CHI).brk = true;
  while (s.card.kind != CardKind::Alert) s.run(100);
  s.end(CHI, 3600);
  s.run(100);
  TEST_ASSERT_TRUE(s.card.kind == CardKind::Final);
}

void test_al_play_resumes_under_the_in_turn_card() {
  static Sim s;
  liveSim(s);
  s.goLive(VGK, true);
  s.hk(CHI).brk = true;
  s.keeper.seen(STORM.id, s.ms);
  give(s.keeper, reply({STORM}), s.ms);
  s.pass();
  while (s.card.kind != CardKind::Alert) s.run(100);
  s.run(1000);
  s.hk(VGK).brk = false;
  s.run(100);
  ASSERT_KIND(Live, s);
  TEST_ASSERT_TRUE(s.card.team == VGK);
  TEST_ASSERT_TRUE(s.d.featured() == VGK);
}

void test_al_live_a_fast_one_ends_while_up() {
  static Sim s;
  liveSim(s);
  s.pass();
  Alert soon = TORNADO;
  soon.until = NOW + 4;
  give(s.keeper, reply({soon}), s.ms);
  s.run(2000);
  ASSERT_KIND(AlertNew, s);
  s.now = NOW + 4;
  s.run(100);
  ASSERT_KIND(Live, s);
  s.run(ALERT_AGAIN_MS + 1000);
  TEST_ASSERT_EQUAL_INT(1, s.newCards);
  // With another on the card: that one stays.
  liveSim(s);
  give(s.keeper, reply({soon, STORM}), s.ms);
  s.run(2000);
  s.now = NOW + 4;
  s.run(100);
  ASSERT_KIND(AlertNew, s);
  TEST_ASSERT_EQUAL_STRING("KOKX.WS.W.0008;", s.listed().c_str());
}

void test_al_live_upgraded_to_fast_under_the_same_id() {
  static Sim s;
  liveSim(s);
  give(s.keeper, reply({STORM}), s.ms);
  s.run(9000);
  TEST_ASSERT_FALSE(s.isNew(STORM.id));
  Alert up = STORM;
  up.fast = true;
  give(s.keeper, reply({up}), s.ms);
  s.run(ALERT_AGAIN_MS - 2000);
  TEST_ASSERT_EQUAL_INT(1, s.newCards);   // not new: due ten minutes after it was shown
  s.run(3000);
  TEST_ASSERT_EQUAL_INT(2, s.newCards);
  // Shown longer ago than that: at once.
  liveSim(s);
  give(s.keeper, reply({STORM}), s.ms);
  s.run(ALERT_AGAIN_MS + 9000);
  give(s.keeper, reply({up}), s.ms);
  s.run(100);
  ASSERT_KIND(AlertNew, s);
  TEST_ASSERT_EQUAL_UINT32(8000, s.card.dwellMs);
}

// Shown between games, the last time two minutes before the start: not new, and due ten minutes after that.
void test_al_live_first_seen_before_the_game() {
  static Sim s;
  s = Sim();
  give(s.keeper, reply({TORNADO}), s.ms);
  s.pass();
  while (s.card.kind != CardKind::Alert) s.run(100);
  while (s.card.kind == CardKind::Alert) s.run(100);
  const uint32_t lastShown = s.ms;   // the in-turn card ran to its end
  s.screenFree = false;              // nothing more of it is seen until the game
  s.run(2 * 60 * 1000);
  s.goLive(CHI);
  s.screenFree = true;
  const int before = s.newCards;
  while (s.card.kind != CardKind::Live) s.run(100);   // the idle card runs out first
  s.run(lastShown + ALERT_AGAIN_MS - s.ms - 100);
  TEST_ASSERT_EQUAL_INT(before, s.newCards);
  s.run(100);
  TEST_ASSERT_EQUAL_INT(before + 1, s.newCards);
  TEST_ASSERT_EQUAL_UINT32(8000, s.card.dwellMs);
}

void test_al_live_featured_game_stays() {
  static Sim s;
  // The takeover is the very first card after boot: the first team in play is featured.
  s = Sim();
  s.goLive(CHI, true);
  s.goLive(VGK);
  give(s.keeper, reply({TORNADO}), s.ms);
  s.pass();
  ASSERT_KIND(AlertNew, s);
  TEST_ASSERT_TRUE(s.d.liveMode());
  TEST_ASSERT_TRUE(s.d.featured() == VGK);
  TEST_ASSERT_TRUE(s.d.isFeatured(VGK));
  TEST_ASSERT_FALSE(s.d.isFeatured(CHI));
  s.run(5000);
  s.hk(CHI).brk = false;   // play changes hands under the card
  s.hk(VGK).brk = true;
  for (int i = 0; i < 109; i++) {
    s.run(100);
    ASSERT_KIND(AlertNew, s);
    TEST_ASSERT_TRUE(s.d.featured() == VGK);
  }
  s.run(100);
  ASSERT_KIND(Live, s);   // the list from its top, by the games as they now are
  TEST_ASSERT_TRUE(s.card.team == CHI);
}

// The takeover is no step of the break cycle: the other card it interrupted or was due comes next.
void test_al_live_takeover_does_not_move_the_cycle_on() {
  static Sim s;
  liveSim(s);
  addTeam(s.k, VGK, GameState::None);
  addTeam(s.k, Team::NhlUta, GameState::None, NOW + 3 * 86400);
  s.hk(CHI).brk = true;
  s.pass();
  s.run(14000);
  TEST_ASSERT_TRUE(s.card.team == VGK);
  give(s.keeper, reply({TORNADO}), s.ms);
  s.run(100);
  ASSERT_KIND(AlertNew, s);
  const Team clock = s.d.clockTeam();
  s.run(15900);
  give(s.keeper, reply({}), s.ms);   // gone as its card ends: nothing more to show
  s.trace = Trace();
  s.run(36000);
  TEST_ASSERT_EQUAL_STRING("L0.12.0;N1.6.0;L0.12.0;N2.6.0;", s.trace.s.c_str());
  TEST_ASSERT_TRUE(s.d.clockTeam() == clock);
}

void test_al_live_without_alerts_is_as_before() {
  for (int i = 0; i < 4; i++) {
    static KeptBoard k;
    static PhaseTracker p;
    Director d;
    p = PhaseTracker();
    Trace t;
    liveScript(k, LIVE_COUNTS[i], [&](uint32_t ms) {
      p.update(k, NOW, ms);
      const Card c = d.tick(p, k.b.list(), NOW, ms, extras(0, 0, true));
      t.note(c, d.cardStartMs(), d.featured());
    });
    TEST_ASSERT_EQUAL_STRING(GOLDEN[i], t.s.c_str());
  }
}

// The golden sequences again, through the whole pass with an answer of "no alerts".
void test_al_live_loop_without_alerts_is_as_before() {
  for (int i = 0; i < 4; i++) {
    static Sim s;
    s = Sim();
    give(s.keeper, reply({}), s.ms);
    liveScript(s.k, LIVE_COUNTS[i], [&](uint32_t ms) {
      s.ms = ms;
      s.pass();
    });
    TEST_ASSERT_EQUAL_STRING(GOLDEN[i], s.trace.s.c_str());
  }
}

// ------------------------------------------------------------------ samples during games and mocks
void assertLiveSamples(const AlertView &v) {
  TEST_ASSERT_EQUAL_INT(3, v.n);
  TEST_ASSERT_EQUAL_STRING("TEST STORM WARNING", v.a[0].event);
  TEST_ASSERT_EQUAL_STRING("TEST SNOW WARNING", v.a[1].event);
  TEST_ASSERT_EQUAL_STRING("TEST STORM WATCH", v.a[2].event);
  TEST_ASSERT_TRUE(v.a[0].fast);
  TEST_ASSERT_FALSE(v.a[1].fast);
  TEST_ASSERT_EQUAL_INT((int)WARN, (int)v.a[1].level);
  TEST_ASSERT_EQUAL_INT((int)WATCH, (int)v.a[2].level);
}

void test_al_samples_during_a_game() {
  static Sim s;
  liveSim(s);
  s.keeper.set(Place(), true);
  s.pass();
  TEST_ASSERT_TRUE(s.keeper.toggleSamples(s.now, s.ms, true) == SampleToggle::Started);
  const uint32_t started = s.ms;
  s.run(100);
  assertLiveSamples(s.v);
  ASSERT_KIND(AlertNew, s);
  TEST_ASSERT_EQUAL_UINT32(16000, s.card.dwellMs);
  TEST_ASSERT_EQUAL_STRING("sample.0;sample.1;", s.listed().c_str());
  s.run(16000);
  ASSERT_KIND(Live, s);
  s.run(ALERT_SAMPLE_AGAIN_MS - 100);
  TEST_ASSERT_EQUAL_INT(1, s.newCards);
  s.run(100);
  ASSERT_KIND(AlertNew, s);
  TEST_ASSERT_EQUAL_STRING("sample.0;", s.listed().c_str());
  TEST_ASSERT_EQUAL_UINT32(8000, s.card.dwellMs);
  s.run(8000);
  s.hk(CHI).brk = true;   // in turn: both warnings
  while (s.card.kind != CardKind::Alert) s.run(100);
  TEST_ASSERT_EQUAL_STRING("sample.0;sample.1;", s.listed().c_str());
  while (s.card.kind == CardKind::Alert) s.run(100);
  s.end(CHI, 3600);   // the game ends: the watch is new and takes over
  s.run(100);
  ASSERT_KIND(AlertNew, s);
  TEST_ASSERT_EQUAL_STRING("sample.2;", s.listed().c_str());
  s.run(started + ALERT_SAMPLE_MS - s.ms);
  TEST_ASSERT_FALSE(s.keeper.sampling());
  TEST_ASSERT_TRUE(s.card.kind != CardKind::Alert && s.card.kind != CardKind::AlertNew);
}

void test_al_samples_and_real_alerts_during_a_game() {
  AlertKeeper k;
  k.set(nyc(), true);
  give(k, reply({FLOOD}));   // waits for the end of the game: nothing to hide
  TEST_ASSERT_TRUE(k.toggleSamples(NOW, 1000, false) == SampleToggle::RealAlert);
  TEST_ASSERT_TRUE(k.toggleSamples(NOW, 1000, true) == SampleToggle::Started);
  AlertView v;
  k.view(v, NOW, 1000, true);
  assertLiveSamples(v);
  give(k, reply({FLOOD, WIND}), 2000);
  k.view(v, NOW, 2000, true);
  TEST_ASSERT_TRUE(k.sampling());
  k.view(v, NOW, 3000, false);   // the game ended: the watch is due to show, so the samples go
  TEST_ASSERT_FALSE(k.sampling());
  TEST_ASSERT_EQUAL_INT(2, v.newCount());
  give(k, reply({STORM}), 4000);
  TEST_ASSERT_TRUE(k.toggleSamples(NOW, 4000, true) == SampleToggle::RealAlert);
  k.seen(STORM.id, 4000);
  TEST_ASSERT_TRUE(k.toggleSamples(NOW, 4000, true) == SampleToggle::Started);
  give(k, reply({STORM, TORNADO}), 5000);
  k.view(v, NOW, 5000, true);
  TEST_ASSERT_FALSE(k.sampling());
  TEST_ASSERT_EQUAL_STRING(TORNADO.id, v.a[1].id);
}

void test_al_samples_with_a_mock() {
  AlertKeeper k;
  k.set(nyc(), true);
  give(k, reply({STORM}));
  AlertView v;
  k.view(v, NOW, 1000, false, true);
  TEST_ASSERT_EQUAL_INT(0, v.n);   // never real ones
  k.view(v, NOW, 1000, true, true);
  TEST_ASSERT_EQUAL_INT(0, v.n);
  TEST_ASSERT_TRUE(k.toggleSamples(NOW, 1000, true, true) == SampleToggle::Started);
  k.view(v, NOW, 2000, true, true);
  assertLiveSamples(v);
  give(k, reply({STORM, TORNADO}), 3000);
  k.view(v, NOW, 3000, true, true);
  assertLiveSamples(v);
  k.view(v, NOW, 1000 + ALERT_SAMPLE_MS - 1, true, true);
  TEST_ASSERT_EQUAL_INT(3, v.n);
  k.view(v, NOW, 1000 + ALERT_SAMPLE_MS, true, true);
  TEST_ASSERT_FALSE(k.sampling());
  TEST_ASSERT_EQUAL_INT(0, v.n);
  TEST_ASSERT_TRUE(k.toggleSamples(NOW, 500000, false, true) == SampleToggle::Started);   // an idle mock
  k.view(v, NOW, 500000, false, true);
  TEST_ASSERT_EQUAL_STRING("TEST WIND ADVISORY", v.a[2].event);
  k.view(v, NOW, 501000, false, false);   // "m live" with an unshown real alert: it shows
  TEST_ASSERT_FALSE(k.sampling());
  TEST_ASSERT_EQUAL_INT(2, v.newCount());
}

// Entering or leaving a mock: the director is saved and put back (model/mock_session.h). A real alert card must not
// count the time the mock was on screen.
void test_al_mock_in_and_out_marks_nothing_real() {
  for (const bool sampling : {false, true}) {
    static Sim s;
    static MockSession m;
    s = Sim();
    m = MockSession();
    give(s.keeper, reply({STORM}));
    s.pass();
    s.run(5000);
    ASSERT_KIND(AlertNew, s);
    m.update(true, s.p, s.d);
    s.mock = true;
    s.run(100);
    TEST_ASSERT_TRUE(s.card.kind != CardKind::AlertNew);
    if (sampling) {
      TEST_ASSERT_TRUE(s.keeper.toggleSamples(s.now, s.ms, false, true) == SampleToggle::Started);
      s.run(100);
      ASSERT_KIND(AlertNew, s);
    }
    s.run(5000);
    TEST_ASSERT_TRUE(s.isNew(STORM.id));
    m.update(false, s.p, s.d);
    s.mock = false;
    s.run(100);
    TEST_ASSERT_FALSE(s.keeper.sampling());
    ASSERT_KIND(AlertNew, s);
    TEST_ASSERT_EQUAL_UINT32(0, s.el());   // a slot of its own
    s.run(15800);
    TEST_ASSERT_TRUE(s.isNew(STORM.id));
    s.run(200);
    TEST_ASSERT_FALSE(s.isNew(STORM.id));
  }
}

void test_al_due_again_survives_long_uptime() {
  for (const uint32_t t : {1000u, 0x7FFFFF00u, 0xFFFFFF00u}) {
    AlertKeeper k;
    k.set(nyc(), true);
    give(k, reply({TORNADO}), t);
    k.seen(TORNADO.id, t);
    AlertView v;
    k.view(v, NOW, t);
    TEST_ASSERT_FALSE(v.isNew[0]);
    TEST_ASSERT_FALSE(v.isDue[0]);
    k.view(v, NOW, t + ALERT_AGAIN_MS - 1);
    TEST_ASSERT_FALSE(v.isDue[0]);
    k.view(v, NOW, t + ALERT_AGAIN_MS);
    TEST_ASSERT_TRUE(v.isDue[0]);
    TEST_ASSERT_FALSE(v.isNew[0]);
    k.view(v, NOW, t + 0x80000000u);
    TEST_ASSERT_TRUE(v.isDue[0]);
    k.seen(TORNADO.id, t + 0x80000000u);   // shown again: the time starts over
    k.view(v, NOW, t + 0x80000000u + ALERT_AGAIN_MS - 1);
    TEST_ASSERT_FALSE(v.isDue[0]);
  }
}

// ------------------------------------------------------------------ rows and pixels
void assertRows(const char *event, std::initializer_list<const char *> want) {
  char rows[3][32];
  const int n = alertRows(event, rows);
  TEST_ASSERT_EQUAL_INT_MESSAGE((int)want.size(), n, event);
  int i = 0;
  for (const char *w : want) TEST_ASSERT_EQUAL_STRING_MESSAGE(w, rows[i++], event);
}

void test_al_rows() {
  assertRows("LAKE EFFECT SNOW WARNING", {"LAKE", "EFFECT", "WARNING"});   // more than three: the first two and the last
  assertRows("WINTER STORM WATCH", {"WINTER", "STORM", "WATCH"});
  assertRows("Wind Advisory", {"WIND", "ADVISORY"});
  assertRows("SEVERE THUNDERSTORM WARNING", {"SEVERE", "T-STORM", "WARNING"});
  assertRows("  TORNADO   WARNING ", {"TORNADO", "WARNING"});
  assertRows("", {});
  char rows[3][32];
  TEST_ASSERT_EQUAL_INT(1, alertRows("SUPERCALIFRAGILISTIC", rows));
  TEST_ASSERT_TRUE(textWidth(rows[0]) <= ALERT_ROW_W && rows[0][0] == 'S');
}

// Every warning, watch and advisory the National Weather Service had out on one day, and the longest of its other names.
const char *const EVENTS[] = {
    "AVALANCHE WARNING", "BLIZZARD WARNING", "BRISK WIND ADVISORY", "COASTAL FLOOD ADVISORY", "FLASH FLOOD WARNING",
    "FLOOD ADVISORY", "FLOOD WARNING", "FLOOD WATCH", "FREEZE WARNING", "FREEZE WATCH", "FROST ADVISORY",
    "GALE WARNING", "GALE WATCH", "HAZARDOUS SEAS WARNING", "HEAVY FREEZING SPRAY WARNING", "HIGH SURF ADVISORY",
    "HIGH SURF WARNING", "HIGH WIND WARNING", "HIGH WIND WATCH", "SMALL CRAFT ADVISORY", "STORM WARNING",
    "WIND ADVISORY", "WINTER STORM WARNING", "WINTER STORM WATCH", "WINTER WEATHER ADVISORY",
    "SEVERE THUNDERSTORM WARNING", "SEVERE THUNDERSTORM WATCH", "EXTREME TEMPERATURE WARNING",
    "HAZARDOUS MATERIALS WARNING", "HURRICANE FORCE WIND WARNING", "RADIOLOGICAL HAZARD WARNING",
    "EARTHQUAKE WARNING", "EVACUATION IMMEDIATE WARNING", "HYDROLOGIC ADVISORY", "TROPICAL DEPRESSION WARNING",
    "TROPICAL STORM WATCH", "EXTREME COLD WARNING", "SNOW SQUALL WARNING", "DENSE FOG ADVISORY",
    "LAKESHORE FLOOD ADVISORY", "ADMINISTRATIVE WARNING", "LAW ENFORCEMENT WARNING", "AIR STAGNATION ADVISORY"};

void test_al_every_event_fits_between_the_rails() {
  for (const char *e : EVENTS) {
    char rows[3][32];
    const int n = alertRows(e, rows);
    TEST_ASSERT_TRUE_MESSAGE(n >= 1 && n <= 3, e);
    for (int i = 0; i < n; i++) TEST_ASSERT_TRUE_MESSAGE(textWidth(rows[i]) <= ALERT_ROW_W, e);
    // The last row keeps the word that says what it is.
    const char *type = strrchr(e, ' ') + 1;
    TEST_ASSERT_TRUE_MESSAGE(strstr(rows[n - 1], type) != nullptr, e);
  }
}

void assertWhen(const Alert &a, int64_t now, const char *r0, const char *r1, const char *r2) {
  char rows[3][16];
  alertWhen(a, now, rows);
  TEST_ASSERT_EQUAL_STRING(r0, rows[0]);
  TEST_ASSERT_EQUAL_STRING(r1, rows[1]);
  TEST_ASSERT_EQUAL_STRING(r2, rows[2]);
}

void test_al_when_it_ends_or_starts() {
  assertWhen(mk("a", "A WATCH", WATCH, localToEpoch(2026, 12, 6, 23, 59, 0)), NOW, "UNTIL", "11:59 PM", "TODAY");
  assertWhen(mk("a", "A WATCH", WATCH, localToEpoch(2026, 12, 7, 0, 0, 0)), NOW, "UNTIL", "12:00 AM", "MON");
  assertWhen(mk("a", "A WATCH", WATCH, localToEpoch(2026, 12, 12, 23, 0, 0)), NOW, "UNTIL", "11:00 PM", "SAT");
  assertWhen(mk("a", "A WATCH", WATCH, localToEpoch(2026, 12, 13, 0, 0, 0)), NOW, "UNTIL", "12:00 AM", "12/13");
  assertWhen(mk("a", "A WATCH", WATCH, 0), NOW, "UNTIL", "FURTHER", "NOTICE");
  const Alert later = mk("a", "A WATCH", WATCH, NOW + 90000, NOW + 3600);
  assertWhen(later, NOW, "FROM", "9:00 PM", "TODAY");
  assertWhen(later, NOW + 3599, "FROM", "9:00 PM", "TODAY");
  assertWhen(later, NOW + 3600, "UNTIL", "9:00 PM", "MON");
  assertWhen(mk("a", "A WATCH", WATCH, 0, NOW + 30 * 86400), NOW, "FROM", "8:00 PM", "1/5");
}

// The alert card drawn `el` ms into its slot.
const Frame &drawn(CardKind kind, const Alert *a, uint32_t el, int64_t now = NOW) {
  static Frame f;
  static KeptBoard k;
  static PhaseTracker p;
  static AltTracker alt;
  f.clear(0x123456);
  const uint32_t start = 0xFFFFF000u;   // the pages and the pulse also work across the millis wrap
  AlertView v;
  if (a) {
    v.a[0] = *a;
    v.isNew[0] = true;
    v.n = 1;
  }
  AlertShow show;
  const Card c{kind, Team::None, 16000};
  show.card(c, start, v);
  renderCard(f, c, k, p, alt, now, start + el, start, nullptr, nullptr, &show);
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

#define ASSERT_ALERT(kind, a, el, name) assertPixels(drawn(kind, &a, el), EXPECTED_##name, #name)

void test_al_event_page_matches_the_mockups() {
  const Alert lake = mk("l", "LAKE EFFECT SNOW WARNING", WARN);
  const Alert watch = mk("w", "WINTER STORM WATCH", WATCH);
  const Alert wind = mk("v", "WIND ADVISORY", ADVISORY);
  const Alert storm = mk("s", "SEVERE THUNDERSTORM WARNING", WARN);
  for (const CardKind kind : {CardKind::AlertNew, CardKind::Alert}) {
    ASSERT_ALERT(kind, lake, 0, alert_lake);
    ASSERT_ALERT(kind, watch, 0, alert_watch);
    ASSERT_ALERT(kind, wind, 0, alert_wind);
    ASSERT_ALERT(kind, storm, 0, alert_tstorm);
    ASSERT_ALERT(kind, lake, 8000, alert_lake);
  }
}

void test_al_rails_pulse_on_the_new_card_only() {
  const Alert lake = mk("l", "LAKE EFFECT SNOW WARNING", WARN);
  ASSERT_ALERT(CardKind::AlertNew, lake, 599, alert_lake);
  ASSERT_ALERT(CardKind::AlertNew, lake, 600, alert_dim);
  ASSERT_ALERT(CardKind::AlertNew, lake, 999, alert_dim);
  ASSERT_ALERT(CardKind::AlertNew, lake, 1000, alert_lake);
  ASSERT_ALERT(CardKind::Alert, lake, 600, alert_lake);
  ASSERT_ALERT(CardKind::Alert, lake, 999, alert_lake);
  TEST_ASSERT_EQUAL_HEX32(dimColor(COLOR_RED, 0.35), drawn(CardKind::AlertNew, &lake, 4600).get(0, 0));
  TEST_ASSERT_EQUAL_HEX32(COLOR_RED, drawn(CardKind::Alert, &lake, 4600).get(63, 31));
}

void test_al_when_page_matches_the_mockups() {
  const Alert today = mk("a", "A WARNING", WARN, localToEpoch(2026, 12, 6, 23, 0, 0));
  ASSERT_ALERT(CardKind::Alert, today, 4000, alert_until);
  ASSERT_ALERT(CardKind::Alert, today, 7999, alert_until);
  ASSERT_ALERT(CardKind::AlertNew, today, 4000, alert_until);
  const Alert day = mk("b", "B WATCH", WATCH, localToEpoch(2026, 12, 10, 7, 0, 0));
  ASSERT_ALERT(CardKind::Alert, day, 4000, alert_until_day);
  const Alert date = mk("c", "C ADVISORY", ADVISORY, localToEpoch(2026, 12, 15, 12, 0, 0));
  ASSERT_ALERT(CardKind::Alert, date, 4000, alert_until_date);
  const Alert further = mk("d", "D ADVISORY", ADVISORY, 0);
  ASSERT_ALERT(CardKind::Alert, further, 4000, alert_further);
  const Alert from = mk("e", "E WATCH", WATCH, NOW + 2 * 86400, localToEpoch(2026, 12, 7, 6, 0, 0));
  ASSERT_ALERT(CardKind::Alert, from, 4000, alert_from);
}

void test_al_card_with_nothing_to_show_is_blank() {
  Frame blank;
  blank.clear();
  for (const CardKind kind : {CardKind::Alert, CardKind::AlertNew}) {
    TEST_ASSERT_EQUAL_MEMORY(blank.rgb, drawn(kind, nullptr, 0).rgb, sizeof blank.rgb);
    TEST_ASSERT_EQUAL_MEMORY(blank.rgb, drawn(kind, &STORM, 0, 0).rgb, sizeof blank.rgb);   // no clock
  }
}

}  // namespace

void runAlertTests() {
  RUN_TEST(test_al_settings);
  RUN_TEST(test_al_parse_reply);
  RUN_TEST(test_al_parse_none_unknown_and_poll);
  RUN_TEST(test_al_parse_odd_entries);
  RUN_TEST(test_al_parse_refuses_what_is_not_a_reply);
  RUN_TEST(test_al_may_fetch_rules);
  RUN_TEST(test_al_fetch_while_live);
  RUN_TEST(test_al_new_place_or_switch_drops_and_refetches);
  RUN_TEST(test_al_timing_survives_long_uptime);
  RUN_TEST(test_al_alerts_leave_at_until_and_after_twenty_minutes);
  RUN_TEST(test_al_new_until_seen_by_id);
  RUN_TEST(test_al_sixteen_ids_are_remembered);
  RUN_TEST(test_al_samples);
  RUN_TEST(test_al_samples_keep_the_real_alerts_aside);
  RUN_TEST(test_al_status_line);
  RUN_TEST(test_al_url);
  RUN_TEST(test_al_playlist_places_the_cards);
  RUN_TEST(test_al_playlist_focus_held_final_and_full_list);
  RUN_TEST(test_al_a_new_alert_is_a_boundary_at_once);
  RUN_TEST(test_al_over_a_held_final_which_then_goes_on);
  RUN_TEST(test_al_cards_leave_at_once);
  RUN_TEST(test_al_shown_to_the_end_is_seen);
  RUN_TEST(test_al_cut_off_comes_back_in_full);
  RUN_TEST(test_al_the_set_changes_under_the_new_card);
  RUN_TEST(test_al_everything_listed_ends_under_the_card);
  RUN_TEST(test_al_a_game_takes_the_card_off);
  RUN_TEST(test_al_in_turn_card_keeps_its_list);
  RUN_TEST(test_al_samples_through_the_loop);
  RUN_TEST(test_al_slot_clock_starts_again_with_the_director_slot);
  RUN_TEST(test_al_rows);
  RUN_TEST(test_al_every_event_fits_between_the_rails);
  RUN_TEST(test_al_when_it_ends_or_starts);
  RUN_TEST(test_al_event_page_matches_the_mockups);
  RUN_TEST(test_al_rails_pulse_on_the_new_card_only);
  RUN_TEST(test_al_when_page_matches_the_mockups);
  RUN_TEST(test_al_card_with_nothing_to_show_is_blank);
  RUN_TEST(test_al_live_without_alerts_is_as_before);
  RUN_TEST(test_al_live_loop_without_alerts_is_as_before);
  RUN_TEST(test_al_live_new_fast_warning_and_again_after_ten_minutes);
  RUN_TEST(test_al_live_other_warning_once_then_in_breaks);
  RUN_TEST(test_al_live_in_turn_among_the_other_cards);
  RUN_TEST(test_al_live_several_games_all_in_a_break);
  RUN_TEST(test_al_live_watch_and_advisory_wait_for_the_end);
  RUN_TEST(test_al_live_an_animation_cuts_the_card_off);
  RUN_TEST(test_al_screen_is_taken_for_thirty_seconds_after_an_animation);
  RUN_TEST(test_al_a_game_goes_live_under_an_idle_card);
  RUN_TEST(test_al_a_game_ends_under_a_card);
  RUN_TEST(test_al_play_resumes_under_the_in_turn_card);
  RUN_TEST(test_al_live_a_fast_one_ends_while_up);
  RUN_TEST(test_al_live_upgraded_to_fast_under_the_same_id);
  RUN_TEST(test_al_live_first_seen_before_the_game);
  RUN_TEST(test_al_live_featured_game_stays);
  RUN_TEST(test_al_live_takeover_does_not_move_the_cycle_on);
  RUN_TEST(test_al_samples_during_a_game);
  RUN_TEST(test_al_samples_and_real_alerts_during_a_game);
  RUN_TEST(test_al_samples_with_a_mock);
  RUN_TEST(test_al_mock_in_and_out_marks_nothing_real);
  RUN_TEST(test_al_due_again_survives_long_uptime);
}
