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
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, 1000));   // no place
  k.set(nyc(), false);
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, 1000));   // switched off
  k.set(nyc(), true);
  TEST_ASSERT_FALSE(k.mayFetch(false, false, false, 1000));  // the last score poll was not good
  TEST_ASSERT_FALSE(k.mayFetch(true, true, false, 1000));    // a mock
  TEST_ASSERT_TRUE(k.mayFetch(true, false, false, 1000));    // at once
  k.done(k.generation(), true, r, 1000);
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, 1000 + 119999));
  TEST_ASSERT_TRUE(k.mayFetch(true, false, false, 1000 + 120000));
  AlertList l;
  k.done(k.generation(), false, AlertsReply(), 200000);   // a failure: the alerts stay, again in 2 min
  TEST_ASSERT_TRUE(k.active(l, NOW));
  TEST_ASSERT_EQUAL_INT(1, l.n);
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, 200000 + 119999));
  TEST_ASSERT_TRUE(k.mayFetch(true, false, false, 200000 + 120000));
  AlertsReply unknown;
  unknown.pollS = 600;
  k.done(k.generation(), true, unknown, 400000);   // "alerts": null: they stay
  TEST_ASSERT_TRUE(k.active(l, NOW));
  TEST_ASSERT_EQUAL_INT(1, l.n);
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, 400000 + 599999));
  k.set(nyc(), true);   // the same settings again change nothing
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, 400000 + 599999));
  k.done(k.generation(), true, reply({}), 2000000);   // "[]": none
  TEST_ASSERT_TRUE(k.active(l, NOW));
  TEST_ASSERT_EQUAL_INT(0, l.n);
}

void test_al_due_at_once_when_a_game_ends() {
  for (const bool pollGoodWhileLive : {true, false}) {
    AlertKeeper k;
    k.set(nyc(), true);
    TEST_ASSERT_TRUE(k.mayFetch(true, false, false, 1000));
    k.done(k.generation(), true, reply({}), 1000);
    TEST_ASSERT_FALSE(k.mayFetch(true, false, false, 2000));
    TEST_ASSERT_FALSE(k.mayFetch(pollGoodWhileLive, false, true, 3000));   // a game goes live
    TEST_ASSERT_FALSE(k.mayFetch(pollGoodWhileLive, false, true, 200000));  // nothing is asked, however long it runs
    TEST_ASSERT_TRUE(k.mayFetch(true, false, false, 4000));                // it ended: at once
  }
  // A mock with a live game is not a game.
  AlertKeeper k;
  k.set(nyc(), true);
  k.done(k.generation(), true, reply({}), 1000);
  TEST_ASSERT_FALSE(k.mayFetch(true, true, true, 2000));
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, 3000));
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
  TEST_ASSERT_TRUE(k.mayFetch(true, false, false, 1001));
  TEST_ASSERT_EQUAL_INT(3000, k.lat());
  TEST_ASSERT_EQUAL_INT(-7401, k.lon());
  k.done(asked, true, reply({STORM}), 2000);   // the reply for the old place is dropped
  TEST_ASSERT_FALSE(k.have());
  TEST_ASSERT_TRUE(k.mayFetch(true, false, false, 2001));
  give(k, reply({STORM}), 3000);
  k.set(other, false);
  TEST_ASSERT_FALSE(k.have());
  k.set(other, true);
  TEST_ASSERT_TRUE(k.mayFetch(true, false, false, 3001));   // switched on: at once
  give(k, reply({STORM}), 4000);
  k.set(Place(), true);
  TEST_ASSERT_FALSE(k.have());
  TEST_ASSERT_FALSE(k.mayFetch(true, false, false, 4001));
}

// millis() passes 2^31 after 24.9 days and starts again at 0 after 49.7.
void test_al_timing_survives_long_uptime() {
  for (const uint32_t t : {0x7FFFFF00u, 0xFFFFFF00u}) {
    AlertKeeper k;
    k.set(nyc(), true);
    TEST_ASSERT_TRUE(k.mayFetch(true, false, false, t));
    give(k, reply({STORM}), t);
    TEST_ASSERT_FALSE(k.mayFetch(true, false, false, t + 1000));
    TEST_ASSERT_TRUE(k.mayFetch(true, false, false, t + 120000));
    TEST_ASSERT_TRUE(k.mayFetch(true, false, false, t + 120000 + 0x80000000u));   // stays due until someone acts
    AlertView v;
    TEST_ASSERT_TRUE(k.toggleSamples(NOW, t) == SampleToggle::RealAlert);   // STORM has not been shown
    k.seen(STORM.id);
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
  k.seen(WIND.id);
  k.view(v, NOW, 1000);
  TEST_ASSERT_TRUE(v.isNew[0]);
  TEST_ASSERT_FALSE(v.isNew[1]);
  // The list moved on under the card: the id still finds its alert.
  give(k, reply({FLOOD, STORM, WIND}));
  k.seen(STORM.id);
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
    k.seen(id);
    k.seen(id);   // shown twice takes one place
  }
  AlertView v;
  give(k, reply({mk("id0", "A WATCH", WATCH), mk("id15", "B WATCH", WATCH)}));
  k.view(v, NOW, 1000);
  TEST_ASSERT_EQUAL_INT(0, v.newCount());
  k.seen("one more");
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
  for (int i = 0; i < 3; i++) k.seen(v.a[i].id);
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
  k.seen(STORM.id);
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
  k.seen(STORM.id);
  k.seen(WIND.id);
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
    static KeptBoard g;
    g = KeptBoard();
    addTeam(g, CHI, GameState::In);
    PhaseTracker live;
    live.update(g, NOW, 1000);
    TEST_ASSERT_FALSE(cardFits(c, live, on));   // a game went live
    Director d;
    Card x = d.tick(live, g.b.list(), NOW, 1000, on);
    for (uint32_t ms = 1000; ms < 60000; ms += 500) {
      x = d.tick(live, g.b.list(), NOW, ms, on);
      TEST_ASSERT_TRUE(x.kind == CardKind::Live);
    }
  }
}

// ------------------------------------------------------------------ the loop: what is shown, and what counts as seen
// The display loop's order (main.cpp): finished, view, update, offer, tick, card.
struct Sim {
  KeptBoard k;
  PhaseTracker p;
  Director d;
  AlertKeeper keeper;
  AlertShow show;
  AlertView v;
  Card card;
  uint32_t ms = 1000;
  int64_t now = NOW;
  bool screenFree = true;   // main.cpp's answer from the pass before
  int newCards = 0;         // new-alert slots started

  explicit Sim(uint32_t at = 1000) : ms(at) {
    addTeam(k, CHI, GameState::None);
    keeper.set(nyc(), true);
  }
  void pass() {
    p.update(k, now, ms);
    const bool allowed = !p.anyLive();
    if (show.finished(ms, screenFree && allowed)) {
      const AlertList l = show.listed();
      for (int i = 0; i < l.n; i++) keeper.seen(l.a[i].id);
    }
    keeper.view(v, now, ms);
    show.update(v);
    IdleExtras x;
    show.offer(x, v, allowed, screenFree);
    const Card before = card;
    const uint32_t beforeStart = d.cardStartMs();
    card = d.tick(p, k.b.list(), now, ms, x);
    show.card(card, d.cardStartMs(), v);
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
  bool isNew(const char *id) {
    AlertView now_;
    keeper.view(now_, now, ms);
    for (int i = 0; i < now_.n; i++)
      if (!strcmp(now_.a[i].id, id)) return now_.isNew[i];
    TEST_FAIL_MESSAGE(id);
    return false;
  }
};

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
  give(s.keeper, reply({STORM}));
  s.pass();
  s.run(2000);
  s.k.b.find(CHI)->hk.state = GameState::In;
  s.run(100);
  TEST_ASSERT_EQUAL_INT((int)CardKind::Live, (int)s.card.kind);
  s.run(60000);
  TEST_ASSERT_TRUE(s.isNew(STORM.id));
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
  RUN_TEST(test_al_due_at_once_when_a_game_ends);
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
}
