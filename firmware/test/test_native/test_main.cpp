// Host tests: pixel-exact screens vs assets/mockups/raw, relay JSON parser, text helpers.
#include <initializer_list>
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include "../gen/board_cases.h"
#include "../gen/expected_anims.h"
#include "../gen/expected_frames.h"
#include "../gen/relay_cases.h"
#include "colors.h"
#include "config.h"
#include "gen/anims_gen.h"
#include "gen/hockey_anims_gen.h"
#include "model/bills_state.h"
#include "model/address_timer.h"
#include "model/block_guard.h"
#include "model/boot_button.h"
#include "model/board_merge.h"
#include "model/brightness.h"
#include "model/crash_guard.h"
#include "model/demo.h"
#include "model/director.h"
#include "model/localtime.h"
#include "model/event_player.h"
#include "model/evening.h"
#include "model/final_hold.h"
#include "model/event_queue.h"
#include "model/hockey_state.h"
#include "model/mock_query.h"
#include "model/mock_session.h"
#include "model/ota_policy.h"
#include "model/panel_reinit.h"
#include "model/phase.h"
#include "model/relay_url.h"
#include "model/semver.h"
#include "model/settings.h"
#include "model/soak_stats.h"
#include "model/wifi_watch.h"
#include "model/unfeatured_restart.h"
#include "test_boards.h"
#include "render/anim.h"
#include "render/cards.h"
#include "render/frame.h"
#include "render/hockey.h"
#include "render/screens.h"

void runRingLogTests();   // test_ring_log.cpp
void runWebCmdTests();    // test_web_cmd.cpp
void runAhlPpTests();     // test_ahl_pp.cpp
void runLocaltimeTests(); // test_localtime.cpp
void runSettingsTests();  // test_settings.cpp
void runSettingsApiTests();   // test_settings_api.cpp
void runCatalogTests();   // test_catalog.cpp
void runBrightnessHoldTests();   // test_brightness_hold.cpp
void runTeamTests();   // test_teams.cpp
void runTeamSettingsTests();   // test_team_settings.cpp
void runUpgradeTests();   // test_upgrade.cpp
void runLongUptimeTests();   // test_long_uptime.cpp
void runWeatherTests();   // test_weather.cpp
void runSkyTests();   // test_sky.cpp
void runAlertTests();   // test_alerts.cpp
void runSoundTests();   // test_sound.cpp

void setUp() {}
void tearDown() {}

// ------------------------------------------------------------------ helpers
// The brightness schedule takes the settings now; the tests below check it with the defaults.
static uint8_t brightnessFor(const LocalTime &t, bool liveEarly) { return brightnessFor(Settings(), t, liveEarly); }
static uint8_t brightnessForEpoch(int64_t epoch, bool liveEarly) { return brightnessForEpoch(Settings(), epoch, liveEarly); }

static void assertFrameEquals(const uint8_t *expected, const Frame &f, const char *name) {
  int diffs = 0;
  char first[200] = "";   // first differing pixels, shown in the failure message
  size_t used = 0;
  for (int y = 0; y < FRAME_H; y++)
    for (int x = 0; x < FRAME_W; x++) {
      const uint8_t *e = &expected[(y * FRAME_W + x) * 3];
      const uint8_t *g = &f.rgb[(y * FRAME_W + x) * 3];
      if (memcmp(e, g, 3) != 0) {
        if (diffs < 4 && used < sizeof first - 60)
          used += snprintf(first + used, sizeof first - used, " (%d,%d) want %u,%u,%u got %u,%u,%u;", x, y, e[0],
                           e[1], e[2], g[0], g[1], g[2]);
        diffs++;
      }
    }
  if (diffs) {
    char msg[300];
    snprintf(msg, sizeof msg, "%s: %d px differ:%s", name, diffs, first);
    TEST_FAIL_MESSAGE(msg);
  }
}

static const char *caseJson(const char *name) {
  for (int i = 0; i < RELAY_CASE_COUNT; i++)
    if (!strcmp(RELAY_CASES[i].name, name)) return RELAY_CASES[i].json;
  TEST_FAIL_MESSAGE(name);
  return nullptr;
}

static BillsState parseCase(const char *name) {
  BillsState s;
  const char *j = caseJson(name);
  TEST_ASSERT_TRUE_MESSAGE(parseBills(j, strlen(j), s), name);
  return s;
}

static BillsState parseStr(const char *j, bool *ok = nullptr) {
  BillsState s;
  bool r = parseBills(j, strlen(j), s);
  if (ok) *ok = r;
  return s;
}

static SelectInput inp(bool portal = false, bool offline = false, bool down = false) {
  SelectInput i;
  i.portalOpen = portal;
  i.offlineLong = offline;
  i.downPhase = down;
  return i;
}
static ScreenKind choose(const BillsState &s, bool portal, bool offline, bool down) {
  return chooseScreen(s, inp(portal, offline, down));
}

// Epochs (America/New_York wall clock) used by the idle-screen tests.
constexpr int64_t T_KICK = 1796592300;       // Sun 2026-12-06 16:25 EST (fixture next.kickoff)
constexpr int64_t T_NOW = 1796317200;        // Thu 2026-12-03 12:00 EST
constexpr int64_t T_SUN_0759 = 1796561999;   // kickoff day 07:59:59
constexpr int64_t T_SUN_0800 = 1796562000;   // kickoff day 08:00:00
constexpr int64_t T_SUN_1800 = 1796598000;   // kickoff day 18:00 (game over, final posted)
constexpr int64_t T_MON_0559 = 1796641199;
constexpr int64_t T_MON_0600 = 1796641200;

// The data render.py's __main__ uses for each mockup (render.py defaults: OPP = 200,16,46).
static BillsState mockState() {
  BillsState s;
  s.valid = true;
  s.state = GameState::In;
  s.bufScore = 21;
  s.oppScore = 17;
  strcpy(s.oppAbbr, "NE");
  s.oppBg = rgb(200, 16, 46);
  strcpy(s.q, "Q3");
  strcpy(s.clock, "8:42");
  strcpy(s.dd, "2ND & 7");
  s.poss = Poss::Buf;
  s.bufTo = 2;
  s.oppTo = 3;
  return s;
}

// ------------------------------------------------------------------ pixel-exact screens
static void test_live() {
  Frame f;
  const BillsState s = mockState();
  screenLive(f, s, false);
  assertFrameEquals(EXPECTED_live, f, "live");
  renderScreen(f, choose(s, false, false, false), s, SelectInput());   // same via the selector
  assertFrameEquals(EXPECTED_live, f, "live (selector)");
}

static void test_live_down() {
  Frame f;
  const BillsState s = mockState();
  screenLive(f, s, true);
  assertFrameEquals(EXPECTED_live_down, f, "live_down");
  renderScreen(f, choose(s, false, false, true), s, SelectInput());
  assertFrameEquals(EXPECTED_live_down, f, "live_down (selector)");
}

static void test_halftime() {
  Frame f;
  BillsState s = mockState();
  s.bufScore = 14;
  s.oppScore = 10;
  s.bufTo = s.oppTo = 3;
  strcpy(s.q, "HALF");
  s.clock[0] = 0;
  s.dd[0] = 0;
  s.poss = Poss::None;
  TEST_ASSERT_EQUAL(ScreenKind::Halftime, choose(s, false, false, true));
  renderScreen(f, ScreenKind::Halftime, s, SelectInput());
  assertFrameEquals(EXPECTED_halftime, f, "halftime");
}

static void test_final_win() {
  Frame f;
  BillsState s = mockState();
  s.state = GameState::Post;
  s.bufScore = 31;
  s.oppScore = 17;
  strcpy(s.bufRec, "10-3");
  strcpy(s.q, "FINAL");
  s.poss = Poss::None;
  TEST_ASSERT_EQUAL(ScreenKind::FinalWin, choose(s, false, false, false));
  renderScreen(f, ScreenKind::FinalWin, s, SelectInput());
  assertFrameEquals(EXPECTED_final_win, f, "final_win");
}

static void test_final_loss() {
  Frame f;
  BillsState s = mockState();
  s.state = GameState::Post;
  s.bufScore = 17;
  s.oppScore = 24;
  strcpy(s.bufRec, "9-4");
  strcpy(s.q, "FINAL");
  s.poss = Poss::None;
  TEST_ASSERT_EQUAL(ScreenKind::FinalLoss, choose(s, false, false, false));
  renderScreen(f, ScreenKind::FinalLoss, s, SelectInput());
  assertFrameEquals(EXPECTED_final_loss, f, "final_loss");
}

static void test_wifi_setup() {
  Frame f;
  renderScreen(f, ScreenKind::WifiSetup, BillsState(), SelectInput());
  assertFrameEquals(EXPECTED_wifi_setup, f, "wifi_setup");
}

static void test_no_wifi() {
  Frame f;
  renderScreen(f, ScreenKind::NoWifi, BillsState(), SelectInput());
  assertFrameEquals(EXPECTED_no_wifi, f, "no_wifi");
}

// ------------------------------------------------------------------ address screen (short BOOT press)
static void test_address_screen() {
  Frame f;
  screenAddress(f, "10.0.0.7");
  assertFrameEquals(EXPECTED_sys_address, f, "sys_address");
  screenAddress(f, "192.168.100.100");
  assertFrameEquals(EXPECTED_sys_address_long, f, "sys_address_long");
  for (const char *none : {"", "0.0.0.0", "10.0", "nonsense", (const char *)nullptr}) {
    screenAddress(f, none);
    assertFrameEquals(EXPECTED_sys_address_nowifi, f, none ? none : "null");
  }
}

using BootEvent = BootButton::Event;

// Down at `t0`, up `heldMs` later, polled every `step` ms: the events seen, in order.
static int pressEvents(BootButton &b, uint32_t t0, uint32_t heldMs, uint32_t step, BootEvent *out, int max) {
  int n = 0;
  const auto see = [&](bool down, uint32_t t) {
    const BootEvent e = b.update(down, t);
    if (e != BootEvent::None && n < max) out[n++] = e;
  };
  for (uint32_t el = 0; el < heldMs; el += step) see(true, t0 + el);
  see(false, t0 + heldMs);
  see(false, t0 + heldMs + step);
  return n;
}

static void test_boot_button_lengths() {
  static const struct { uint32_t held; BootEvent want; } rows[] = {
      {1, BootEvent::None},     {29, BootEvent::None},    {30, BootEvent::Short},  {200, BootEvent::Short},
      {999, BootEvent::Short},  {1000, BootEvent::None},  {4999, BootEvent::None}, {5001, BootEvent::Hold},
      {20000, BootEvent::Hold}};
  for (const uint32_t t0 : {0u, 100u, 0xFFFFFFF0u})   // also across the millis() wrap
    for (const auto &r : rows) {
      BootButton b;
      BootEvent got[4] = {};
      char msg[40];
      snprintf(msg, sizeof msg, "held %u from %u", (unsigned)r.held, (unsigned)t0);
      const int n = pressEvents(b, t0, r.held, 1, got, 4);
      TEST_ASSERT_EQUAL_MESSAGE(r.want == BootEvent::None ? 0 : 1, n, msg);   // a hold fires once and is no short press
      if (n) TEST_ASSERT_TRUE_MESSAGE(got[0] == r.want, msg);
    }
}

static void test_boot_button_hold_fires_at_5000() {
  BootButton b;
  TEST_ASSERT_TRUE(b.update(true, 1000) == BootEvent::None);
  TEST_ASSERT_TRUE(b.update(true, 1000 + BOOT_HOLD_MS - 1) == BootEvent::None);
  TEST_ASSERT_TRUE(b.update(true, 1000 + BOOT_HOLD_MS) == BootEvent::Hold);   // while still down
  TEST_ASSERT_TRUE(b.update(true, 1000 + 2 * BOOT_HOLD_MS) == BootEvent::None);
  TEST_ASSERT_TRUE(b.update(false, 1000 + 3 * BOOT_HOLD_MS) == BootEvent::None);
  // the next press starts from nothing
  b.update(true, 50000);
  TEST_ASSERT_TRUE(b.update(false, 50200) == BootEvent::Short);
}

static void test_boot_button_bounce() {
  BootButton b;
  int shorts = 0;
  const auto see = [&](bool down, uint32_t t) { shorts += b.update(down, t) == BootEvent::Short; };
  see(false, 0);
  see(true, 100);    // contacts bouncing on the way down ...
  see(false, 103);
  see(true, 106);
  see(false, 109);
  see(true, 112);
  TEST_ASSERT_EQUAL(0, shorts);
  see(true, 200);
  see(false, 300);   // ... and on the way up
  see(true, 303);
  see(false, 306);
  see(false, 400);
  TEST_ASSERT_EQUAL(1, shorts);
}

static void test_address_timer_press() {
  AddressTimer a;
  TEST_ASSERT_FALSE(a.update(false, 0));
  a.press();
  TEST_ASSERT_TRUE(a.update(false, 1000));
  TEST_ASSERT_TRUE(a.update(false, 20999));
  TEST_ASSERT_FALSE(a.update(false, 21000));
  TEST_ASSERT_FALSE(a.update(false, 21001));
  a.press();                                    // a second press closes it
  TEST_ASSERT_TRUE(a.update(false, 30000));
  a.press();
  TEST_ASSERT_FALSE(a.update(false, 30010));
  a.press();                                    // and a third opens it again, for the full time
  TEST_ASSERT_TRUE(a.update(false, 31000));
  TEST_ASSERT_TRUE(a.update(false, 50999));
  TEST_ASSERT_FALSE(a.update(false, 51000));
}

static void test_address_timer_first_join() {
  AddressTimer a;
  a.joined();
  TEST_ASSERT_TRUE(a.update(false, 0xFFFFFF00u));            // across the millis() wrap
  TEST_ASSERT_TRUE(a.update(false, 0xFFFFFF00u + 59999u));
  TEST_ASSERT_FALSE(a.update(false, 0xFFFFFF00u + 60000u));
}

static void test_address_timer_waits_for_celebration() {
  AddressTimer a;
  a.press();
  TEST_ASSERT_FALSE(a.update(true, 1000));    // a celebration (or UPDATING) is up: wait, the 20 s have not begun
  TEST_ASSERT_FALSE(a.update(true, 9000));
  TEST_ASSERT_TRUE(a.update(false, 9100));
  TEST_ASSERT_FALSE(a.update(true, 15000));   // one starts while it shows: it takes the screen, the timer runs on
  TEST_ASSERT_TRUE(a.update(false, 20000));
  TEST_ASSERT_TRUE(a.update(false, 29099));
  TEST_ASSERT_FALSE(a.update(false, 29100));
  a.press();
  TEST_ASSERT_TRUE(a.update(false, 40000));
  TEST_ASSERT_FALSE(a.update(true, 61000));   // over while the celebration was up
  TEST_ASSERT_FALSE(a.update(false, 61001));
  a.press();                                  // so this one opens it
  TEST_ASSERT_TRUE(a.update(false, 62000));
}

// Every relay body must render (all selector outcomes, several clocks/phases) without crashing.
static void test_render_every_relay_case() {
  static Frame f;
  const int64_t nows[] = {0, T_NOW, T_SUN_0800, T_MON_0600};
  for (int i = 0; i < RELAY_CASE_COUNT; i++) {
    BillsState s = parseCase(RELAY_CASES[i].name);
    for (int64_t now : nows)
      for (uint32_t phase = 0; phase < 60000; phase += 1500) {
        SelectInput in = inp(false, false, (phase / 2000) % 2);
        in.now = now;
        in.phaseMs = phase;
        in.postSince = T_SUN_1800;
        renderScreen(f, chooseScreen(s, in), s, in);
      }
  }
}

// render.py next_game()/gameday()/offseason() data (__main__ defaults): opponent NE, bg OPP, "AT".
static BillsState idleMock() {
  BillsState s = mockState();
  s.state = GameState::Pre;
  s.q[0] = 0;
  s.dd[0] = 0;
  s.poss = Poss::None;
  strcpy(s.nextDay, "SUN 12/6");
  strcpy(s.nextTime, "4:25 PM");
  strcpy(s.nextOpp, "AT PATRIOTS");
  strcpy(s.nextTv, "CBS");
  return s;
}

static void checkNextGame(const uint8_t *expected, const char *name, int d, int h, int m, int sec, NextLine line,
                          uint32_t phaseMs, const char *day = "SUN 12/6") {
  BillsState s = idleMock();
  strcpy(s.nextDay, day);
  Frame f;
  screenNextGame(f, s, d, h, m, sec, line);
  assertFrameEquals(expected, f, name);
  // Same through the selector: kickoff = now + the countdown, bottom line picked by the rotation phase.
  s.nextKickoff = T_NOW + (int64_t)d * 86400 + h * 3600 + m * 60 + sec;
  SelectInput in;
  in.now = T_NOW;
  in.phaseMs = phaseMs;
  renderScreen(f, ScreenKind::NextGame, s, in);
  assertFrameEquals(expected, f, name);
}

static void test_next_game() {
  checkNextGame(EXPECTED_next_game, "next_game", 2, 14, 5, 33, NextLine::Day, 0);
  checkNextGame(EXPECTED_next_game_time, "next_game_time", 2, 14, 5, 33, NextLine::Time, NEXT_LINE_MS);
  checkNextGame(EXPECTED_next_game_tv, "next_game_tv", 2, 14, 5, 33, NextLine::Tv, 2 * NEXT_LINE_MS);
  checkNextGame(EXPECTED_next_game_cd2_lt24, "next_game_cd2_lt24", 0, 14, 5, 33, NextLine::Day, 0);
  checkNextGame(EXPECTED_next_game_cd2_13d, "next_game_cd2_13d", 13, 14, 5, 33, NextLine::Day, 0, "SUN 12/20");
}

static void test_next_game_one_day_label() {
  Frame a, b;
  BillsState s = idleMock();
  screenNextGame(a, s, 1, 3, 0, 0, NextLine::Day);   // "1 DAY"
  screenNextGame(b, s, 2, 3, 0, 0, NextLine::Day);   // "2 DAYS"
  int lit = 0;
  for (int x = 0; x < FRAME_W; x++) lit += a.get(x, 18) != b.get(x, 18);
  TEST_ASSERT_GREATER_THAN(0, lit);   // different glyphs: the label is DAY vs DAYS
  TEST_ASSERT_EQUAL(textWidth("DAY") + 6, textWidth("DAYS"));
}

static void test_gameday() {
  BillsState s = idleMock();
  Frame f;
  screenGameDay(f, s, 2 * 3600 + 14 * 60 + 5);
  assertFrameEquals(EXPECTED_gameday, f, "gameday");
  screenGameDay(f, s, 2 * 3600 + 14 * 60 + 5, GameDayLine::HomeAway);
  assertFrameEquals(EXPECTED_gameday_away, f, "gameday_away");
  TEST_ASSERT_EQUAL(GameDayLine::GameDay, gameDayLineAt(0));
  TEST_ASSERT_EQUAL(GameDayLine::GameDay, gameDayLineAt(NEXT_LINE_MS - 1));
  TEST_ASSERT_EQUAL(GameDayLine::HomeAway, gameDayLineAt(NEXT_LINE_MS));
  TEST_ASSERT_EQUAL(GameDayLine::GameDay, gameDayLineAt(2 * NEXT_LINE_MS));
  s.nextKickoff = T_SUN_0800 + 2 * 3600 + 14 * 60 + 5;   // via the selector on game day 08:00
  SelectInput in;
  in.now = T_SUN_0800;
  TEST_ASSERT_EQUAL(ScreenKind::GameDay, chooseScreen(s, in));
  renderScreen(f, ScreenKind::GameDay, s, in);
  assertFrameEquals(EXPECTED_gameday, f, "gameday (selector)");
}

static void test_offseason() {
  Frame f;
  screenOffseason(f, 19, 42);
  assertFrameEquals(EXPECTED_offseason, f, "offseason");
  BillsState s = idleMock();
  s.nextKickoff = 0;
  SelectInput in;
  in.now = 1796344920;   // Thu 2026-12-03 19:42 EST
  TEST_ASSERT_EQUAL(ScreenKind::Offseason, chooseScreen(s, in));
  renderScreen(f, ScreenKind::Offseason, s, in);
  assertFrameEquals(EXPECTED_offseason, f, "offseason (selector)");
}

static void test_offseason_clock_formats() {
  Frame a, b;
  screenOffseason(a, 0, 5);    // 12:05 AM
  screenOffseason(b, 12, 5);   // 12:05 PM
  TEST_ASSERT_TRUE(memcmp(a.rgb, b.rgb, sizeof a.rgb) != 0);   // AM vs PM differ
  BillsState s = idleMock();
  s.nextKickoff = 0;
  SelectInput in;
  in.now = localToEpoch(2026, 12, 3, 0, 5, 0);
  renderScreen(a, ScreenKind::Offseason, s, in);
  in.now = localToEpoch(2026, 12, 3, 12, 5, 0);
  renderScreen(b, ScreenKind::Offseason, s, in);
  Frame ea, eb;
  screenOffseason(ea, 0, 5);
  screenOffseason(eb, 12, 5);
  TEST_ASSERT_EQUAL_MEMORY(ea.rgb, a.rgb, sizeof a.rgb);
  TEST_ASSERT_EQUAL_MEMORY(eb.rgb, b.rgb, sizeof b.rgb);
  // DST: 2026-07-04 13:05 EDT shows 1:05 PM
  in.now = localToEpoch(2026, 7, 4, 13, 5, 0);
  renderScreen(a, ScreenKind::Offseason, s, in);
  screenOffseason(ea, 13, 5);
  TEST_ASSERT_EQUAL_MEMORY(ea.rgb, a.rgb, sizeof a.rgb);
}

// ------------------------------------------------------------------ screen selection
static void test_choose_screen() {
  BillsState live = parseCase("live-bills-ball");
  TEST_ASSERT_EQUAL(ScreenKind::Live, choose(live, false, false, false));
  TEST_ASSERT_EQUAL(ScreenKind::LiveDown, choose(live, false, false, true));
  BillsState noDd = live;
  noDd.dd[0] = 0;
  TEST_ASSERT_EQUAL(ScreenKind::Live, choose(noDd, false, false, true));
  TEST_ASSERT_EQUAL(ScreenKind::WifiSetup, choose(live, true, true, false));
  TEST_ASSERT_EQUAL(ScreenKind::NoWifi, choose(live, false, true, false));
  TEST_ASSERT_EQUAL(ScreenKind::Splash, choose(BillsState(), false, false, false));
  TEST_ASSERT_EQUAL(ScreenKind::Halftime, choose(parseCase("halftime"), false, false, true));
  TEST_ASSERT_EQUAL(ScreenKind::FinalWin, choose(parseCase("final-win"), false, false, false));
  TEST_ASSERT_EQUAL(ScreenKind::FinalLoss, choose(parseCase("final-loss"), false, false, false));
}

static void test_eastern_time() {
  LocalTime t = toLocal(T_KICK);   // fixture kickoff "SUN 12/6 4:25 PM"
  TEST_ASSERT_EQUAL(2026, t.year);
  TEST_ASSERT_EQUAL(12, t.month);
  TEST_ASSERT_EQUAL(6, t.day);
  TEST_ASSERT_EQUAL(16, t.hour);
  TEST_ASSERT_EQUAL(25, t.minute);
  TEST_ASSERT_EQUAL(0, t.wday);   // Sunday
  TEST_ASSERT_FALSE(t.dst);
  // spring forward: 2026-03-08 02:00 EST -> 03:00 EDT
  t = toLocal(1772953199);
  TEST_ASSERT_EQUAL(1, t.hour);
  TEST_ASSERT_FALSE(t.dst);
  t = toLocal(1772953200);
  TEST_ASSERT_EQUAL(3, t.hour);
  TEST_ASSERT_TRUE(t.dst);
  // fall back: 2026-11-01 02:00 EDT -> 01:00 EST
  t = toLocal(1793512799);
  TEST_ASSERT_EQUAL(1, t.hour);
  TEST_ASSERT_TRUE(t.dst);
  t = toLocal(1793512800);
  TEST_ASSERT_EQUAL(1, t.hour);
  TEST_ASSERT_FALSE(t.dst);
  // round trips, including a leap day and both offsets
  TEST_ASSERT_EQUAL_INT64(T_KICK, localToEpoch(2026, 12, 6, 16, 25, 0));
  TEST_ASSERT_EQUAL_INT64(1783184700, localToEpoch(2026, 7, 4, 13, 5, 0));
  t = toLocal(localToEpoch(2028, 2, 29, 23, 59, 59));
  TEST_ASSERT_EQUAL(29, t.day);
  TEST_ASSERT_EQUAL(23, t.hour);
  TEST_ASSERT_EQUAL_INT64(localToEpoch(2027, 1, 1, 6, 0, 0), localToEpoch(2026, 12, 31, 6, 0, 0, 1));
  TEST_ASSERT_EQUAL(12, hour12(0));
  TEST_ASSERT_EQUAL(12, hour12(12));
  TEST_ASSERT_EQUAL(7, hour12(19));
  TEST_ASSERT_TRUE(isPm(12));
  TEST_ASSERT_FALSE(isPm(11));
}

static SelectInput at(int64_t now, uint32_t phase = 0) {
  SelectInput in;
  in.now = now;
  in.phaseMs = phase;
  return in;
}

static void test_choose_idle() {
  BillsState s = idleMock();
  s.nextKickoff = T_KICK;
  const uint32_t clockPhase = ROTATE_COUNTDOWN_MS + 500;

  // 3 days out: countdown for 20 s, then the off-season clock for 10 s, repeating
  TEST_ASSERT_EQUAL(ScreenKind::NextGame, chooseScreen(s, at(T_NOW, 0)));
  TEST_ASSERT_EQUAL(ScreenKind::NextGame, chooseScreen(s, at(T_NOW, ROTATE_COUNTDOWN_MS - 1)));
  TEST_ASSERT_EQUAL(ScreenKind::Offseason, chooseScreen(s, at(T_NOW, ROTATE_COUNTDOWN_MS)));
  TEST_ASSERT_EQUAL(ScreenKind::Offseason, chooseScreen(s, at(T_NOW, ROTATE_COUNTDOWN_MS + ROTATE_CLOCK_MS - 1)));
  TEST_ASSERT_EQUAL(ScreenKind::NextGame, chooseScreen(s, at(T_NOW, ROTATE_COUNTDOWN_MS + ROTATE_CLOCK_MS)));
  s.state = GameState::None;   // bye week behaves the same
  TEST_ASSERT_EQUAL(ScreenKind::NextGame, chooseScreen(s, at(T_NOW, 0)));
  s.state = GameState::Pre;

  // 21-day horizon
  s.nextKickoff = T_NOW + 21 * 86400;
  TEST_ASSERT_EQUAL(ScreenKind::NextGame, chooseScreen(s, at(T_NOW, 0)));
  s.nextKickoff = T_NOW + 21 * 86400 + 1;
  TEST_ASSERT_EQUAL(ScreenKind::Offseason, chooseScreen(s, at(T_NOW, 0)));
  TEST_ASSERT_EQUAL(ScreenKind::Offseason, chooseScreen(s, at(T_NOW, clockPhase)));   // clock only
  s.nextKickoff = 0;   // no next game
  TEST_ASSERT_EQUAL(ScreenKind::Offseason, chooseScreen(s, at(T_NOW, 0)));

  // game day from 08:00 local on the kickoff date; before that the rotation (countdown < 24 h)
  s.nextKickoff = T_KICK;
  TEST_ASSERT_EQUAL(ScreenKind::NextGame, chooseScreen(s, at(T_SUN_0759, 0)));
  TEST_ASSERT_EQUAL(ScreenKind::Offseason, chooseScreen(s, at(T_SUN_0759, clockPhase)));
  TEST_ASSERT_EQUAL(ScreenKind::GameDay, chooseScreen(s, at(T_SUN_0800, 0)));
  TEST_ASSERT_EQUAL(ScreenKind::GameDay, chooseScreen(s, at(T_SUN_0800, clockPhase)));   // no rotation
  TEST_ASSERT_EQUAL(ScreenKind::GameDay, chooseScreen(s, at(T_KICK + 600, 0)));          // past kickoff, still pre
  Frame f, g;
  renderScreen(f, ScreenKind::GameDay, s, at(T_KICK + 600));
  screenGameDay(g, s, 0);
  TEST_ASSERT_EQUAL_MEMORY(g.rgb, f.rgb, sizeof f.rgb);   // shows 0:00:00
  // kickoff yesterday and not the same date: no game-day screen
  TEST_ASSERT_NOT_EQUAL(ScreenKind::GameDay, chooseScreen(s, at(T_KICK + 86400, 0)));
  // the date comparison is local (ET), not UTC: 21:00 EST game, 20:00 EST "now" is the same ET day
  s.nextKickoff = localToEpoch(2026, 12, 6, 23, 30, 0);
  TEST_ASSERT_EQUAL(ScreenKind::GameDay, chooseScreen(s, at(localToEpoch(2026, 12, 6, 20, 0, 0), 0)));
  TEST_ASSERT_NOT_EQUAL(ScreenKind::GameDay, chooseScreen(s, at(localToEpoch(2026, 12, 5, 23, 0, 0), 0)));
}

static void test_choose_post_and_clock_sources() {
  BillsState s = parseCase("final-win");   // next.kickoff = T_KICK
  s.nextKickoff = T_NOW + 3 * 86400;
  SelectInput in = at(T_SUN_1800 + 3600);
  in.postSince = T_SUN_1800;
  TEST_ASSERT_EQUAL(ScreenKind::FinalWin, chooseScreen(s, in));
  in.now = T_MON_0559;
  TEST_ASSERT_EQUAL(ScreenKind::FinalWin, chooseScreen(s, in));
  in.now = T_MON_0600;   // 06:00 next day: fall through to the pre/none rules using `next`
  TEST_ASSERT_EQUAL(ScreenKind::NextGame, chooseScreen(s, in));
  in.phaseMs = ROTATE_COUNTDOWN_MS;
  TEST_ASSERT_EQUAL(ScreenKind::Offseason, chooseScreen(s, in));
  s.nextKickoff = 0;
  TEST_ASSERT_EQUAL(ScreenKind::Offseason, chooseScreen(s, in));
  // a 1 AM finish: the final is held until the next 06:00, the same morning (I2: not ~29 h to the next day's 06:00)
  in = at(localToEpoch(2026, 12, 7, 5, 59, 0));
  in.postSince = localToEpoch(2026, 12, 7, 1, 0, 0);
  s = parseCase("final-loss");
  s.nextKickoff = T_NOW + 86400;
  TEST_ASSERT_EQUAL(ScreenKind::FinalLoss, chooseScreen(s, in));
  in.now = localToEpoch(2026, 12, 7, 6, 0, 0);
  TEST_ASSERT_NOT_EQUAL(ScreenKind::FinalLoss, chooseScreen(s, in));
  in.now = localToEpoch(2026, 12, 7, 22, 0, 0);
  TEST_ASSERT_NOT_EQUAL(ScreenKind::FinalLoss, chooseScreen(s, in));
  // postSince unknown: keep the final
  in.postSince = 0;
  TEST_ASSERT_EQUAL(ScreenKind::FinalLoss, chooseScreen(s, in));

  // clock source: board clock, else the relay's ts, else no clock at all
  s = idleMock();
  s.nextKickoff = T_KICK;
  s.ts = T_NOW;
  TEST_ASSERT_EQUAL_INT64(T_NOW, effectiveNow(s, SelectInput()));
  TEST_ASSERT_EQUAL(ScreenKind::NextGame, chooseScreen(s, SelectInput()));
  SelectInput boardClock = at(T_SUN_0800);
  TEST_ASSERT_EQUAL_INT64(T_SUN_0800, effectiveNow(s, boardClock));
  TEST_ASSERT_EQUAL(ScreenKind::GameDay, chooseScreen(s, boardClock));
  s.ts = 0;
  TEST_ASSERT_EQUAL(ScreenKind::NextGameStatic, chooseScreen(s, SelectInput()));
  s.nextKickoff = 0;
  TEST_ASSERT_EQUAL(ScreenKind::Splash, chooseScreen(s, SelectInput()));
}

static void test_countdown_ticks_from_board_clock() {
  BillsState s = idleMock();
  s.nextKickoff = T_SUN_0800 + 3600;   // 1 h out at 08:00: under 24 h => H:MM:SS
  Frame a, b;
  renderScreen(a, ScreenKind::NextGame, s, at(T_SUN_0759 - 3600 + 1));   // redrawn each second
  renderScreen(b, ScreenKind::NextGame, s, at(T_SUN_0759 - 3600 + 2));
  TEST_ASSERT_TRUE(memcmp(a.rgb, b.rgb, sizeof a.rgb) != 0);
  renderScreen(b, ScreenKind::NextGame, s, at(T_SUN_0759 - 3600 + 1));
  TEST_ASSERT_EQUAL_MEMORY(a.rgb, b.rgb, sizeof a.rgb);   // same second, same frame
}

static void test_next_line_rotation() {
  BillsState s = idleMock();
  TEST_ASSERT_EQUAL(NextLine::Day, nextLineAt(s, 0));
  TEST_ASSERT_EQUAL(NextLine::Day, nextLineAt(s, NEXT_LINE_MS - 1));
  TEST_ASSERT_EQUAL(NextLine::Time, nextLineAt(s, NEXT_LINE_MS));
  TEST_ASSERT_EQUAL(NextLine::Tv, nextLineAt(s, 2 * NEXT_LINE_MS));
  TEST_ASSERT_EQUAL(NextLine::Day, nextLineAt(s, 3 * NEXT_LINE_MS));
  s.nextTv[0] = 0;   // empty tv: the step is skipped
  TEST_ASSERT_EQUAL(NextLine::Day, nextLineAt(s, 0));
  TEST_ASSERT_EQUAL(NextLine::Time, nextLineAt(s, NEXT_LINE_MS));
  TEST_ASSERT_EQUAL(NextLine::Day, nextLineAt(s, 2 * NEXT_LINE_MS));
  TEST_ASSERT_EQUAL(NextLine::Time, nextLineAt(s, 3 * NEXT_LINE_MS));
  s.nextDay[0] = s.nextTime[0] = 0;   // nothing at all: still defined
  TEST_ASSERT_EQUAL(NextLine::Day, nextLineAt(s, 0));
}

// Playoff round names (next.round, SPEC 5.5 / 7.1.1).
static const char *const ROUNDS[] = {"WILD CARD", "DIVISIONAL", "AFC TITLE", "NFC TITLE", "SUPER BOWL"};
static const char *const TOO_WIDE_ROUND = "WWWWWWWWWWW";   // 87 px; fits the field, not the board

static void test_next_round_line_steps() {
  BillsState s = idleMock();
  strcpy(s.nextRound, "WILD CARD");
  const NextLine four[4] = {NextLine::Round, NextLine::Day, NextLine::Time, NextLine::Tv};
  for (int i = 0; i < 8; i++) {   // 0 / 3 / 6 / 9 s, then again
    TEST_ASSERT_EQUAL(four[i % 4], nextLineAt(s, i * NEXT_LINE_MS));
    TEST_ASSERT_EQUAL(four[i % 4], nextLineAt(s, (i + 1) * NEXT_LINE_MS - 1));
  }
  // No 30 s restart: 30 s is step 10 of one unbroken cycle.
  TEST_ASSERT_EQUAL(NextLine::Time, nextLineAt(s, 30000));
  s.nextTv[0] = 0;
  const NextLine three[4] = {NextLine::Round, NextLine::Day, NextLine::Time, NextLine::Round};
  for (int i = 0; i < 4; i++) TEST_ASSERT_EQUAL(three[i], nextLineAt(s, i * NEXT_LINE_MS));
  s.nextDay[0] = s.nextTime[0] = 0;   // only the round: no blank day step
  TEST_ASSERT_EQUAL(NextLine::Round, nextLineAt(s, 0));
  TEST_ASSERT_EQUAL(NextLine::Round, nextLineAt(s, NEXT_LINE_MS));
}

static void test_next_round_absent_or_too_wide_has_no_step() {
  BillsState s = idleMock();
  const char *const none[] = {"", TOO_WIDE_ROUND};
  for (const char *r : none) {
    strcpy(s.nextRound, r);
    TEST_ASSERT_EQUAL(NextLine::Day, nextLineAt(s, 0));
    TEST_ASSERT_EQUAL(NextLine::Time, nextLineAt(s, NEXT_LINE_MS));
    TEST_ASSERT_EQUAL(NextLine::Tv, nextLineAt(s, 2 * NEXT_LINE_MS));
    TEST_ASSERT_EQUAL(NextLine::Day, nextLineAt(s, 3 * NEXT_LINE_MS));
    Frame f;
    screenGameDay(f, s, 2 * 3600 + 14 * 60 + 5);
    assertFrameEquals(EXPECTED_gameday, f, "gameday, no round");
    screenGameDay(f, s, 2 * 3600 + 14 * 60 + 5, GameDayLine::HomeAway);
    assertFrameEquals(EXPECTED_gameday_away, f, "gameday_away, no round");
  }
  for (const char *r : ROUNDS) {   // every real name fits
    strcpy(s.nextRound, r);
    TEST_ASSERT_TRUE_MESSAGE(textWidth(r) <= 62, r);
    TEST_ASSERT_EQUAL_MESSAGE(NextLine::Round, nextLineAt(s, 0), r);
  }
}

static void test_next_round_screens() {
  BillsState s = idleMock();
  strcpy(s.nextRound, "WILD CARD");
  Frame f;
  screenNextGame(f, s, 2, 14, 5, 33, NextLine::Round);
  assertFrameEquals(EXPECTED_next_game_round, f, "next_game_round");
  screenNextGame(f, s, 2, 14, 5, 33, NextLine::Day);   // the other steps are as without a round
  assertFrameEquals(EXPECTED_next_game, f, "next_game with a round");

  strcpy(s.nextRound, "DIVISIONAL");
  const int64_t rem = 2 * 3600 + 14 * 60 + 5;
  screenGameDay(f, s, rem);
  assertFrameEquals(EXPECTED_gameday_round, f, "gameday_round");
  screenGameDay(f, s, rem, GameDayLine::HomeAway);
  assertFrameEquals(EXPECTED_gameday_away, f, "gameday home/away with a round");

  // The Super Bowl is at a neutral site: no HOME/AWAY step, the round stays up.
  strcpy(s.nextRound, "SUPER BOWL");
  BillsState plain = s;
  plain.nextRound[0] = 0;
  Frame want, got;
  screenGameDay(want, plain, rem);
  want.rect(0, 24, FRAME_W - 1, FRAME_H - 1, 0);
  drawTextCentered(want, "SUPER BOWL", 24, COLOR_YELLOW);
  const GameDayLine lines[2] = {GameDayLine::GameDay, GameDayLine::HomeAway};
  for (GameDayLine line : lines) {
    screenGameDay(got, s, rem, line);
    TEST_ASSERT_EQUAL_MEMORY(want.rgb, got.rgb, sizeof got.rgb);
  }
}

static void test_next_round_not_on_live_final_or_static() {
  Frame a, b;
  BillsState s = idleMock(), r = s;
  strcpy(r.nextRound, "DIVISIONAL");
  screenNextGameStatic(a, s);
  screenNextGameStatic(b, r);
  TEST_ASSERT_EQUAL_MEMORY(a.rgb, b.rgb, sizeof a.rgb);
  s = r = mockState();
  strcpy(r.nextRound, "DIVISIONAL");
  screenLive(a, s, false);
  screenLive(b, r, false);
  TEST_ASSERT_EQUAL_MEMORY(a.rgb, b.rgb, sizeof a.rgb);
  screenFinal(a, s);
  screenFinal(b, r);
  TEST_ASSERT_EQUAL_MEMORY(a.rgb, b.rgb, sizeof a.rgb);
}

static void test_parse_next_round() {
  BillsState s;
  const char *with = R"({"state":"pre","next":{"opp":"AT BRONCOS","abbr":"DEN","round":"DIVISIONAL","kickoff":1}})";
  TEST_ASSERT_TRUE(parseBills(with, strlen(with), s));
  TEST_ASSERT_EQUAL_STRING("DIVISIONAL", s.nextRound);
  const char *without[] = {
      R"({"state":"pre","next":{"opp":"AT BRONCOS","abbr":"DEN","kickoff":1}})",   // absent (regular season, old relay)
      R"({"state":"pre","next":null})",
      R"({"state":"pre","next":{"round":null}})",
      R"({"state":"pre","next":{"round":3}})",
      R"({"state":"pre","next":{"round":"CONFERENCE FINAL"}})",   // longer than the field: dropped, never shown cut
  };
  for (const char *json : without) {
    TEST_ASSERT_TRUE(parseBills(with, strlen(with), s));
    TEST_ASSERT_TRUE_MESSAGE(parseBills(json, strlen(json), s), json);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("", s.nextRound, json);
  }
}

// ------------------------------------------------------------------ text / color helpers
static void test_text_widths() {   // values from tools/mockups/render.py tw()
  TEST_ASSERT_EQUAL(69, textWidth("1ST AND GOAL"));
  TEST_ASSERT_EQUAL(51, textWidth("2ND AND 7"));
  TEST_ASSERT_EQUAL(33, textWidth("BILLS-"));
  TEST_ASSERT_EQUAL(50, textWidth("INTERNET"));
  TEST_ASSERT_EQUAL(49, textWidth("HALFTIME"));
  TEST_ASSERT_EQUAL(15, textWidth("28", FONT_B12));
  TEST_ASSERT_EQUAL(28, textWidth("+6", FONT_B12, 2));
  TEST_ASSERT_EQUAL(58, textWidth("TOUCH", FONT_F5, 2));
  TEST_ASSERT_EQUAL(textWidth("BILLS"), textWidth("bills"));   // upper-cased
  TEST_ASSERT_EQUAL(textWidth("A A"), textWidth("A&A"));       // unknown glyph = space
}

static void test_dim_color() {
  // Python round() is half-to-even: 10*0.35 = 3.5 -> 4, 30*0.35 = 10.5 -> 10, 50*0.35 = 17.5 -> 18
  TEST_ASSERT_EQUAL_HEX32(rgb(4, 10, 18), dimColor(rgb(10, 30, 50), 0.35));
  TEST_ASSERT_EQUAL_HEX32(rgb(0, 25, 82), dimColor(COLOR_BLUE, 0.35));
  TEST_ASSERT_EQUAL_HEX32(0, dimColor(0, 0.35));
}

// ------------------------------------------------------------------ parser
static void test_parse_live() {
  BillsState s = parseCase("live-bills-ball");
  TEST_ASSERT_TRUE(s.valid);
  TEST_ASSERT_EQUAL(GameState::In, s.state);
  TEST_ASSERT_EQUAL(14, s.bufScore);
  TEST_ASSERT_EQUAL(2, s.bufTo);
  TEST_ASSERT_EQUAL_STRING("10-1", s.bufRec);
  TEST_ASSERT_EQUAL_STRING("NE", s.oppAbbr);
  TEST_ASSERT_EQUAL_STRING("PATRIOTS", s.oppName);
  TEST_ASSERT_EQUAL(10, s.oppScore);
  TEST_ASSERT_EQUAL(3, s.oppTo);
  TEST_ASSERT_EQUAL_HEX32(0xC60C30, s.oppBg);
  TEST_ASSERT_EQUAL_HEX32(0xFFFFFF, s.oppFg);
  TEST_ASSERT_FALSE(s.home);
  TEST_ASSERT_EQUAL_STRING("Q2", s.q);
  TEST_ASSERT_EQUAL_STRING("4:12", s.clock);
  TEST_ASSERT_EQUAL(Poss::Buf, s.poss);
  TEST_ASSERT_EQUAL_STRING("2ND & 7", s.dd);
  TEST_ASSERT_EQUAL_STRING("NE 41", s.spot);
  TEST_ASSERT_FALSE(s.redzone);
  TEST_ASSERT_EQUAL_STRING("", s.eventType);
  TEST_ASSERT_EQUAL_STRING("SUN 12/13", s.nextDay);
  TEST_ASSERT_EQUAL_STRING("8:20 PM", s.nextTime);
  TEST_ASSERT_EQUAL_STRING("AT PACKERS", s.nextOpp);
  TEST_ASSERT_EQUAL_INT64(1797211200, s.nextKickoff);
  TEST_ASSERT_EQUAL(3, s.poll);   // live Bills poll 3 s (relay_cases.h regenerated from the current fixtures)
  TEST_ASSERT_FALSE(s.stale);
}

static void test_parse_variants() {
  BillsState s = parseCase("opp-redzone");
  TEST_ASSERT_EQUAL(Poss::Opp, s.poss);
  s = parseCase("redzone");
  TEST_ASSERT_TRUE(s.redzone);
  TEST_ASSERT_EQUAL_STRING("1ST & GOAL", s.dd);
  s = parseCase("bills-td");
  TEST_ASSERT_EQUAL_STRING("TD", s.eventType);
  TEST_ASSERT_EQUAL_STRING("401873105640", s.eventId);
  s = parseCase("overtime");
  TEST_ASSERT_EQUAL_STRING("OT", s.q);
  s = parseCase("halftime");
  TEST_ASSERT_EQUAL(Poss::None, s.poss);
  TEST_ASSERT_EQUAL_STRING("HALF", s.q);
  s = parseCase("final-win");
  TEST_ASSERT_EQUAL(GameState::Post, s.state);
  TEST_ASSERT_TRUE(s.home);
  TEST_ASSERT_EQUAL_STRING("WIN", s.eventType);
  TEST_ASSERT_EQUAL_HEX32(0xE31837, s.oppBg);
  TEST_ASSERT_EQUAL(60, s.poll);   // relay_cases.h regenerated: a fresh win polls every 60 s (post-game window)
}

static void test_parse_missing_fields() {
  // bye-week: no opp.bg, no "to", no "v", no "home", no "ts", no "stale"
  BillsState s = parseCase("bye-week");
  TEST_ASSERT_EQUAL(GameState::None, s.state);
  TEST_ASSERT_EQUAL(0, s.bufTo);
  TEST_ASSERT_EQUAL(0, s.oppTo);
  TEST_ASSERT_EQUAL_HEX32(BillsState().oppBg, s.oppBg);
  TEST_ASSERT_EQUAL(3600, s.poll);
  TEST_ASSERT_EQUAL_INT64(0, s.ts);
  TEST_ASSERT_EQUAL_STRING("AT PATRIOTS", s.nextOpp);

  // nulls and wrong types everywhere: must not crash, defaults apply
  bool ok = false;
  s = parseStr("{\"state\":\"in\",\"buf\":null,\"opp\":{\"abbr\":null,\"bg\":\"zzz\",\"score\":\"x\"},"
               "\"poss\":null,\"q\":null,\"clock\":7,\"dd\":null,\"event\":null,\"next\":null,"
               "\"poll\":\"soon\",\"home\":\"yes\",\"redzone\":null}",
               &ok);
  TEST_ASSERT_TRUE(ok);
  TEST_ASSERT_EQUAL(GameState::In, s.state);
  TEST_ASSERT_EQUAL(0, s.bufScore);
  TEST_ASSERT_EQUAL_STRING("", s.oppAbbr);
  TEST_ASSERT_EQUAL_HEX32(BillsState().oppBg, s.oppBg);
  TEST_ASSERT_EQUAL(0, s.oppScore);
  TEST_ASSERT_EQUAL(Poss::None, s.poss);
  TEST_ASSERT_EQUAL_STRING("", s.q);
  TEST_ASSERT_EQUAL_STRING("", s.clock);
  TEST_ASSERT_FALSE(s.home);
  TEST_ASSERT_FALSE(s.redzone);
  TEST_ASSERT_EQUAL(30, s.poll);
  // a state that renders without crashing
  static Frame f;
  for (int k = 0; k < 2; k++) renderScreen(f, choose(s, false, false, k), s, SelectInput());

  // minimal body
  s = parseStr("{\"state\":\"none\"}", &ok);
  TEST_ASSERT_TRUE(ok);
  TEST_ASSERT_EQUAL(GameState::None, s.state);
}

static void test_parse_rejects_bad_bodies() {
  BillsState keep = mockState();
  const char *bad[] = {"", "not json", "[]", "{}", "{\"state\":\"bogus\"}", "{\"state\":5}", "{\"state\":\"in\"",
                       "null", "<html>502</html>"};
  for (const char *b : bad) {
    BillsState s = keep;
    TEST_ASSERT_FALSE_MESSAGE(parseBills(b, strlen(b), s), b);
    TEST_ASSERT_EQUAL(21, s.bufScore);   // untouched
  }
  TEST_ASSERT_FALSE(parseBills(nullptr, 0, keep));
}

static void test_parse_extras() {
  BillsState s = parseStr("{\"state\":\"in\",\"stale\":true,\"unknown\":{\"a\":[1,2,3]},\"poll\":1,"
                          "\"ts\":1796590000,\"opp\":{\"abbr\":\"WAYTOOLONGABBR\",\"bg\":\"#00FF10\"}}");
  TEST_ASSERT_TRUE(s.stale);
  TEST_ASSERT_EQUAL(3, s.poll);   // clamped up
  TEST_ASSERT_EQUAL_INT64(1796590000, s.ts);
  TEST_ASSERT_EQUAL_STRING("WAYTO", s.oppAbbr);   // truncated to the buffer, still terminated
  TEST_ASSERT_EQUAL_HEX32(0x00FF10, s.oppBg);
  TEST_ASSERT_EQUAL(21600, parseStr("{\"state\":\"none\",\"poll\":99999999}").poll);
  TEST_ASSERT_EQUAL(3, clampPollSeconds(-3));
  TEST_ASSERT_EQUAL(3, clampPollSeconds(3));
  TEST_ASSERT_EQUAL(10, clampPollSeconds(10));
}

static void test_quarter_text() {
  TEST_ASSERT_EQUAL_STRING("1ST", quarterText("Q1"));
  TEST_ASSERT_EQUAL_STRING("2ND", quarterText("Q2"));
  TEST_ASSERT_EQUAL_STRING("3RD", quarterText("Q3"));
  TEST_ASSERT_EQUAL_STRING("4TH", quarterText("Q4"));
  TEST_ASSERT_EQUAL_STRING("OT", quarterText("OT"));
  TEST_ASSERT_EQUAL_STRING("OT", quarterText("OT2"));
  TEST_ASSERT_EQUAL_STRING("HALF", quarterText("HALF"));
  TEST_ASSERT_EQUAL_STRING("FINAL", quarterText("FINAL"));
  TEST_ASSERT_EQUAL_STRING("", quarterText(""));
}

static void test_down_line_text() {
  char out[24];
  downLineText("2ND & 7", out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("2ND AND 7", out);
  downLineText("1ST & 10", out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("1ST AND 10", out);
  downLineText("1ST & GOAL", out, sizeof out);   // 69 px with AND -> drop it
  TEST_ASSERT_EQUAL_STRING("1ST GOAL", out);
  downLineText("4TH & GOAL", out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("4TH GOAL", out);
  downLineText("", out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("", out);
  downLineText("2ND & 7", out, 5);   // truncates safely
  TEST_ASSERT_EQUAL_STRING("2ND ", out);
  // every relay dd fits in 62 px after conversion
  for (int i = 0; i < RELAY_CASE_COUNT; i++) {
    BillsState s = parseCase(RELAY_CASES[i].name);
    downLineText(s.dd, out, sizeof out);
    TEST_ASSERT_LESS_OR_EQUAL(62, textWidth(out));
  }
}


// ------------------------------------------------------------------ Phase 4: animations
static const Anim *animByName(const char *name) {
  for (int i = 0; i < ANIM_TABLE_COUNT; i++)
    if (!strcmp(ANIM_TABLE[i]->name, name)) return ANIM_TABLE[i];
  TEST_FAIL_MESSAGE(name);
  return nullptr;
}

static int expIndex(char c) {
  const char *p = strchr(EXP_ALPHABET, c);
  return p ? (int)(p - EXP_ALPHABET) : -1;
}

// Every GIF frame (except the dynamic last frames) must be reproduced byte-exactly by the decoder, with the
// GIF's own durations.
static void test_anim_decoder_matches_gifs() {
  static Frame f, want;
  TEST_ASSERT_EQUAL(EXP_ANIM_COUNT, ANIM_TABLE_COUNT);
  for (int a = 0; a < EXP_ANIM_COUNT; a++) {
    const ExpAnim &e = EXP_ANIMS[a];
    const Anim *an = animByName(e.name);
    TEST_ASSERT_EQUAL_MESSAGE(e.frameCount, an->frameCount, e.name);
    TEST_ASSERT_EQUAL_MESSAGE(e.tailMs, an->tailMs, e.name);
    uint32_t sum = 0;
    for (int i = 0; i < e.frameCount; i++) {
      char label[64];
      snprintf(label, sizeof label, "%s frame %d", e.name, i);
      TEST_ASSERT_EQUAL_MESSAGE(e.frames[i].ms, an->frames[i].ms, label);
      sum += e.frames[i].ms;
      for (int p = 0; p < FRAME_W * FRAME_H; p++) {
        const int idx = expIndex(e.frames[i].px[p]);
        TEST_ASSERT_TRUE_MESSAGE(idx >= 0 && idx < e.paletteSize, label);
        want.rgb[p * 3] = rgbR(e.palette[idx]);
        want.rgb[p * 3 + 1] = rgbG(e.palette[idx]);
        want.rgb[p * 3 + 2] = rgbB(e.palette[idx]);
      }
      f.clear(0xFF00FF);
      TEST_ASSERT_TRUE_MESSAGE(animDecodeFrame(*an, i, f), label);
      assertFrameEquals(want.rgb, f, label);
    }
    TEST_ASSERT_EQUAL_UINT32(sum, animBakedMs(*an));
    TEST_ASSERT_EQUAL_UINT32(sum + e.tailMs, animTotalMs(*an));
  }
  // Only touchdown and bills_win have a dynamic last frame.
  TEST_ASSERT_EQUAL(AnimTail::Live, animByName("touchdown")->tail);
  TEST_ASSERT_EQUAL(1500, animByName("touchdown")->tailMs);
  TEST_ASSERT_EQUAL(AnimTail::Final, animByName("bills_win")->tail);
  TEST_ASSERT_EQUAL(2000, animByName("bills_win")->tailMs);
  TEST_ASSERT_EQUAL(AnimTail::None, animByName("field_goal")->tail);
  TEST_ASSERT_EQUAL(AnimTail::None, animByName("safety")->tail);
  TEST_ASSERT_EQUAL(AnimTail::None, animByName("takeaway_generic")->tail);
}

static void test_anim_decoder_rejects_corrupt_data() {
  static Frame f;
  f.clear(0x123456);
  static const uint32_t pal[2] = {0x000000, 0xFFFFFF};
  const uint8_t good[] = {0, 255, 1, 255, 0, 255, 1, 255, 0, 255, 1, 255, 0, 255, 1, 255, 0, 8};   // 8 * 255 + 8 = 2048
  const uint8_t shortRuns[] = {0, 255};
  const uint8_t badIndex[] = {2, 255};
  const uint8_t zeroRun[] = {0, 0};
  const uint8_t odd[] = {0, 255, 1};
  const uint8_t tooLong[] = {0, 255, 1, 255, 0, 255, 1, 255, 0, 255, 1, 255, 0, 255, 1, 255, 0, 9};   // 2049
  const struct { const uint8_t *d; uint16_t n; bool ok; } cases[] = {
      {good, sizeof good, true},         {shortRuns, sizeof shortRuns, false}, {badIndex, sizeof badIndex, false},
      {zeroRun, sizeof zeroRun, false},  {odd, sizeof odd, false},             {tooLong, sizeof tooLong, false}};
  for (const auto &c : cases) {
    const AnimFrame fr[1] = {{0, 100, c.n}};
    Anim a = {"t", pal, 2, fr, 1, c.d, c.n, AnimTail::None, 0};
    f.clear(0x123456);
    TEST_ASSERT_EQUAL(c.ok, animDecodeFrame(a, 0, f));
    if (!c.ok) TEST_ASSERT_EQUAL_HEX32(0x123456, f.get(0, 0));   // output untouched on failure
  }
  const Anim *td = animByName("touchdown");
  TEST_ASSERT_FALSE(animDecodeFrame(*td, -1, f));
  TEST_ASSERT_FALSE(animDecodeFrame(*td, td->frameCount, f));
  const AnimFrame outOfData[1] = {{0, 100, 4}};   // offset past the end
  Anim a = {"t", pal, 2, outOfData, 1, good, 4, AnimTail::None, 0};
  TEST_ASSERT_FALSE(animDecodeFrame(a, 0, f));
}

// touchdown's last frame is live(28, 17, Q3, 8:42, ball on the opponent side) in render.py; the firmware draws it
// from the current state instead of baking it.
static BillsState tdState() {
  BillsState s = mockState();
  s.bufScore = 28;
  s.poss = Poss::Opp;
  return s;
}

static void test_dynamic_tail_matches_gif_last_frames() {
  static Frame f;
  SelectInput in;
  const BillsState td = tdState();
  renderAnimTail(f, AnimTail::Live, td, in);
  assertFrameEquals(EXPECTED_touchdown_last, f, "touchdown tail");
  in.downPhase = true;   // the tail always shows the clock line, whatever phase the live screen was in
  in.phaseMs = 1000;
  renderAnimTail(f, AnimTail::Live, td, in);
  assertFrameEquals(EXPECTED_touchdown_last, f, "touchdown tail (down phase)");
  // The same data via the demo's touchdown sample
  const DemoStep *tdStep = nullptr;
  for (int i = 0; i < demoStepCount(); i++)
    if (demoStep(i).anim == AnimId::Touchdown) tdStep = &demoStep(i);
  TEST_ASSERT_NOT_NULL(tdStep);
  BillsState ds;
  SelectInput di;
  demoPrepare(*tdStep, 0, ds, di);
  renderAnimTail(f, AnimTail::Live, ds, di);
  assertFrameEquals(EXPECTED_touchdown_last, f, "touchdown tail (demo sample)");
  // It follows the real state: a different score shows up.
  BillsState other = td;
  other.bufScore = 35;
  renderAnimTail(f, AnimTail::Live, other, SelectInput());
  Frame ref;
  screenLive(ref, other, false);
  assertFrameEquals(ref.rgb, f, "touchdown tail follows state");

  BillsState win = mockState();
  win.state = GameState::Post;
  win.bufScore = 31;
  win.oppScore = 17;
  strcpy(win.bufRec, "10-3");
  strcpy(win.q, "FINAL");
  win.poss = Poss::None;
  renderAnimTail(f, AnimTail::Final, win, SelectInput());
  assertFrameEquals(EXPECTED_bills_win_last, f, "bills_win tail");
  assertFrameEquals(EXPECTED_final_win, f, "bills_win tail is final_win");
}

// ------------------------------------------------------------------ stoppage labels (relay brk)
// render.py live_brk / Bills breaks.py inputs: mockState() with the per-label tweaks.
static BillsState brkState(BillsBreak b) {
  BillsState s = mockState();
  s.brk = b;
  if (b == BillsBreak::ToBuf) s.bufTo = 1;
  if (b == BillsBreak::ToOpp) s.oppTo = 2;
  if (b == BillsBreak::End1) {
    strcpy(s.q, "Q1");
    strcpy(s.clock, "0:00");
    s.poss = Poss::None;
  }
  return s;
}

static void test_brk_frames_match_mockups() {
  static Frame f;
  const struct { BillsBreak b; const uint8_t *px; const char *name; } w[] = {
      {BillsBreak::Tv, EXPECTED_live_brk_tv, "tv"},
      {BillsBreak::ToBuf, EXPECTED_live_brk_to_buf, "to_buf"},
      {BillsBreak::ToOpp, EXPECTED_live_brk_to_opp, "to_opp"},
      {BillsBreak::TwoMin, EXPECTED_live_brk_2min, "2min"},
      {BillsBreak::End1, EXPECTED_live_brk_end1, "end1"},
  };
  for (const auto &x : w) {
    const BillsState s = brkState(x.b);
    screenLiveBreak(f, s);
    assertFrameEquals(x.px, f, x.name);
    SelectInput in;
    in.phaseMs = LIVE_CLOCK_MS;   // the label half
    TEST_ASSERT_EQUAL_MESSAGE(ScreenKind::LiveBreak, chooseScreen(s, in), x.name);
    renderScreen(f, chooseScreen(s, in), s, in);
    assertFrameEquals(x.px, f, x.name);
  }
}

static void test_brk_alternation_and_priority() {
  BillsState s = brkState(BillsBreak::Tv);
  SelectInput in;
  TEST_ASSERT_EQUAL(4000, LIVE_CLOCK_MS);
  TEST_ASSERT_EQUAL(3000, LIVE_BRK_MS);
  const uint32_t period = LIVE_CLOCK_MS + LIVE_BRK_MS;
  const struct { uint32_t off; ScreenKind k; } at[] = {
      {0, ScreenKind::Live}, {3999, ScreenKind::Live}, {4000, ScreenKind::LiveBreak}, {6999, ScreenKind::LiveBreak},
      {7000, ScreenKind::Live}};
  for (uint32_t cycle = 0; cycle < 3; cycle++)
    for (const auto &a : at) {
      in.phaseMs = cycle * period + a.off;
      in.downPhase = cycle % 2;   // the 4 s / 2 s down alternation does not apply during a stoppage
      TEST_ASSERT_EQUAL_MESSAGE(a.k, chooseScreen(s, in), "brk phase");
    }
  // The clock half is the normal live screen.
  static Frame f, g;
  in.phaseMs = 0;
  renderScreen(f, chooseScreen(s, in), s, in);
  screenLive(g, s, false);
  TEST_ASSERT_EQUAL_MEMORY(g.rgb, f.rgb, sizeof f.rgb);
  // Priority halftime > stale > red zone > label: inside the 20 the red-zone alternation stays (a timeout at NE 5).
  s.redzone = true;
  strcpy(s.dd, "1ST & GOAL");
  for (uint32_t t = 0; t < 2 * period; t += 100) {
    in.phaseMs = t;
    const ScreenKind k = chooseScreen(s, in);
    TEST_ASSERT_TRUE_MESSAGE(k == ScreenKind::LiveRedZone || k == ScreenKind::LiveDown, "red zone over brk");
  }
  s.redzone = false;
  // Stale data and halftime win over the label.
  in.liveStale = true;
  TEST_ASSERT_EQUAL(ScreenKind::LiveStale, chooseScreen(s, in));
  in.liveStale = false;
  strcpy(s.q, "HALF");
  TEST_ASSERT_EQUAL(ScreenKind::Halftime, chooseScreen(s, in));
  // Not live: no label.
  s = brkState(BillsBreak::Tv);
  s.state = GameState::Post;
  TEST_ASSERT_NOT_EQUAL(ScreenKind::LiveBreak, chooseScreen(s, in));
  // A touchdown / PAT tail during a stoppage still shows the clock line.
  s = brkState(BillsBreak::Tv);
  renderAnimTail(f, AnimTail::Live, s, in);
  screenLive(g, s, false);
  TEST_ASSERT_EQUAL_MEMORY(g.rgb, f.rgb, sizeof f.rgb);
  TEST_ASSERT_EQUAL_STRING("live_brk", screenName(ScreenKind::LiveBreak));
}

static void test_brk_parse() {
  const struct { const char *json; BillsBreak want; } w[] = {
      {R"({"state":"in","brk":"tv"})", BillsBreak::Tv},
      {R"({"state":"in","brk":"to_buf"})", BillsBreak::ToBuf},
      {R"({"state":"in","brk":"to_opp"})", BillsBreak::ToOpp},
      {R"({"state":"in","brk":"2min"})", BillsBreak::TwoMin},
      {R"({"state":"in","brk":"end1"})", BillsBreak::End1},
      {R"({"state":"in","brk":"end3"})", BillsBreak::End3},
      {R"({"state":"in","brk":"end4"})", BillsBreak::End4},
      {R"({"state":"in","brk":"endq"})", BillsBreak::None},     // never sent: unknown
      {R"({"state":"in","brk":"end2"})", BillsBreak::None},
      {R"({"state":"in","brk":"TV"})", BillsBreak::None},       // unknown values are ignored
      {R"({"state":"in","brk":"commercial"})", BillsBreak::None},
      {R"({"state":"in","brk":3})", BillsBreak::None},
      {R"({"state":"in","brk":null})", BillsBreak::None},
      {R"({"state":"in"})", BillsBreak::None},                  // absent
  };
  for (const auto &x : w) {
    bool ok = false;
    const BillsState s = parseStr(x.json, &ok);
    TEST_ASSERT_TRUE_MESSAGE(ok, x.json);
    TEST_ASSERT_EQUAL_MESSAGE((int)x.want, (int)s.brk, x.json);
  }
  TEST_ASSERT_EQUAL((int)BillsBreak::Tv, (int)parseCase("brk-tv").brk);
  TEST_ASSERT_EQUAL((int)BillsBreak::ToOpp, (int)parseCase("brk-to-opp").brk);
  TEST_ASSERT_EQUAL((int)BillsBreak::None, (int)parseCase("live-bills-ball").brk);
  // parseBoardAll reads it in the bills block too.
  const char *board = R"({"v":1,"ts":5,"poll":3,"bills":{"state":"in","q":"Q2","brk":"to_buf"}})";
  BoardState b;
  TEST_ASSERT_TRUE(parseBoardAll(board, strlen(board), b));
  TEST_ASSERT_EQUAL((int)BillsBreak::ToBuf, (int)BILLS(b).brk);
}

static void test_brk_labels() {
  char out[16];
  const struct { BillsBreak b; const char *want; } w[] = {
      {BillsBreak::Tv, "TV BREAK"},   {BillsBreak::ToBuf, "TIMEOUT"},  {BillsBreak::ToOpp, "TIMEOUT"},
      {BillsBreak::TwoMin, "2 MIN WARN"}, {BillsBreak::End1, "END 1ST"}, {BillsBreak::End3, "END 3RD"},
      {BillsBreak::End4, "END 4TH"},  {BillsBreak::None, ""},
  };
  for (const auto &x : w) {
    BillsState s = mockState();
    s.brk = x.b;
    strcpy(s.q, "Q4");          // the status has moved on: the label comes from brk alone
    strcpy(s.clock, "15:00");
    breakLabel(s, out, sizeof out);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(x.want, out, x.want);
    TEST_ASSERT_LESS_OR_EQUAL(62, textWidth(out));
  }
}

// ------------------------------------------------------------------ red zone
static BillsState redzoneState() {
  BillsState s = mockState();
  s.redzone = true;
  strcpy(s.dd, "1ST & 10");
  return s;
}

static void test_redzone_frames_match_gif() {
  static Frame f;
  const BillsState s = redzoneState();
  screenRedZoneLabel(f, s);
  assertFrameEquals(EXPECTED_redzone_label, f, "redzone label");
  screenLive(f, s, true);
  assertFrameEquals(EXPECTED_redzone_down, f, "redzone down line");
  SelectInput in;
  in.phaseMs = 0;
  renderScreen(f, chooseScreen(s, in), s, in);
  assertFrameEquals(EXPECTED_redzone_label, f, "redzone selector t=0");
  in.phaseMs = 700;
  renderScreen(f, chooseScreen(s, in), s, in);
  assertFrameEquals(EXPECTED_redzone_down, f, "redzone selector t=700");
}

static void test_redzone_alternation_timing() {
  BillsState s = redzoneState();
  SelectInput in;
  const uint32_t period = RED_ZONE_LABEL_MS + RED_ZONE_DOWN_MS;
  TEST_ASSERT_EQUAL(700, RED_ZONE_LABEL_MS);
  TEST_ASSERT_EQUAL(1300, RED_ZONE_DOWN_MS);
  for (uint32_t cycle = 0; cycle < 3; cycle++) {
    const uint32_t t0 = cycle * period + 12345 * period;   // any whole number of periods
    const struct { uint32_t off; ScreenKind k; } at[] = {{0, ScreenKind::LiveRedZone},   {699, ScreenKind::LiveRedZone},
                                                       {700, ScreenKind::LiveDown},    {1999, ScreenKind::LiveDown},
                                                       {2000, ScreenKind::LiveRedZone}};
    for (const auto &a : at) {
      in.phaseMs = t0 + a.off;
      in.downPhase = (cycle % 2) == 0;   // the 4 s / 2 s live alternation must not matter
      TEST_ASSERT_EQUAL_MESSAGE(a.k, chooseScreen(s, in), "red zone phase");
    }
  }
  // No down line: alternate with the clock line (rails stay on).
  s.dd[0] = 0;
  in.phaseMs = 100;
  TEST_ASSERT_EQUAL(ScreenKind::LiveRedZone, chooseScreen(s, in));
  in.phaseMs = 1000;
  TEST_ASSERT_EQUAL(ScreenKind::Live, chooseScreen(s, in));
  static Frame f, rails;
  renderScreen(f, ScreenKind::Live, s, in);
  TEST_ASSERT_EQUAL_HEX32(COLOR_RED, f.get(0, 11));
  TEST_ASSERT_EQUAL_HEX32(COLOR_RED, f.get(63, 22));
  // Rails are on in every phase; the bar covers y23-31 only in the label phase.
  s = redzoneState();
  renderScreen(rails, ScreenKind::LiveDown, s, in);
  TEST_ASSERT_EQUAL_HEX32(COLOR_RED, rails.get(1, 12));
  TEST_ASSERT_EQUAL_HEX32(COLOR_RED, rails.get(62, 21));
  screenRedZoneLabel(f, s);
  TEST_ASSERT_EQUAL_HEX32(COLOR_RED, f.get(30, 31));
  // Halftime and non-red-zone screens are unaffected.
  BillsState h = redzoneState();
  strcpy(h.q, "HALF");
  in.phaseMs = 0;
  TEST_ASSERT_EQUAL(ScreenKind::Halftime, chooseScreen(h, in));
  BillsState plain = mockState();
  in.phaseMs = 0;
  in.downPhase = false;
  TEST_ASSERT_EQUAL(ScreenKind::Live, chooseScreen(plain, in));
  in.downPhase = true;
  TEST_ASSERT_EQUAL(ScreenKind::LiveDown, chooseScreen(plain, in));
}

// ------------------------------------------------------------------ event queue (ported EventPlayer tests)
struct FakeStore : TeamEventIdStore {
  // Indexed by Team.
  struct Ids {
    char v[TEAM_COUNT][EVENT_ID_LEN] = {};
    char *operator[](Team t) { return v[(int)t]; }
  } id;
  int saves = 0;                 // all teams
  struct Counts {
    int v[TEAM_COUNT] = {};
    int &operator[](Team t) { return v[(int)t]; }
  } teamSaves;
  int loads = 0;
  struct Flags {
    bool v[TEAM_COUNT] = {};
    bool &operator[](Team t) { return v[(int)t]; }
  } loaded;
  void load(Team t, char *out, size_t n) override {
    loads++;
    loaded[t] = true;
    strncpy(out, id[t], n - 1);
    out[n - 1] = 0;
  }
  void save(Team t, const char *v) override {
    strncpy(id[t], v, EVENT_ID_LEN - 1);
    id[t][EVENT_ID_LEN - 1] = 0;
    saves++;
    teamSaves[t]++;
  }
};

// The production list (SPEC 8.2): the order events queue in and live games rank in.
static const TeamList DEF_ORDER = {Team::Amerks, Team::Bills, Team::Sabres};

constexpr uint64_t M_BILLS = teamBit(Team::Bills);
constexpr uint64_t M_SABRES = teamBit(Team::Sabres);
constexpr uint64_t M_AMERKS = teamBit(Team::Amerks);

static BillsState evState(const char *id, const char *type, const char *kind = "") {
  BillsState s = mockState();
  strcpy(s.eventId, id);
  strcpy(s.eventType, type);
  strcpy(s.eventKind, kind);
  return s;
}

// A board with only the Bills block valid (the hockey blocks stay invalid).
static KeptBoard billsBoard(const BillsState &s) {
  KeptBoard k;
  BILLS(k.b) = s;
  return k;
}

// Full run time of an animation as the queue plays it: the baked frames animRepeats() times, then the tail once
// (the animation's own tail, or `tailMs` for the animations with a dynamic tail).
static uint32_t playMs(AnimId id) {
  const Anim *a = animFor(id);
  return animBakedMs(*a) * (uint32_t)animRepeats(id) + a->tailMs;
}
static uint32_t playMs(AnimId id, uint32_t tailMs) {
  return animBakedMs(*animFor(id)) * (uint32_t)animRepeats(id) + tailMs;
}

// The Bills-only feed the old EventPlayer tests used: Bills featured.
static EventDecision feedBills(EventQueue &q, const BillsState &s, uint32_t now, bool mock) {
  return q.onBoard(billsBoard(s), M_BILLS, now, mock);
}

// Boot priming eats the first valid real block: feed one without an event.
static void primeBills(EventQueue &q) { TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(q, mockState(), 0, false)); }

static void test_event_kind_to_animation() {
  TEST_ASSERT_EQUAL(AnimId::Touchdown, animForEvent("TD", ""));
  TEST_ASSERT_EQUAL(AnimId::FieldGoal, animForEvent("FG", ""));
  TEST_ASSERT_EQUAL(AnimId::Safety, animForEvent("SAFETY", ""));
  TEST_ASSERT_EQUAL(AnimId::BillsWin, animForEvent("WIN", ""));
  TEST_ASSERT_EQUAL(AnimId::TakeawayInt, animForEvent("TAKEAWAY", "INT"));
  TEST_ASSERT_EQUAL(AnimId::TakeawayFumble, animForEvent("TAKEAWAY", "FUMBLE"));
  TEST_ASSERT_EQUAL(AnimId::TakeawayGeneric, animForEvent("TAKEAWAY", ""));          // kind missing
  TEST_ASSERT_EQUAL(AnimId::TakeawayGeneric, animForEvent("TAKEAWAY", nullptr));
  TEST_ASSERT_EQUAL(AnimId::TakeawayGeneric, animForEvent("TAKEAWAY", "PUNT"));      // unknown kind
  TEST_ASSERT_EQUAL(AnimId::Touchdown, animForEvent("TD", "INT"));                   // kind only matters for TAKEAWAY
  TEST_ASSERT_EQUAL(AnimId::None, animForEvent("", ""));
  TEST_ASSERT_EQUAL(AnimId::None, animForEvent("XYZ", ""));
  TEST_ASSERT_EQUAL(AnimId::None, animForEvent(nullptr, nullptr));
  TEST_ASSERT_EQUAL_STRING("PICKED OFF", takeawayWord("INT"));
  TEST_ASSERT_EQUAL_STRING("FUMBLE", takeawayWord("FUMBLE"));
  TEST_ASSERT_EQUAL_STRING("TAKEAWAY", takeawayWord(""));
  TEST_ASSERT_EQUAL_STRING("TAKEAWAY", takeawayWord(nullptr));
  // The three takeaway animations are the three kind words (pixel check: the kind line is yellow B8 at y12).
  static Frame f, want;
  const struct { AnimId id; const char *word; } words[] = {
      {AnimId::TakeawayInt, "PICKED OFF"}, {AnimId::TakeawayFumble, "FUMBLE"}, {AnimId::TakeawayGeneric, "TAKEAWAY"}};
  for (const auto &w : words) {
    const Anim *a = animFor(w.id);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_TRUE(animDecodeFrame(*a, a->frameCount - 1, f));   // last frame: title bar + kind + BILLS BALL (odd i: red)
    want.clear();
    drawTitleBar(want, "TURNOVER", COLOR_BLUE);
    drawTextCentered(want, w.word, 12, COLOR_YELLOW);
    drawTextCentered(want, "BILLS BALL", 22, COLOR_RED);
    assertFrameEquals(want.rgb, f, w.word);
  }
  // Direct commands
  TEST_ASSERT_EQUAL(AnimId::Touchdown, animForCommand("td"));
  TEST_ASSERT_EQUAL(AnimId::FieldGoal, animForCommand("fg"));
  TEST_ASSERT_EQUAL(AnimId::Safety, animForCommand("safety"));
  TEST_ASSERT_EQUAL(AnimId::TakeawayInt, animForCommand("int"));
  TEST_ASSERT_EQUAL(AnimId::TakeawayFumble, animForCommand("fumble"));
  TEST_ASSERT_EQUAL(AnimId::TakeawayGeneric, animForCommand("take"));
  TEST_ASSERT_EQUAL(AnimId::BillsWin, animForCommand("win"));
  TEST_ASSERT_EQUAL(AnimId::None, animForCommand("nope"));
  TEST_ASSERT_EQUAL(AnimId::None, animForCommand(""));
  for (int i = 0; i < ANIM_TABLE_COUNT; i++) TEST_ASSERT_NOT_NULL(animFor((AnimId)i));
  TEST_ASSERT_NULL(animFor(AnimId::None));
}

static void test_event_kind_from_relay_cases() {
  const BillsState i = parseCase("takeaway-int");
  TEST_ASSERT_EQUAL_STRING("TAKEAWAY", i.eventType);
  TEST_ASSERT_EQUAL_STRING("INT", i.eventKind);
  TEST_ASSERT_EQUAL(AnimId::TakeawayInt, animForEvent(i.eventType, i.eventKind));
  const BillsState fu = parseCase("takeaway-fumble");
  TEST_ASSERT_EQUAL_STRING("FUMBLE", fu.eventKind);
  TEST_ASSERT_EQUAL(AnimId::TakeawayFumble, animForEvent(fu.eventType, fu.eventKind));
  const BillsState td = parseCase("bills-td");
  TEST_ASSERT_EQUAL_STRING("", td.eventKind);   // no kind on other events
  // An older relay (no kind) or a null kind -> generic wording
  const BillsState old = parseStr("{\"state\":\"in\",\"event\":{\"id\":\"1\",\"type\":\"TAKEAWAY\"}}");
  TEST_ASSERT_EQUAL_STRING("", old.eventKind);
  TEST_ASSERT_EQUAL(AnimId::TakeawayGeneric, animForEvent(old.eventType, old.eventKind));
  const BillsState nul = parseStr("{\"state\":\"in\",\"event\":{\"id\":\"1\",\"type\":\"TAKEAWAY\",\"kind\":null}}");
  TEST_ASSERT_EQUAL(AnimId::TakeawayGeneric, animForEvent(nul.eventType, nul.eventKind));
}

static void test_event_new_id_plays_once() {
  FakeStore st;
  EventQueue p(&st);
  p.begin(THREE);
  TEST_ASSERT_EQUAL(3, st.loads);   // one per team
  TEST_ASSERT_FALSE(p.active());
  TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(p, mockState(), 0, false));   // no event (primes Bills)
  TEST_ASSERT_EQUAL(0, st.saves);
  const BillsState td = evState("401873105640", "TD");
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(p, td, 1000, false));
  TEST_ASSERT_TRUE(p.active());
  TEST_ASSERT_EQUAL(AnimId::Touchdown, p.currentAnim());
  TEST_ASSERT_EQUAL(Team::Bills, p.currentTeam());
  TEST_ASSERT_EQUAL(1, st.saves);
  TEST_ASSERT_EQUAL_STRING("401873105640", st.id[Team::Bills]);   // persisted when the animation STARTS
  // Same id again, during and after the animation: nothing.
  TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(p, td, 1100, false));
  const uint32_t total = playMs(AnimId::Touchdown);
  p.update(M_BILLS, 1000 + total - 1);
  TEST_ASSERT_TRUE(p.active());
  p.update(M_BILLS, 1000 + total);
  TEST_ASSERT_FALSE(p.active());
  TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(p, td, 1000 + total + 10, false));
  TEST_ASSERT_FALSE(p.active());
  TEST_ASSERT_EQUAL(1, st.saves);
  // A different id plays.
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(p, evState("401873105999", "FG"), 20000, false));
  TEST_ASSERT_EQUAL(AnimId::FieldGoal, p.currentAnim());
  TEST_ASSERT_EQUAL(2, st.saves);
  TEST_ASSERT_EQUAL_STRING("401873105999", st.id[Team::Bills]);
  // Invalid / unknown / empty-id events never play.
  EventQueue q(&st);
  BillsState bad = evState("77", "TD");
  bad.valid = false;
  TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(q, bad, 0, false));   // invalid: does not even prime
  primeBills(q);
  TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(q, evState("78", "BOGUS"), 0, false));
  TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(q, evState("", "TD"), 0, false));
  TEST_ASSERT_FALSE(q.active());
  TEST_ASSERT_EQUAL(2, st.saves);
  // The takeaway kind picks the animation.
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(q, evState("80", "TAKEAWAY", "FUMBLE"), 0, false));
  TEST_ASSERT_EQUAL(AnimId::TakeawayFumble, q.currentAnim());
  EventQueue r(&st);
  primeBills(r);
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(r, evState("81", "TAKEAWAY"), 0, false));
  TEST_ASSERT_EQUAL(AnimId::TakeawayGeneric, r.currentAnim());
}

static void test_event_persisted_id_survives_reboot() {
  FakeStore st;
  {
    EventQueue p(&st);
    p.begin(THREE);
    primeBills(p);
    TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(p, evState("A1", "TD"), 0, false));
  }
  // "Reboot": a fresh queue loads the stored id.
  EventQueue p2(&st);
  p2.begin(THREE);
  TEST_ASSERT_EQUAL_STRING("A1", p2.lastPlayedId(Team::Bills));
  TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(p2, evState("A1", "TD"), 500, false));   // primes, same id
  TEST_ASSERT_FALSE(p2.active());
  TEST_ASSERT_EQUAL(1, st.saves);
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(p2, evState("A2", "FG"), 600, false));   // new id still plays
  TEST_ASSERT_EQUAL(2, st.saves);
  TEST_ASSERT_EQUAL_STRING("A2", st.id[Team::Bills]);
  // No store at all (tests / failures): still plays once per id in memory.
  EventQueue p3(nullptr);
  p3.begin(THREE);
  primeBills(p3);
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(p3, evState("B", "TD"), 0, false));
  p3.update(M_BILLS, 100000);
  TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(p3, evState("B", "TD"), 100001, false));
}

static void test_event_mock_plays_but_never_persists() {
  FakeStore st;
  strcpy(st.id[Team::Bills], "REAL1");
  EventQueue p(&st);
  p.begin(THREE);
  const BillsState mock = evState("MOCK1", "TD");
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(p, mock, 0, true));   // m bills-td triggers the animation
  TEST_ASSERT_TRUE(p.active());
  TEST_ASSERT_EQUAL(0, st.saves);
  TEST_ASSERT_EQUAL_STRING("REAL1", st.id[Team::Bills]);
  TEST_ASSERT_EQUAL_STRING("REAL1", p.lastPlayedId(Team::Bills));
  TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(p, mock, 10, true));   // does not replay every loop
  p.update(M_BILLS, 100000);
  TEST_ASSERT_FALSE(p.active());
  TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(p, mock, 100001, true));
  // Back to live data: the real event that already played does not replay because of the mock.
  p.clearMock();
  TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(p, evState("REAL1", "TD"), 100002, false));
  TEST_ASSERT_EQUAL(0, st.saves);
  // ...and the same mock fixture can be shown again after leaving mock mode.
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(p, mock, 100003, true));
  TEST_ASSERT_EQUAL(0, st.saves);
  // A queued mock event does not persist either when it starts.
  p.update(M_BILLS, 200000);
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(p, evState("MOCK2", "FG"), 200000, true));
  TEST_ASSERT_EQUAL(EventDecision::Queued, feedBills(p, evState("MOCK3", "SAFETY"), 200010, true));
  p.update(M_BILLS, 300000);
  TEST_ASSERT_EQUAL(AnimId::Safety, p.currentAnim());
  TEST_ASSERT_EQUAL(0, st.saves);
}

static void test_event_queue_latest_wins() {
  FakeStore st;
  EventQueue p(&st);
  p.begin(THREE);
  primeBills(p);
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(p, evState("E1", "TD"), 0, false));
  TEST_ASSERT_EQUAL(1, st.saves);
  TEST_ASSERT_EQUAL(EventDecision::Queued, feedBills(p, evState("E2", "FG"), 500, false));
  TEST_ASSERT_EQUAL_STRING("E2", p.queuedId(Team::Bills));
  TEST_ASSERT_EQUAL(1, st.saves);   // nothing written until the animation starts
  TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(p, evState("E2", "FG"), 600, false));   // same id: no re-queue
  TEST_ASSERT_EQUAL(EventDecision::Queued, feedBills(p, evState("E3", "SAFETY"), 700, false));   // latest wins
  TEST_ASSERT_EQUAL_STRING("E3", p.queuedId(Team::Bills));
  TEST_ASSERT_EQUAL(1, p.queuedCount());
  TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(p, evState("E1", "TD"), 800, false));      // playing id: ignored
  const uint32_t t1 = playMs(AnimId::Touchdown);
  p.update(M_BILLS, t1 - 1);
  TEST_ASSERT_EQUAL(AnimId::Touchdown, p.currentAnim());
  p.update(M_BILLS, t1);   // TD ends, the queued safety starts
  TEST_ASSERT_EQUAL(AnimId::Safety, p.currentAnim());
  TEST_ASSERT_EQUAL_STRING("", p.queuedId(Team::Bills));
  TEST_ASSERT_EQUAL(2, st.saves);
  TEST_ASSERT_EQUAL_STRING("E3", st.id[Team::Bills]);   // E2 was superseded and never played
  const uint32_t t2 = animTotalMs(*animFor(AnimId::Safety));
  p.update(M_BILLS, t1 + t2);
  TEST_ASSERT_FALSE(p.active());
  TEST_ASSERT_EQUAL(2, st.saves);
  // Position goes straight to the new animation's frame 0 at the hand-over.
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(p, evState("E4", "FG"), t1 + t2 + 5, false));
  TEST_ASSERT_EQUAL(0, p.position(t1 + t2 + 5).frame);
}

static void test_anim_repeats() {
  TEST_ASSERT_EQUAL(2, animRepeats(AnimId::Touchdown));
  TEST_ASSERT_EQUAL(2, animRepeats(AnimId::FieldGoal));
  TEST_ASSERT_EQUAL(2, animRepeats(AnimId::ExtraPoint));
  TEST_ASSERT_EQUAL(2, animRepeats(AnimId::TwoPoint));
  TEST_ASSERT_EQUAL(1, animRepeats(AnimId::Safety));
  TEST_ASSERT_EQUAL(1, animRepeats(AnimId::TakeawayInt));
  TEST_ASSERT_EQUAL(1, animRepeats(AnimId::TakeawayFumble));
  TEST_ASSERT_EQUAL(1, animRepeats(AnimId::TakeawayGeneric));
  TEST_ASSERT_EQUAL(1, animRepeats(AnimId::BillsWin));
  TEST_ASSERT_EQUAL(1, animRepeats(AnimId::HockeyGoal));
  TEST_ASSERT_EQUAL(1, animRepeats(AnimId::HockeyGoal));
  TEST_ASSERT_EQUAL(1, animRepeats(AnimId::HockeyWin));
  TEST_ASSERT_EQUAL(1, animRepeats(AnimId::None));
}

// A field goal has no tail: two baked passes and it ends.
static void test_fg_plays_twice_no_tail() {
  EventQueue p(nullptr);
  p.begin(THREE);
  const Anim *fg = animFor(AnimId::FieldGoal);
  const uint32_t baked = animBakedMs(*fg);
  p.playDirect(AnimId::FieldGoal, 1000);
  TEST_ASSERT_EQUAL(0, p.position(1000 + baked).frame);   // pass 2 starts
  AnimPos pos = p.position(1000 + baked * 2 - 1);
  TEST_ASSERT_TRUE(pos.active);
  TEST_ASSERT_FALSE(pos.tail);
  TEST_ASSERT_EQUAL(fg->frameCount - 1, pos.frame);
  TEST_ASSERT_FALSE(p.position(1000 + baked * 2).active);
  p.update(M_BILLS, 1000 + baked * 2);
  TEST_ASSERT_FALSE(p.active());
  TEST_ASSERT_EQUAL_UINT32(1000 + baked * 2, p.lastEnd().endMs);
}

// Everything else plays once: the tail starts right after the baked frames.
static void test_non_scoring_anims_play_once() {
  EventQueue p(nullptr);
  p.begin(THREE);
  const Anim *ta = animFor(AnimId::TakeawayInt);
  p.playDirect(AnimId::TakeawayInt, 0);
  TEST_ASSERT_FALSE(p.position(animBakedMs(*ta) - 1).tail);
  TEST_ASSERT_EQUAL(ta->frameCount - 1, p.position(animBakedMs(*ta) - 1).frame);
  TEST_ASSERT_EQUAL_UINT32(animTotalMs(*ta), playMs(AnimId::TakeawayInt));
  TEST_ASSERT_FALSE(p.position(animTotalMs(*ta)).active);
  const Anim *g = animFor(AnimId::HockeyGoal, Team::Sabres);
  p.playDirect(AnimId::HockeyGoal, 0, 0, Team::Sabres);
  TEST_ASSERT_FALSE(p.position(animBakedMs(*g) - 1).tail);
  TEST_ASSERT_TRUE(p.position(animBakedMs(*g)).tail);
  TEST_ASSERT_TRUE(p.position(animBakedMs(*g) + g->tailMs - 1).tail);
  TEST_ASSERT_FALSE(p.position(animBakedMs(*g) + g->tailMs).active);
}

// TD-first chain: touchdown x2 + its own tail, then the PAT x2 + its tail.
static void test_queue_td_first_chain_plays_each_twice() {
  EventQueue q(nullptr);
  q.begin(THREE);
  primeBills(q);
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(q, evState("4018731052718-pat", "PAT"), 1000, false));
  const uint32_t tdBaked = animBakedMs(*animFor(AnimId::Touchdown));
  const uint32_t patBaked = animBakedMs(*animFor(AnimId::ExtraPoint));
  const uint32_t tdTail = animFor(AnimId::Touchdown)->tailMs;
  const uint32_t patTail = animFor(AnimId::ExtraPoint)->tailMs;   // featured: its own tail
  TEST_ASSERT_EQUAL(0, q.position(1000 + tdBaked).frame);   // touchdown pass 2
  TEST_ASSERT_EQUAL(AnimId::Touchdown, q.position(1000 + tdBaked * 2 + tdTail - 1).anim);
  TEST_ASSERT_TRUE(q.position(1000 + tdBaked * 2 + tdTail - 1).tail);
  q.update(M_BILLS, 1000 + tdBaked * 2 + tdTail - 1);
  TEST_ASSERT_EQUAL(AnimId::Touchdown, q.currentAnim());
  const uint32_t t1 = 1000 + tdBaked * 2 + tdTail;
  q.update(M_BILLS, t1);
  TEST_ASSERT_EQUAL(AnimId::ExtraPoint, q.currentAnim());
  TEST_ASSERT_EQUAL(AnimId::Touchdown, q.lastEnd().anim);
  TEST_ASSERT_EQUAL_UINT32(t1, q.lastEnd().endMs);
  TEST_ASSERT_EQUAL(0, q.position(t1).frame);
  TEST_ASSERT_EQUAL(0, q.position(t1 + patBaked).frame);   // PAT pass 2
  TEST_ASSERT_FALSE(q.position(t1 + patBaked * 2 - 1).tail);
  TEST_ASSERT_TRUE(q.position(t1 + patBaked * 2).tail);
  TEST_ASSERT_TRUE(q.position(t1 + patBaked * 2 + patTail - 1).active);
  q.update(M_BILLS, t1 + patBaked * 2 + patTail - 1);
  TEST_ASSERT_TRUE(q.active());
  q.update(M_BILLS, t1 + patBaked * 2 + patTail);
  TEST_ASSERT_FALSE(q.active());
  TEST_ASSERT_EQUAL(AnimId::ExtraPoint, q.lastEnd().anim);
  TEST_ASSERT_EQUAL_UINT32(t1 + patBaked * 2 + patTail, q.lastEnd().endMs);
}

static void test_event_playback_timeline() {
  EventQueue p(nullptr);
  p.begin(THREE);
  const Anim *td = animFor(AnimId::Touchdown);
  p.playDirect(AnimId::Touchdown, 5000);
  AnimPos pos = p.position(5000);
  TEST_ASSERT_TRUE(pos.active);
  TEST_ASSERT_EQUAL(0, pos.frame);
  TEST_ASSERT_FALSE(pos.tail);
  TEST_ASSERT_EQUAL(0, p.position(5069).frame);
  TEST_ASSERT_EQUAL(1, p.position(5070).frame);     // 70 ms frames (barber pole)
  TEST_ASSERT_EQUAL(9, p.position(5000 + 699).frame);
  TEST_ASSERT_EQUAL(10, p.position(5000 + 700).frame);
  const uint32_t baked = animBakedMs(*td);
  TEST_ASSERT_EQUAL(3140, baked);
  // Bills scoring clips play their baked frames twice, then the tail once.
  pos = p.position(5000 + baked - 1);                // end of pass 1
  TEST_ASSERT_FALSE(pos.tail);
  TEST_ASSERT_EQUAL(td->frameCount - 1, pos.frame);
  pos = p.position(5000 + baked);                    // pass 2 starts over at frame 0
  TEST_ASSERT_TRUE(pos.active);
  TEST_ASSERT_FALSE(pos.tail);
  TEST_ASSERT_EQUAL(0, pos.frame);
  TEST_ASSERT_EQUAL(1, p.position(5000 + baked + 70).frame);
  pos = p.position(5000 + baked * 2 - 1);            // last baked frame of pass 2
  TEST_ASSERT_FALSE(pos.tail);
  TEST_ASSERT_EQUAL(td->frameCount - 1, pos.frame);
  pos = p.position(5000 + baked * 2);                // the dynamic tail: live screen, 1500 ms
  TEST_ASSERT_TRUE(pos.active);
  TEST_ASSERT_TRUE(pos.tail);
  TEST_ASSERT_TRUE(p.position(5000 + baked * 2 + 1499).tail);
  TEST_ASSERT_FALSE(p.position(5000 + baked * 2 + 1500).active);
  p.update(M_BILLS, 5000 + baked * 2 + 1499);
  TEST_ASSERT_TRUE(p.active());
  p.update(M_BILLS, 5000 + baked * 2 + 1500);
  TEST_ASSERT_FALSE(p.active());
  TEST_ASSERT_TRUE(p.lastEnd().valid);
  TEST_ASSERT_EQUAL_UINT32(5000 + baked * 2 + 1500, p.lastEnd().endMs);
  // Durations: TD 4.64 s total (same as the GIF), win 4.52 s, safety ~2.5 s.
  TEST_ASSERT_EQUAL(4640, animTotalMs(*td));
  TEST_ASSERT_EQUAL(4520, animTotalMs(*animFor(AnimId::BillsWin)));
  TEST_ASSERT_EQUAL(2440, animTotalMs(*animFor(AnimId::Safety)));
  TEST_ASSERT_EQUAL(2660, animTotalMs(*animFor(AnimId::FieldGoal)));
  TEST_ASSERT_EQUAL(2460, animTotalMs(*animFor(AnimId::TakeawayInt)));
  // millis() wrap-around mid-animation
  p.playDirect(AnimId::FieldGoal, 0xFFFFFF00u);
  TEST_ASSERT_TRUE(p.position(0xFFFFFF00u + 1000).active);
  TEST_ASSERT_EQUAL(0, p.position(0xFFFFFF00u).frame);
  p.update(M_BILLS, 0xFFFFFF00u + playMs(AnimId::FieldGoal) - 1);
  TEST_ASSERT_TRUE(p.active());
  p.update(M_BILLS, 0xFFFFFF00u + playMs(AnimId::FieldGoal));
  TEST_ASSERT_FALSE(p.active());
  // Direct play: replaces the current animation, drops the queue, never persists or dedupes.
  FakeStore st;
  EventQueue q(&st);
  q.begin(THREE);
  primeBills(q);
  feedBills(q, evState("X1", "TD"), 0, false);
  feedBills(q, evState("X2", "FG"), 10, false);   // queued
  q.playDirect(AnimId::Safety, 20);
  TEST_ASSERT_EQUAL(AnimId::Safety, q.currentAnim());
  TEST_ASSERT_EQUAL_STRING("", q.queuedId(Team::Bills));
  TEST_ASSERT_EQUAL(0, q.queuedCount());
  TEST_ASSERT_EQUAL(1, st.saves);
  q.playDirect(AnimId::Safety, 30);   // again: plays again
  TEST_ASSERT_TRUE(q.active());
  q.playDirect(AnimId::None, 40);     // ignored
  TEST_ASSERT_EQUAL(AnimId::Safety, q.currentAnim());
  q.stop();
  TEST_ASSERT_FALSE(q.active());
}

// ------------------------------------------------------------------ event queue: multi-team (SPEC 7.2, 8.4, 9)
static KeptBoard board3(const BillsState &b, const HockeyState &s, const HockeyState &r) {
  KeptBoard k;
  for (Team t : DEF_ORDER) k.b.add(t);
  BILLS(k.b) = b;
  SABRES(k.b) = s;
  AMERKS(k.b) = r;
  return k;
}

static HockeyState hkState(int us, int opp, const char *abbr, uint32_t bg, const char *per, const char *clock);

static HockeyState hkEv(const char *id, const char *type, const char *src = "nhl") {
  HockeyState s = hkState(2, 1, "SEA", 0x99D9D9, "2ND", "8:42");
  snprintf(s.eventId, sizeof s.eventId, "%s", id);
  snprintf(s.eventType, sizeof s.eventType, "%s", type);
  snprintf(s.src, sizeof s.src, "%s", src);
  return s;
}

static HockeyState hkNoEv(const char *src = "nhl") { return hkEv("", "", src); }

// Review Focus 2: a goal id and a WIN id already in the feed at boot are recorded, never played.
static void test_queue_boot_priming_never_plays_first_block() {
  FakeStore st;
  EventQueue q(&st);
  q.begin(THREE);
  BillsState win = evState("401-final", "WIN");
  win.state = GameState::Post;
  const KeptBoard k = board3(win, hkEv("2026020481-512", "GOAL"), hkNoEv("ht"));
  TEST_ASSERT_EQUAL(EventDecision::Recorded, q.onBoard(k, M_BILLS, 1000, false));
  TEST_ASSERT_FALSE(q.active());
  TEST_ASSERT_EQUAL(0, q.queuedCount());
  TEST_ASSERT_EQUAL_STRING("401-final", st.id[Team::Bills]);
  TEST_ASSERT_EQUAL_STRING("2026020481-512", st.id[Team::Sabres]);
  TEST_ASSERT_EQUAL_STRING("", st.id[Team::Amerks]);
  // Every later poll with the same ids: nothing.
  TEST_ASSERT_EQUAL(EventDecision::Ignored, q.onBoard(k, M_BILLS, 2000, false));
  TEST_ASSERT_EQUAL(EventDecision::Ignored, q.onBoard(k, M_BILLS, 60000, false));
  TEST_ASSERT_FALSE(q.active());
  TEST_ASSERT_EQUAL(2, st.saves);
  // A new Sabres goal after priming plays.
  const KeptBoard k2 = board3(win, hkEv("2026020481-600", "GOAL"), hkNoEv("ht"));
  TEST_ASSERT_EQUAL(EventDecision::Started, q.onBoard(k2, M_BILLS, 70000, false));
  TEST_ASSERT_EQUAL(AnimId::HockeyGoal, q.currentAnim());
  TEST_ASSERT_TRUE(q.currentTeam() == Team::Sabres);
  TEST_ASSERT_EQUAL(Team::Sabres, q.currentTeam());
  // A primed id equal to the stored one is not written again (no flash wear on every boot).
  EventQueue q2(&st);
  q2.begin(THREE);
  const int before = st.saves;
  TEST_ASSERT_EQUAL(EventDecision::Ignored, q2.onBoard(k2, M_BILLS, 0, false));
  TEST_ASSERT_EQUAL(before, st.saves);
}

static void test_queue_priming_per_team_when_block_appears_later() {
  FakeStore st;
  EventQueue q(&st);
  q.begin(THREE);
  HockeyState none;   // invalid: the Amerks block has not arrived yet
  TEST_ASSERT_EQUAL(EventDecision::Ignored, q.onBoard(board3(mockState(), hkNoEv(), none), M_BILLS, 0, false));
  // The Amerks block first becomes valid with a goal already in it: recorded, not played.
  HockeyState roc = hkEv("ahl-77-g3", "GOAL", "ht");
  TEST_ASSERT_EQUAL(EventDecision::Recorded, q.onBoard(board3(mockState(), hkNoEv(), roc), M_BILLS, 1000, false));
  TEST_ASSERT_FALSE(q.active());
  TEST_ASSERT_EQUAL_STRING("ahl-77-g3", st.id[Team::Amerks]);
  // The next Amerks goal plays; the Sabres (already primed) goal plays too, after it.
  roc = hkEv("ahl-77-g4", "GOAL", "ht");
  TEST_ASSERT_EQUAL(EventDecision::Started, q.onBoard(board3(mockState(), hkNoEv(), roc), M_BILLS, 2000, false));
  TEST_ASSERT_EQUAL(AnimId::HockeyGoal, q.currentAnim());
  TEST_ASSERT_TRUE(q.currentTeam() == Team::Amerks);
  TEST_ASSERT_EQUAL(EventDecision::Queued,
                    q.onBoard(board3(mockState(), hkEv("nhl-1", "GOAL"), roc), M_BILLS, 2100, false));
  TEST_ASSERT_EQUAL_STRING("nhl-1", q.queuedId(Team::Sabres));
}

// 7.2: src nhl -> espn with a new (synthesized) id records without playing.
static void test_queue_source_flip_records_without_playing() {
  FakeStore st;
  EventQueue q(&st);
  q.begin(THREE);
  BillsState b = mockState();
  HockeyState none;
  TEST_ASSERT_EQUAL(EventDecision::Recorded,
                    q.onBoard(board3(b, hkEv("2026020481-512", "GOAL", "nhl"), none), M_SABRES, 0, false));   // primes
  TEST_ASSERT_EQUAL(EventDecision::Recorded,
                    q.onBoard(board3(b, hkEv("401999-g2", "GOAL", "espn"), none), M_SABRES, 1000, false));
  TEST_ASSERT_FALSE(q.active());
  TEST_ASSERT_EQUAL_STRING("401999-g2", st.id[Team::Sabres]);
  // Same source again: the next goal plays.
  TEST_ASSERT_EQUAL(EventDecision::Started,
                    q.onBoard(board3(b, hkEv("401999-g3", "GOAL", "espn"), none), M_SABRES, 2000, false));
  TEST_ASSERT_EQUAL(AnimId::HockeyGoal, q.currentAnim());
  TEST_ASSERT_TRUE(q.currentTeam() == Team::Sabres);
  q.stop();
  // Flip back with the same id the feed already had: nothing at all.
  TEST_ASSERT_EQUAL(EventDecision::Ignored,
                    q.onBoard(board3(b, hkEv("401999-g3", "GOAL", "nhl"), none), M_SABRES, 3000, false));
  // A flip also drops a goal of that team still waiting in the queue (a newer id was recorded over it).
  q.playDirect(AnimId::Touchdown, 4000);
  TEST_ASSERT_EQUAL(EventDecision::Queued,
                    q.onBoard(board3(b, hkEv("nhl-9", "GOAL", "nhl"), none), M_SABRES, 4100, false));
  TEST_ASSERT_EQUAL(EventDecision::Recorded,
                    q.onBoard(board3(b, hkEv("401999-g5", "GOAL", "espn"), none), M_SABRES, 4200, false));
  TEST_ASSERT_EQUAL_STRING("", q.queuedId(Team::Sabres));
  TEST_ASSERT_EQUAL(0, q.queuedCount());
}

// I1: a block without `src` neither counts as a flip nor forgets the last source: nhl, then missing, then espn with a
// synthesized id is still a flip (records, never replays the goal).
static void test_queue_missing_src_keeps_last_source() {
  FakeStore st;
  EventQueue q(&st);
  q.begin(THREE);
  HockeyState none;
  TEST_ASSERT_EQUAL(EventDecision::Ignored, q.onBoard(board3(mockState(), hkNoEv("nhl"), none), M_SABRES, 0, false));
  TEST_ASSERT_EQUAL(EventDecision::Started,
                    q.onBoard(board3(mockState(), hkEv("2026020481-512", "GOAL", "nhl"), none), M_SABRES, 1000, false));
  q.stop();
  // src missing, same id: nothing (and not a flip).
  TEST_ASSERT_EQUAL(EventDecision::Ignored,
                    q.onBoard(board3(mockState(), hkEv("2026020481-512", "GOAL", ""), none), M_SABRES, 2000, false));
  // espn with the synthesized id of the same goal: a flip from nhl, recorded, not played.
  TEST_ASSERT_EQUAL(EventDecision::Recorded,
                    q.onBoard(board3(mockState(), hkEv("401999-g2", "GOAL", "espn"), none), M_SABRES, 3000, false));
  TEST_ASSERT_FALSE(q.active());
  // A missing src with a new id is a real new goal: plays.
  TEST_ASSERT_EQUAL(EventDecision::Started,
                    q.onBoard(board3(mockState(), hkEv("401999-g3", "GOAL", ""), none), M_SABRES, 4000, false));
  q.stop();
  // ...and espn is still remembered: back to espn with a new id plays (no flip).
  TEST_ASSERT_EQUAL(EventDecision::Started,
                    q.onBoard(board3(mockState(), hkEv("401999-g4", "GOAL", "espn"), none), M_SABRES, 5000, false));
  // Safe mode with a missing src does not forget the source either.
  q.skipAll(board3(mockState(), hkEv("401999-g4", "GOAL", ""), none), false);
  TEST_ASSERT_EQUAL(EventDecision::Recorded,
                    q.onBoard(board3(mockState(), hkEv("2026020481-900", "GOAL", "nhl"), none), M_SABRES, 6000, false));
}

// Review Focus 5: a detail:false block never plays (not even a WIN); its ids are recorded.
static void test_queue_detail_false_never_plays() {
  FakeStore st;
  EventQueue q(&st);
  q.begin(THREE);
  HockeyState none;
  HockeyState roc = hkNoEv("web");
  roc.detail = false;
  TEST_ASSERT_EQUAL(EventDecision::Ignored, q.onBoard(board3(mockState(), none, roc), M_AMERKS, 0, false));   // primes
  roc = hkEv("ahl-5-g1", "GOAL", "web");
  roc.detail = false;
  TEST_ASSERT_EQUAL(EventDecision::Recorded, q.onBoard(board3(mockState(), none, roc), M_AMERKS, 1000, false));
  TEST_ASSERT_FALSE(q.active());
  TEST_ASSERT_EQUAL_STRING("ahl-5-g1", st.id[Team::Amerks]);
  roc = hkEv("ahl-5-final", "WIN", "web");
  roc.detail = false;
  roc.state = GameState::Post;
  TEST_ASSERT_EQUAL(EventDecision::Recorded, q.onBoard(board3(mockState(), none, roc), M_AMERKS, 2000, false));
  TEST_ASSERT_FALSE(q.active());
  TEST_ASSERT_EQUAL(0, q.queuedCount());
  TEST_ASSERT_EQUAL_STRING("ahl-5-final", st.id[Team::Amerks]);
  TEST_ASSERT_EQUAL(EventDecision::Ignored, q.onBoard(board3(mockState(), none, roc), M_AMERKS, 3000, false));
  // A mock with detail:false does not play either.
  roc.eventId[0] = 0;
  snprintf(roc.eventId, sizeof roc.eventId, "%s", "mock-final");
  TEST_ASSERT_NOT_EQUAL(EventDecision::Started, q.onBoard(board3(mockState(), none, roc), M_AMERKS, 4000, true));
  TEST_ASSERT_FALSE(q.active());
}

// Review Focus 3: a 30-character id (longer than the old 28-byte buffer) plays once across two polls and a reboot.
static void test_queue_long_id_40_bytes_plays_once() {
  const char *ID30 = "401873105640-abcdefghijklmnopq";   // 30 chars
  TEST_ASSERT_EQUAL(30, (int)strlen(ID30));
  const char *IDH = "2026020481-123456789012345678901234567";   // 38 chars, hockey
  FakeStore st;
  {
    EventQueue q(&st);
    q.begin(THREE);
    primeBills(q);
    TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(q, evState(ID30, "TD"), 1000, false));
    TEST_ASSERT_EQUAL_STRING(ID30, st.id[Team::Bills]);
    TEST_ASSERT_EQUAL_STRING(ID30, q.lastPlayedId(Team::Bills));
    TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(q, evState(ID30, "TD"), 2000, false));
    q.update(M_BILLS, 100000);
    TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(q, evState(ID30, "TD"), 100001, false));
    TEST_ASSERT_EQUAL(1, st.saves);
  }
  {
    EventQueue q(&st);   // reboot
    q.begin(THREE);
    TEST_ASSERT_EQUAL_STRING(ID30, q.lastPlayedId(Team::Bills));
    TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(q, evState(ID30, "TD"), 0, false));
    TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(q, evState(ID30, "TD"), 1000, false));
    TEST_ASSERT_FALSE(q.active());
    TEST_ASSERT_EQUAL(1, st.saves);
    // A long id differing only past character 27 is a different event.
    TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(q, evState("401873105640-abcdefghijklmnoX", "TD"), 2000, false));
  }
  // The parser keeps all 30 characters.
  const BillsState p = parseStr("{\"state\":\"in\",\"event\":{\"id\":\"401873105640-abcdefghijklmnopq\",\"type\":\"TD\"}}");
  TEST_ASSERT_EQUAL_STRING(ID30, p.eventId);
  // A long hockey id survives the queue and the store too.
  FakeStore hs;
  EventQueue h(&hs);
  h.begin(THREE);
  HockeyState none;
  h.onBoard(board3(mockState(), hkNoEv(), none), M_SABRES, 0, false);
  TEST_ASSERT_EQUAL(EventDecision::Started, h.onBoard(board3(mockState(), hkEv(IDH, "GOAL"), none), M_SABRES, 10, false));
  TEST_ASSERT_EQUAL_STRING(IDH, hs.id[Team::Sabres]);
}

// Review Focus 4: FIFO across teams, one waiting per team, a newer event for a waiting team replaces it in place.
static void test_queue_fifo_across_teams_newer_replaces_same_team() {
  FakeStore st;
  EventQueue q(&st);
  q.begin(THREE);
  BillsState b = mockState();
  HockeyState s = hkNoEv(), r = hkNoEv("ht");
  q.onBoard(board3(b, s, r), M_BILLS, 0, false);   // primes all three
  b = evState("B1", "TD");
  TEST_ASSERT_EQUAL(EventDecision::Started, q.onBoard(board3(b, s, r), M_BILLS, 100, false));   // playing: Bills TD
  s = hkEv("S1", "GOAL");
  TEST_ASSERT_EQUAL(EventDecision::Queued, q.onBoard(board3(b, s, r), M_BILLS, 200, false));    // 1st waiting: Sabres
  r = hkEv("R1", "GOAL", "ht");
  TEST_ASSERT_EQUAL(EventDecision::Queued, q.onBoard(board3(b, s, r), M_BILLS, 300, false));    // 2nd waiting: Amerks
  b = evState("B2", "FG");
  TEST_ASSERT_EQUAL(EventDecision::Queued, q.onBoard(board3(b, s, r), M_BILLS, 400, false));    // 3rd waiting: Bills
  TEST_ASSERT_EQUAL(3, q.queuedCount());
  s = hkEv("S2", "GOAL");   // newer Sabres goal: replaces S1 in place (still first)
  TEST_ASSERT_EQUAL(EventDecision::Queued, q.onBoard(board3(b, s, r), M_BILLS, 500, false));
  TEST_ASSERT_EQUAL(3, q.queuedCount());
  TEST_ASSERT_EQUAL_STRING("S2", q.queuedId(Team::Sabres));
  TEST_ASSERT_EQUAL(1, st.teamSaves[Team::Bills]);   // only B1 written so far
  TEST_ASSERT_EQUAL(0, st.teamSaves[Team::Sabres]);
  // Play out: Sabres S2, then Amerks R1, then Bills B2.
  uint32_t t = 100 + playMs(AnimId::Touchdown);
  q.update(M_BILLS, t);
  TEST_ASSERT_EQUAL(AnimId::HockeyGoal, q.currentAnim());
  TEST_ASSERT_TRUE(q.currentTeam() == Team::Sabres);
  TEST_ASSERT_EQUAL_STRING("S2", st.id[Team::Sabres]);   // persisted at start; S1 never played
  TEST_ASSERT_EQUAL(2, q.queuedCount());
  t += animTotalMs(*animFor(AnimId::HockeyGoal, Team::Sabres), HK_GOAL_TAIL_UNFEATURED_MS);
  q.update(M_BILLS, t);
  TEST_ASSERT_EQUAL(AnimId::HockeyGoal, q.currentAnim());
  TEST_ASSERT_TRUE(q.currentTeam() == Team::Amerks);
  TEST_ASSERT_EQUAL_STRING("R1", st.id[Team::Amerks]);
  t += animTotalMs(*animFor(AnimId::HockeyGoal, Team::Amerks), HK_GOAL_TAIL_UNFEATURED_MS);
  q.update(M_BILLS, t);
  TEST_ASSERT_EQUAL(AnimId::FieldGoal, q.currentAnim());
  TEST_ASSERT_EQUAL_STRING("B2", st.id[Team::Bills]);
  TEST_ASSERT_EQUAL(0, q.queuedCount());
  t += playMs(AnimId::FieldGoal);
  q.update(M_BILLS, t);
  TEST_ASSERT_FALSE(q.active());
  // Nothing replays afterwards.
  TEST_ASSERT_EQUAL(EventDecision::Ignored, q.onBoard(board3(b, s, r), M_BILLS, t + 10, false));
}

// The featured mask is read when the event starts: queued while featured, started unfeatured -> 5 s goal tail.
static void test_queue_tail_decided_at_start_from_featured_mask() {
  EventQueue q(nullptr);
  q.begin(THREE);
  HockeyState none;
  q.onBoard(board3(mockState(), hkNoEv(), none), M_SABRES, 0, false);   // primes
  q.playDirect(AnimId::Safety, 0);
  TEST_ASSERT_EQUAL(EventDecision::Queued, q.onBoard(board3(mockState(), hkEv("S1", "GOAL"), none), M_SABRES, 10, false));
  const uint32_t t0 = animTotalMs(*animFor(AnimId::Safety));
  q.update(M_BILLS, t0);   // Sabres no longer featured when it starts
  TEST_ASSERT_EQUAL(AnimId::HockeyGoal, q.currentAnim());
  TEST_ASSERT_TRUE(q.currentTeam() == Team::Sabres);
  const uint32_t baked = animBakedMs(*animFor(AnimId::HockeyGoal, Team::Sabres));
  TEST_ASSERT_TRUE(q.position(t0 + baked + HK_GOAL_TAIL_UNFEATURED_MS - 1).tail);
  TEST_ASSERT_FALSE(q.position(t0 + baked + HK_GOAL_TAIL_UNFEATURED_MS).active);
  q.update(M_SABRES, t0 + baked + HK_GOAL_TAIL_UNFEATURED_MS);   // a later mask does not change a running tail
  TEST_ASSERT_FALSE(q.active());
  TEST_ASSERT_TRUE(q.lastEnd().valid);
  TEST_ASSERT_EQUAL(Team::Sabres, q.lastEnd().team);
  TEST_ASSERT_EQUAL(AnimId::HockeyGoal, q.lastEnd().anim);
  TEST_ASSERT_TRUE(q.lastEnd().team == Team::Sabres);
  TEST_ASSERT_FALSE(q.lastEnd().featured);
  TEST_ASSERT_EQUAL_UINT32(t0 + baked + HK_GOAL_TAIL_UNFEATURED_MS, q.lastEnd().endMs);
  // Featured at start: the 3 s tail.
  const uint32_t t1 = 100000;
  TEST_ASSERT_EQUAL(EventDecision::Started, q.onBoard(board3(mockState(), hkEv("S2", "GOAL"), none), M_SABRES, t1, false));
  TEST_ASSERT_TRUE(q.position(t1 + baked + HK_GOAL_TAIL_MS - 1).tail);
  TEST_ASSERT_FALSE(q.position(t1 + baked + HK_GOAL_TAIL_MS).active);
  q.update(M_SABRES, t1 + baked + HK_GOAL_TAIL_MS);
  TEST_ASSERT_TRUE(q.lastEnd().featured);
  // Bills touchdown: its own 1.5 s tail featured, 5 s not.
  const Anim *td = animFor(AnimId::Touchdown);
  const uint32_t t2 = 200000;
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(q, evState("T1", "TD"), t2, false));   // Bills primed above
  TEST_ASSERT_FALSE(q.position(t2 + playMs(AnimId::Touchdown)).active);
  q.update(M_BILLS, t2 + playMs(AnimId::Touchdown));
  const uint32_t t3 = 300000;
  TEST_ASSERT_EQUAL(EventDecision::Started, q.onBoard(billsBoard(evState("T2", "TD")), M_SABRES, t3, false));
  TEST_ASSERT_TRUE(q.position(t3 + playMs(AnimId::Touchdown, TD_TAIL_UNFEATURED_MS) - 1).tail);
  TEST_ASSERT_FALSE(q.position(t3 + playMs(AnimId::Touchdown, TD_TAIL_UNFEATURED_MS)).active);
}

// R6: an unfeatured FG / SAFETY / TAKEAWAY plays as baked, then the peek hold lasts EVENT_HOLD_UNFEATURED_MS.
static void test_queue_unfeatured_fg_sets_hold() {
  TEST_ASSERT_EQUAL_UINT32(5000, EVENT_HOLD_UNFEATURED_MS);
  EventQueue q(nullptr);
  q.begin(THREE);
  primeBills(q);
  Team t = Team::Amerks;
  TEST_ASSERT_FALSE(q.holdActive(0, t));
  TEST_ASSERT_EQUAL(EventDecision::Started, q.onBoard(billsBoard(evState("F1", "FG")), M_SABRES, 1000, false));
  const uint32_t total = playMs(AnimId::FieldGoal);   // two baked passes, no tail stretch
  TEST_ASSERT_TRUE(q.position(1000 + total - 1).active);
  TEST_ASSERT_FALSE(q.position(1000 + total).active);
  TEST_ASSERT_FALSE(q.holdActive(1000 + 10, t));   // not while it plays
  q.update(M_SABRES, 1000 + total);
  const uint32_t end = 1000 + total;
  TEST_ASSERT_TRUE(q.holdActive(end, t));
  TEST_ASSERT_EQUAL(Team::Bills, t);
  TEST_ASSERT_TRUE(q.holdActive(end + EVENT_HOLD_UNFEATURED_MS - 1, t));
  TEST_ASSERT_FALSE(q.holdActive(end + EVENT_HOLD_UNFEATURED_MS, t));
  // Featured: no hold.
  TEST_ASSERT_EQUAL(EventDecision::Started, q.onBoard(billsBoard(evState("F2", "SAFETY")), M_BILLS, 50000, false));
  q.update(M_BILLS, 50000 + animTotalMs(*animFor(AnimId::Safety)));
  TEST_ASSERT_FALSE(q.holdActive(50000 + animTotalMs(*animFor(AnimId::Safety)), t));
  // An unfeatured takeaway holds too; an unfeatured touchdown does not (its 5 s tail is the hold).
  TEST_ASSERT_EQUAL(EventDecision::Started, q.onBoard(billsBoard(evState("F3", "TAKEAWAY", "INT")), 0, 60000, false));
  const uint32_t e3 = 60000 + animTotalMs(*animFor(AnimId::TakeawayInt));
  q.update(0, e3);
  TEST_ASSERT_TRUE(q.holdActive(e3 + 1, t));
  TEST_ASSERT_EQUAL(EventDecision::Started, q.onBoard(billsBoard(evState("F4", "TD")), 0, 70000, false));
  const uint32_t e4 = 70000 + playMs(AnimId::Touchdown, TD_TAIL_UNFEATURED_MS);
  q.update(0, e4);
  TEST_ASSERT_FALSE(q.holdActive(e4 + 1, t));
  TEST_ASSERT_FALSE(q.lastEnd().featured);
}

static void test_queue_win_tail_never_overridden() {
  EventQueue q(nullptr);
  q.begin(THREE);
  HockeyState none;
  q.onBoard(board3(mockState(), hkNoEv(), none), M_BILLS, 0, false);   // primes
  BillsState w = evState("W1", "WIN");
  w.state = GameState::Post;
  // Bills win, not featured: its own tail.
  TEST_ASSERT_EQUAL(EventDecision::Started, q.onBoard(board3(w, hkNoEv(), none), M_SABRES, 1000, false));
  const Anim *bw = animFor(AnimId::BillsWin);
  TEST_ASSERT_TRUE(q.position(1000 + animTotalMs(*bw) - 1).active);
  TEST_ASSERT_FALSE(q.position(1000 + animTotalMs(*bw)).active);
  q.update(M_SABRES, 1000 + animTotalMs(*bw));
  Team t;
  TEST_ASSERT_FALSE(q.holdActive(1000 + animTotalMs(*bw), t));
  // Sabres win, featured or not: the 2 s win tail.
  HockeyState sw = hkEv("S-final", "WIN");
  sw.state = GameState::Post;
  TEST_ASSERT_EQUAL(EventDecision::Started, q.onBoard(board3(w, sw, none), M_BILLS, 20000, false));
  const Anim *hw = animFor(AnimId::HockeyWin, Team::Sabres);
  TEST_ASSERT_EQUAL_UINT32(animBakedMs(*hw) + HK_WIN_TAIL_MS, animTotalMs(*hw));
  TEST_ASSERT_TRUE(q.position(20000 + animTotalMs(*hw) - 1).tail);
  TEST_ASSERT_FALSE(q.position(20000 + animTotalMs(*hw)).active);
}

// R7: mocks play, dedupe per team, never persist and never prime (the real first block after a mock still primes).
static void test_queue_mock_plays_not_persisted_not_primed() {
  FakeStore st;
  EventQueue q(&st);
  q.begin(THREE);
  HockeyState none;
  const KeptBoard m = board3(evState("MB", "TD"), hkEv("MS", "GOAL"), none);
  TEST_ASSERT_EQUAL(EventDecision::Started, q.onBoard(m, M_BILLS, 0, true));   // no priming for mocks
  TEST_ASSERT_EQUAL(AnimId::Touchdown, q.currentAnim());
  TEST_ASSERT_EQUAL(1, q.queuedCount());
  TEST_ASSERT_EQUAL_STRING("MS", q.queuedId(Team::Sabres));
  TEST_ASSERT_EQUAL(EventDecision::Ignored, q.onBoard(m, M_BILLS, 10, true));   // deduped per team
  q.update(M_BILLS, 100000);
  q.update(M_BILLS, 200000);
  TEST_ASSERT_FALSE(q.active());
  TEST_ASSERT_EQUAL(0, st.saves);
  TEST_ASSERT_EQUAL_STRING("", q.lastPlayedId(Team::Bills));
  TEST_ASSERT_EQUAL_STRING("", q.lastPlayedId(Team::Sabres));
  // Back to real data: the first real block still primes (records, never plays), even with the mock's ids gone.
  q.clearMock();
  const KeptBoard real = board3(evState("RB", "TD"), hkEv("RS", "GOAL"), none);
  TEST_ASSERT_EQUAL(EventDecision::Recorded, q.onBoard(real, M_BILLS, 300000, false));
  TEST_ASSERT_FALSE(q.active());
  TEST_ASSERT_EQUAL_STRING("RB", st.id[Team::Bills]);
  // The mock can be shown again after clearMock.
  TEST_ASSERT_EQUAL(EventDecision::Started, q.onBoard(m, M_BILLS, 400000, true));
  TEST_ASSERT_EQUAL_STRING("RB", st.id[Team::Bills]);
}

static void test_queue_nvs_keys_per_team() {
  FakeStore st;
  strcpy(st.id[Team::Bills], "B-old");
  strcpy(st.id[Team::Sabres], "S-old");
  strcpy(st.id[Team::Amerks], "R-old");
  EventQueue q(&st);
  q.begin(THREE);
  TEST_ASSERT_TRUE(st.loaded[THREE.t[0]] && st.loaded[THREE.t[1]] && st.loaded[THREE.t[2]]);
  TEST_ASSERT_EQUAL_STRING("B-old", q.lastPlayedId(Team::Bills));
  TEST_ASSERT_EQUAL_STRING("S-old", q.lastPlayedId(Team::Sabres));
  TEST_ASSERT_EQUAL_STRING("R-old", q.lastPlayedId(Team::Amerks));
  q.onBoard(board3(mockState(), hkNoEv(), hkNoEv("ht")), M_BILLS, 0, false);   // primes
  TEST_ASSERT_EQUAL(0, st.saves);
  q.onBoard(board3(mockState(), hkNoEv(), hkEv("R-new", "GOAL", "ht")), M_BILLS, 10, false);
  TEST_ASSERT_EQUAL(1, st.teamSaves[Team::Amerks]);
  TEST_ASSERT_EQUAL(0, st.teamSaves[Team::Sabres]);
  TEST_ASSERT_EQUAL(0, st.teamSaves[Team::Bills]);
  TEST_ASSERT_EQUAL_STRING("R-new", st.id[Team::Amerks]);
  TEST_ASSERT_EQUAL_STRING("S-old", st.id[Team::Sabres]);
  TEST_ASSERT_EQUAL_STRING("B-old", st.id[Team::Bills]);
  // The log callback sees each team's decision.
  static int logged[TEAM_COUNT];
  static EventDecision lastD;
  logged[0] = logged[1] = logged[2] = 0;
  q.setLog([](Team t, const char *, const char *, EventDecision d) {
    logged[(int)t]++;
    lastD = d;
  });
  q.onBoard(board3(evState("B-new", "FG"), hkEv("S-new", "GOAL"), hkEv("R-new", "GOAL", "ht")), M_BILLS, 20, false);
  TEST_ASSERT_EQUAL(1, logged[(int)Team::Bills]);
  TEST_ASSERT_EQUAL(1, logged[(int)Team::Sabres]);
  TEST_ASSERT_EQUAL(0, logged[(int)Team::Amerks]);   // unchanged id: Ignored, not logged
  TEST_ASSERT_EQUAL(EventDecision::Queued, lastD);
}

// ------------------------------------------------------------------ PAT / 2PT clips
static void test_pat_mapping_and_ids() {
  TEST_ASSERT_EQUAL(AnimId::ExtraPoint, animForEvent("PAT", ""));
  TEST_ASSERT_EQUAL(AnimId::TwoPoint, animForEvent("2PT", ""));
  TEST_ASSERT_EQUAL(AnimId::ExtraPoint, animForCommand("pat"));
  TEST_ASSERT_EQUAL(AnimId::TwoPoint, animForCommand("2pt"));
  TEST_ASSERT_EQUAL(AnimId::None, animForEvent("XP", ""));
  char td[EVENT_ID_LEN];
  TEST_ASSERT_TRUE(patTdId("4018731052718-pat", td, sizeof td));
  TEST_ASSERT_EQUAL_STRING("4018731052718", td);
  TEST_ASSERT_TRUE(patTdId("401873105640-2pt", td, sizeof td));
  TEST_ASSERT_EQUAL_STRING("401873105640", td);
  TEST_ASSERT_FALSE(patTdId("4018731052718", td, sizeof td));
  TEST_ASSERT_EQUAL_STRING("", td);
  TEST_ASSERT_FALSE(patTdId("-pat", td, sizeof td));
  TEST_ASSERT_FALSE(patTdId("401-final", td, sizeof td));
  TEST_ASSERT_FALSE(patTdId(nullptr, td, sizeof td));
  char small[5];
  TEST_ASSERT_TRUE(patTdId("123456789-pat", small, sizeof small));   // truncates safely
  TEST_ASSERT_EQUAL_STRING("1234", small);
  // Both clips end on the live screen (dynamic tail, 1.5 s like the touchdown) and match their GIF tails.
  static Frame f;
  const struct { AnimId id; const uint8_t *last; int score; } w[] = {
      {AnimId::ExtraPoint, EXPECTED_extra_point_last, 28}, {AnimId::TwoPoint, EXPECTED_two_point_last, 29}};
  for (const auto &x : w) {
    const Anim *a = animFor(x.id);
    TEST_ASSERT_NOT_NULL(a);
    TEST_ASSERT_EQUAL(AnimTail::Live, a->tail);
    TEST_ASSERT_EQUAL(1500, a->tailMs);
    TEST_ASSERT_TRUE(isPatAnim(x.id));
    const DemoStep *st = nullptr;
    for (int i = 0; i < demoStepCount(); i++)
      if (demoStep(i).anim == x.id) st = &demoStep(i);
    TEST_ASSERT_NOT_NULL(st);
    BillsState ds;
    SelectInput di;
    demoPrepare(*st, 0, ds, di);
    TEST_ASSERT_EQUAL(x.score, ds.bufScore);
    renderAnimTail(f, AnimTail::Live, ds, di);
    assertFrameEquals(x.last, f, a->name);
  }
  TEST_ASSERT_EQUAL_UINT32(1360, animBakedMs(*animFor(AnimId::ExtraPoint)));
  TEST_ASSERT_EQUAL_UINT32(1480, animBakedMs(*animFor(AnimId::TwoPoint)));
  TEST_ASSERT_FALSE(isPatAnim(AnimId::Touchdown));
}

// The board saw the TD: the PAT plays alone.
static void test_queue_pat_after_seen_td() {
  FakeStore st;
  EventQueue q(&st);
  q.begin(THREE);
  primeBills(q);
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(q, evState("4018731052718", "TD"), 1000, false));
  TEST_ASSERT_EQUAL(AnimId::Touchdown, q.currentAnim());
  const uint32_t tdEnd = 1000 + playMs(AnimId::Touchdown);
  q.update(M_BILLS, tdEnd);
  TEST_ASSERT_FALSE(q.active());
  // ~3 min later ESPN appends the extra point: the relay sends <td>-pat.
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(q, evState("4018731052718-pat", "PAT"), 200000, false));
  TEST_ASSERT_EQUAL(AnimId::ExtraPoint, q.currentAnim());
  TEST_ASSERT_EQUAL(AnimId::None, q.chainedAnim());
  TEST_ASSERT_EQUAL_STRING("4018731052718-pat", st.id[Team::Bills]);
  const uint32_t patTotal = playMs(AnimId::ExtraPoint);
  TEST_ASSERT_TRUE(q.position(200000 + patTotal - 1).active);
  TEST_ASSERT_FALSE(q.position(200000 + patTotal).active);
  // The same id on later polls: nothing.
  TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(q, evState("4018731052718-pat", "PAT"), 210000, false));
  // A TD that is still playing when its PAT arrives: the PAT waits and plays alone afterwards.
  q.update(M_BILLS, 300000);
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(q, evState("401873105900", "TD"), 300000, false));
  TEST_ASSERT_EQUAL(EventDecision::Queued, feedBills(q, evState("401873105900-2pt", "2PT"), 301000, false));
  q.update(M_BILLS, 300000 + playMs(AnimId::Touchdown));
  TEST_ASSERT_EQUAL(AnimId::TwoPoint, q.currentAnim());
  TEST_ASSERT_EQUAL(AnimId::None, q.chainedAnim());
}

// ESPN logged the TD late (TD and PAT text together) or the board was offline: the relay only ever sends the PAT. The
// board plays the touchdown first, then the PAT clip, and persists the PAT id.
static void test_queue_pat_without_td_plays_td_first() {
  FakeStore st;
  EventQueue q(&st);
  q.begin(THREE);
  primeBills(q);
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(q, evState("4018731052718-pat", "PAT"), 1000, false));
  TEST_ASSERT_EQUAL(AnimId::Touchdown, q.currentAnim());
  TEST_ASSERT_EQUAL(AnimId::ExtraPoint, q.chainedAnim());
  TEST_ASSERT_EQUAL_STRING("4018731052718-pat", st.id[Team::Bills]);
  const uint32_t tdTotal = playMs(AnimId::Touchdown);   // two baked passes + own 1.5 s tail
  AnimPos p = q.position(1000 + tdTotal - 1);
  TEST_ASSERT_TRUE(p.active);
  TEST_ASSERT_EQUAL(AnimId::Touchdown, p.anim);
  TEST_ASSERT_TRUE(p.tail);
  q.update(M_BILLS, 1000 + tdTotal);
  TEST_ASSERT_EQUAL(AnimId::ExtraPoint, q.currentAnim());
  TEST_ASSERT_EQUAL(AnimId::None, q.chainedAnim());
  p = q.position(1000 + tdTotal);
  TEST_ASSERT_TRUE(p.active);
  TEST_ASSERT_EQUAL(AnimId::ExtraPoint, p.anim);
  TEST_ASSERT_EQUAL(0, p.frame);
  const uint32_t patTotal = playMs(AnimId::ExtraPoint);
  q.update(M_BILLS, 1000 + tdTotal + patTotal);
  TEST_ASSERT_FALSE(q.active());
  TEST_ASSERT_EQUAL(AnimId::ExtraPoint, q.lastEnd().anim);
  // Re-sent on later polls: nothing; after a reboot the stored PAT id is primed, never replayed.
  TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(q, evState("4018731052718-pat", "PAT"), 30000, false));
  EventQueue q2(&st);
  q2.begin(THREE);
  TEST_ASSERT_EQUAL(EventDecision::Ignored, feedBills(q2, evState("4018731052718-pat", "PAT"), 0, false));
  TEST_ASSERT_FALSE(q2.active());

  // Two-point the same way, and the unfeatured tail (5 s) goes to the clip, not the touchdown.
  FakeStore st3;
  EventQueue q3(&st3);
  q3.begin(THREE);
  primeBills(q3);
  TEST_ASSERT_EQUAL(EventDecision::Started, q3.onBoard(billsBoard(evState("401873105640-2pt", "2PT")), M_SABRES, 0, false));
  TEST_ASSERT_EQUAL(AnimId::Touchdown, q3.currentAnim());
  TEST_ASSERT_EQUAL(AnimId::TwoPoint, q3.chainedAnim());
  TEST_ASSERT_FALSE(q3.position(tdTotal).active && q3.position(tdTotal).anim == AnimId::Touchdown);
  q3.update(M_SABRES, tdTotal);
  TEST_ASSERT_EQUAL(AnimId::TwoPoint, q3.currentAnim());
  const uint32_t clip = playMs(AnimId::TwoPoint, TD_TAIL_UNFEATURED_MS);
  TEST_ASSERT_TRUE(q3.position(tdTotal + clip - 1).active);
  TEST_ASSERT_FALSE(q3.position(tdTotal + clip).active);
}

// A TD still waiting in the queue (another team's animation playing) is replaced by its own PAT: TD first, then PAT.
// A PAT whose stored id is an unrelated older event also plays the TD first.
static void test_queue_pat_replaces_waiting_td() {
  FakeStore st;
  EventQueue q(&st);
  q.begin(THREE);
  q.onBoard(board3(mockState(), hkNoEv(), hkNoEv("ht")), M_BILLS, 0, false);   // prime all three
  TEST_ASSERT_EQUAL(EventDecision::Started,
                    q.onBoard(board3(mockState(), hkEv("S-1", "GOAL"), hkNoEv("ht")), M_BILLS, 1000, false));
  TEST_ASSERT_EQUAL(EventDecision::Queued,
                    q.onBoard(board3(evState("401873105640", "TD"), hkEv("S-1", "GOAL"), hkNoEv("ht")), M_BILLS, 2000, false));
  TEST_ASSERT_EQUAL(EventDecision::Queued,
                    q.onBoard(board3(evState("401873105640-pat", "PAT"), hkEv("S-1", "GOAL"), hkNoEv("ht")), M_BILLS, 3000, false));
  TEST_ASSERT_EQUAL(1, q.queuedCount());
  TEST_ASSERT_EQUAL_STRING("401873105640-pat", q.queuedId(Team::Bills));
  q.update(M_BILLS, 1000 + animBakedMs(*animFor(AnimId::HockeyGoal, Team::Sabres)) + HK_GOAL_TAIL_UNFEATURED_MS);   // Sabres unfeatured
  TEST_ASSERT_EQUAL(AnimId::Touchdown, q.currentAnim());
  TEST_ASSERT_EQUAL(AnimId::ExtraPoint, q.chainedAnim());

  FakeStore st2;
  strcpy(st2.id[Team::Bills], "401873105500");   // an older FG
  EventQueue q2(&st2);
  q2.begin(THREE);
  primeBills(q2);
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(q2, evState("401873105640-pat", "PAT"), 0, false));
  TEST_ASSERT_EQUAL(AnimId::Touchdown, q2.currentAnim());
  // Mocks: same rule against the mock id; stop() drops the chained clip.
  q2.stop();
  TEST_ASSERT_EQUAL(AnimId::None, q2.chainedAnim());
  TEST_ASSERT_EQUAL(EventDecision::Started, feedBills(q2, evState("401873105640-pat", "PAT"), 0, true));
  TEST_ASSERT_EQUAL(AnimId::Touchdown, q2.currentAnim());
  q2.stop();
  q2.playDirect(AnimId::ExtraPoint, 0);
  TEST_ASSERT_EQUAL(AnimId::ExtraPoint, q2.currentAnim());
  TEST_ASSERT_EQUAL(AnimId::None, q2.chainedAnim());
}

// ------------------------------------------------------------------ demo mode
static void test_demo_steps_match_mockups() {
  static Frame f;
  struct Want { const char *name; uint32_t t; const uint8_t *px; };
  const Want w[] = {
      {"live", 0, EXPECTED_live},
      {"live", 4000, EXPECTED_live_down},
      {"live", 5999, EXPECTED_live_down},
      {"redzone", 0, EXPECTED_redzone_label},
      {"redzone", 700, EXPECTED_redzone_down},
      {"redzone", 2000, EXPECTED_redzone_label},
      {"tv break", 4000, EXPECTED_live_brk_tv},
      {"timeout bills", 4000, EXPECTED_live_brk_to_buf},
      {"timeout opp", 4000, EXPECTED_live_brk_to_opp},
      {"2 min warning", 4000, EXPECTED_live_brk_2min},
      {"end of quarter", 6999, EXPECTED_live_brk_end1},
      {"halftime", 0, EXPECTED_halftime},
      {"final win", 0, EXPECTED_final_win},
      {"final loss", 0, EXPECTED_final_loss},
      {"next game", 0, EXPECTED_next_game},
      {"next game", 3000, EXPECTED_next_game_time},
      {"next game", 6000, EXPECTED_next_game_tv},
      {"next game < 24 h", 0, EXPECTED_next_game_cd2_lt24},
      {"game day", 0, EXPECTED_gameday},
      {"offseason clock", 0, EXPECTED_offseason},
      {"wifi setup", 0, EXPECTED_wifi_setup},
      {"no internet", 0, EXPECTED_no_wifi},
  };
  for (const Want &x : w) {
    const DemoStep *step = nullptr;
    for (int i = 0; i < demoStepCount(); i++)
      if (!strcmp(demoStep(i).name, x.name)) step = &demoStep(i);
    TEST_ASSERT_NOT_NULL_MESSAGE(step, x.name);
    BillsState s;
    SelectInput in;
    demoPrepare(*step, x.t, s, in);
    renderScreen(f, chooseScreen(s, in), s, in);
    char label[64];
    snprintf(label, sizeof label, "demo %s @%u", x.name, (unsigned)x.t);
    assertFrameEquals(x.px, f, label);
  }
}

static void test_demo_covers_everything_and_renders() {
  bool seen[ANIM_TABLE_COUNT] = {};
  static Frame f;
  for (int i = 0; i < demoStepCount(); i++) {
    const DemoStep &st = demoStep(i);
    if (st.anim != AnimId::None) seen[(int)st.anim] = true;
    for (uint32_t t = 0; t < 12000; t += 700) {
      BillsState s;
      SelectInput in;
      demoPrepare(st, t, s, in);
      renderScreen(f, chooseScreen(s, in), s, in);
      renderAnimTail(f, AnimTail::Live, s, in);
      renderAnimTail(f, AnimTail::Final, s, in);
    }
  }
  for (int i = 0; i < ANIM_TABLE_COUNT; i++) TEST_ASSERT_TRUE_MESSAGE(seen[i], animFor((AnimId)i)->name);
  TEST_ASSERT_EQUAL_STRING(demoStep(0).name, demoStep(demoStepCount()).name);   // wraps
  // Playing every animation through its whole timeline renders every frame.
  for (int i = 0; i < ANIM_TABLE_COUNT; i++) {
    EventQueue p(nullptr);
    p.playDirect((AnimId)i, 0);
    const uint32_t total = playMs((AnimId)i);
    BillsState s = tdState();
    for (uint32_t t = 0; t < total; t += 20) {
      const AnimPos pos = p.position(t);
      TEST_ASSERT_TRUE(pos.active);
      if (pos.tail) renderAnimTail(f, animFor(pos.anim)->tail, s, SelectInput());
      else TEST_ASSERT_TRUE(animDecodeFrame(*animFor(pos.anim, pos.team), pos.frame, f));
    }
    TEST_ASSERT_FALSE(p.position(total).active);
  }
}

// ------------------------------------------------------------------ Phase 5: OTA
static void test_updating_screen() {
  Frame f;
  screenUpdating(f, 50);
  assertFrameEquals(EXPECTED_updating_50, f, "updating_50");
  // bar: 4 px tall, 60 px wide track; fill grows with pct and never leaves the track
  for (int pct : {0, 1, 100, -5, 250}) {
    screenUpdating(f, pct);
    const int p = pct < 0 ? 0 : (pct > 100 ? 100 : pct);
    int green = 0;
    for (int x = 2; x <= 61; x++)
      if (f.get(x, 25) == COLOR_GREEN) green++;
    TEST_ASSERT_EQUAL(p * 60 / 100, green);
    TEST_ASSERT_EQUAL_HEX32(0, f.get(1, 26));    // nothing outside the track
    TEST_ASSERT_EQUAL_HEX32(0, f.get(62, 26));
    TEST_ASSERT_EQUAL_HEX32(0, f.get(30, 24));
    TEST_ASSERT_EQUAL_HEX32(0, f.get(30, 29));
  }
}

static bool semver(const char *s, SemVer *out = nullptr) {
  SemVer v;
  const bool ok = semverParse(s, v);
  if (out) *out = v;
  return ok;
}

static void test_semver_parse() {
  SemVer v;
  TEST_ASSERT_TRUE(semver("1.2.3", &v));
  TEST_ASSERT_EQUAL_UINT32(1, v.major);
  TEST_ASSERT_EQUAL_UINT32(2, v.minor);
  TEST_ASSERT_EQUAL_UINT32(3, v.patch);
  TEST_ASSERT_EQUAL_STRING("", v.pre);
  TEST_ASSERT_TRUE(semver("0.2.0-beta.1", &v));
  TEST_ASSERT_EQUAL_STRING("beta.1", v.pre);
  TEST_ASSERT_TRUE(semver("0.3.0-bad.1"));
  TEST_ASSERT_TRUE(semver("1.0.0-rc.1+build.5", &v));   // build metadata is accepted and ignored
  TEST_ASSERT_EQUAL_STRING("rc.1", v.pre);
  TEST_ASSERT_TRUE(semver("1.0.0+001"));
  TEST_ASSERT_TRUE(semver("0.2.0-beta.1-bad"));
  TEST_ASSERT_TRUE(semver("0.2.0-0"));
  const char *bad[] = {"",        "1",        "1.2",        "1.2.3.4",     "v1.2.3",     "01.2.3",  "1.02.3",
                       "1.2.03",  "1.2.3-",   "1.2.3-.a",   "1.2.3-a..b",  "1.2.3-01",   "1.2.3+",  "1.2.3-a_b",
                       "1.2.x",   " 1.2.3",   "1.2.3 ",     "1.2.3-a.",    "-1.2.3",     "1.2.-3",  "9999999999.0.0"};
  for (const char *b : bad) TEST_ASSERT_FALSE_MESSAGE(semver(b), b);
  TEST_ASSERT_FALSE(semverParse(nullptr, v));
  // a failed parse leaves the output untouched
  SemVer keep;
  keep.major = 7;
  TEST_ASSERT_FALSE(semverParse("nope", keep));
  TEST_ASSERT_EQUAL_UINT32(7, keep.major);
}

static int cmpStr(const char *a, const char *b) {
  SemVer x, y;
  TEST_ASSERT_TRUE_MESSAGE(semverParse(a, x), a);
  TEST_ASSERT_TRUE_MESSAGE(semverParse(b, y), b);
  const int c = semverCompare(x, y);
  return c < 0 ? -1 : (c > 0 ? 1 : 0);
}

static void test_semver_precedence() {
  // SemVer 2.0 section 11 example chain, each strictly lower than the next.
  const char *chain[] = {"1.0.0-alpha",   "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta",
                         "1.0.0-beta.2",  "1.0.0-beta.11", "1.0.0-rc.1",       "1.0.0",
                         "1.0.1",         "1.1.0",         "2.0.0"};
  const int n = sizeof chain / sizeof chain[0];
  for (int i = 0; i < n; i++)
    for (int j = 0; j < n; j++) TEST_ASSERT_EQUAL_MESSAGE(i < j ? -1 : (i > j ? 1 : 0), cmpStr(chain[i], chain[j]), chain[i]);
  // the cases from the brief
  TEST_ASSERT_EQUAL(-1, cmpStr("0.2.0-beta.1", "0.2.0-beta.2"));
  TEST_ASSERT_EQUAL(-1, cmpStr("0.2.0-beta.2", "0.2.0"));
  TEST_ASSERT_EQUAL(1, cmpStr("0.2.0", "0.2.0-beta.9"));
  TEST_ASSERT_EQUAL(-1, cmpStr("0.2.0-beta.9", "0.2.0-beta.10"));   // numeric, not lexical
  TEST_ASSERT_EQUAL(-1, cmpStr("0.1.1", "0.1.10"));
  TEST_ASSERT_EQUAL(-1, cmpStr("0.9.0", "0.10.0"));
  TEST_ASSERT_EQUAL(1, cmpStr("10.0.0", "9.99.99"));
  TEST_ASSERT_EQUAL(0, cmpStr("1.0.0+a", "1.0.0+b"));               // build metadata ignored
  TEST_ASSERT_EQUAL(-1, cmpStr("1.0.0-1", "1.0.0-a"));              // numeric < alphanumeric
  TEST_ASSERT_EQUAL(-1, cmpStr("1.0.0-a", "1.0.0-a.1"));            // shorter is lower
  TEST_ASSERT_EQUAL(-1, cmpStr("1.0.0-9", "1.0.0-10"));
  TEST_ASSERT_EQUAL(-1, cmpStr("1.0.0-a-b", "1.0.0-a-c"));
  // a "-bad" tag above the running version still compares by the normal rules
  TEST_ASSERT_TRUE(semverIsNewer("0.3.0-bad.1", "0.2.0"));
  TEST_ASSERT_FALSE(semverIsNewer("0.2.0-bad.1", "0.2.0"));
}

static void test_semver_is_newer() {
  TEST_ASSERT_TRUE(semverIsNewer("0.1.2", "0.1.1"));
  TEST_ASSERT_FALSE(semverIsNewer("0.1.1", "0.1.1"));
  TEST_ASSERT_FALSE(semverIsNewer("0.1.0", "0.1.1"));
  TEST_ASSERT_TRUE(semverIsNewer("0.2.0-beta.1", "0.1.1"));
  TEST_ASSERT_FALSE(semverIsNewer("0.2.0-beta.1", "0.2.0"));   // a beta never replaces its own release
  TEST_ASSERT_FALSE(semverIsNewer("garbage", "0.1.1"));         // invalid on either side: never update
  TEST_ASSERT_FALSE(semverIsNewer("0.2.0", "garbage"));
  TEST_ASSERT_FALSE(semverIsNewer(nullptr, "0.1.1"));
}

static const char *GOOD_SHA = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

static ManifestError manifestOf(const char *json, OtaManifest *m = nullptr) {
  OtaManifest tmp;
  return parseOtaManifest(json, strlen(json), m ? *m : tmp);
}

static void test_manifest_validation() {
  char json[600];
  OtaManifest m;
  snprintf(json, sizeof json,
           "{\"version\":\"0.2.0-beta.1\",\"url\":\"https://github.com/RobP614/bills-board/releases/download/"
           "v0.2.0-beta.1/firmware-beta.bin\",\"sha256\":\"%s\"}",
           GOOD_SHA);
  TEST_ASSERT_EQUAL(ManifestError::None, manifestOf(json, &m));
  TEST_ASSERT_EQUAL_STRING("0.2.0-beta.1", m.version);
  TEST_ASSERT_EQUAL_STRING("https://github.com/RobP614/bills-board/releases/download/v0.2.0-beta.1/firmware-beta.bin", m.url);
  TEST_ASSERT_EQUAL_STRING(GOOD_SHA, m.sha256);

  // uppercase hex is accepted and normalised; unknown extra fields are ignored
  snprintf(json, sizeof json, "{\"version\":\"1.0.0\",\"url\":\"https://x.example/f.bin\",\"sha256\":\"%s\",\"extra\":1}",
           "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF");
  TEST_ASSERT_EQUAL(ManifestError::None, manifestOf(json, &m));
  TEST_ASSERT_EQUAL_STRING(GOOD_SHA, m.sha256);

  const char *fmt = "{\"version\":%s,\"url\":%s,\"sha256\":%s}";
  char sha[80], v[80], u[80];
  snprintf(sha, sizeof sha, "\"%s\"", GOOD_SHA);
  auto build = [&](const char *ver, const char *url, const char *shaField) {
    snprintf(json, sizeof json, fmt, ver, url, shaField);
    return manifestOf(json);
  };
  snprintf(v, sizeof v, "\"1.0.0\"");
  snprintf(u, sizeof u, "\"https://x.example/f.bin\"");
  TEST_ASSERT_EQUAL(ManifestError::None, build(v, u, sha));
  TEST_ASSERT_EQUAL(ManifestError::BadVersion, build("\"v1.0.0\"", u, sha));
  TEST_ASSERT_EQUAL(ManifestError::BadVersion, build("\"1.0\"", u, sha));
  TEST_ASSERT_EQUAL(ManifestError::BadVersion, build("1", u, sha));
  TEST_ASSERT_EQUAL(ManifestError::BadVersion, build("null", u, sha));
  TEST_ASSERT_EQUAL(ManifestError::BadUrl, build(v, "\"http://x.example/f.bin\"", sha));    // https only
  TEST_ASSERT_EQUAL(ManifestError::BadUrl, build(v, "\"ftp://x.example/f.bin\"", sha));
  TEST_ASSERT_EQUAL(ManifestError::BadUrl, build(v, "\"https://\"", sha));
  TEST_ASSERT_EQUAL(ManifestError::BadUrl, build(v, "\"https:///f.bin\"", sha));
  TEST_ASSERT_EQUAL(ManifestError::BadUrl, build(v, "\"https://x.example/a b\"", sha));
  TEST_ASSERT_EQUAL(ManifestError::BadUrl, build(v, "\"\"", sha));
  TEST_ASSERT_EQUAL(ManifestError::BadUrl, build(v, "null", sha));
  TEST_ASSERT_EQUAL(ManifestError::BadSha, build(v, u, "\"\""));
  TEST_ASSERT_EQUAL(ManifestError::BadSha, build(v, u, "\"abc\""));
  snprintf(sha, sizeof sha, "\"%sa\"", GOOD_SHA);   // 65 chars
  TEST_ASSERT_EQUAL(ManifestError::BadSha, build(v, u, sha));
  snprintf(sha, sizeof sha, "\"g%s\"", GOOD_SHA + 1);   // not hex
  TEST_ASSERT_EQUAL(ManifestError::BadSha, build(v, u, sha));
  TEST_ASSERT_EQUAL(ManifestError::BadSha, build(v, u, "null"));

  // too-long url
  static char longUrl[400];
  strcpy(longUrl, "https://x.example/");
  memset(longUrl + strlen(longUrl), 'a', 300);
  longUrl[18 + 300] = 0;
  char big[900];
  snprintf(big, sizeof big, "{\"version\":\"1.0.0\",\"url\":\"%s\",\"sha256\":\"%s\"}", longUrl, GOOD_SHA);
  TEST_ASSERT_EQUAL(ManifestError::BadUrl, manifestOf(big));

  TEST_ASSERT_EQUAL(ManifestError::BadJson, manifestOf(""));
  TEST_ASSERT_EQUAL(ManifestError::BadJson, manifestOf("<html>not json"));
  TEST_ASSERT_EQUAL(ManifestError::BadJson, manifestOf("[1,2]"));
  TEST_ASSERT_EQUAL(ManifestError::BadJson, manifestOf("{\"version\":"));
  TEST_ASSERT_EQUAL(ManifestError::BadVersion, manifestOf("{}"));   // missing fields

  // a failed parse never writes the output
  OtaManifest keep;
  strcpy(keep.version, "keep");
  TEST_ASSERT_NOT_EQUAL(ManifestError::None, parseOtaManifest("{}", 2, keep));
  TEST_ASSERT_EQUAL_STRING("keep", keep.version);
}

static OtaManifest manifestVer(const char *version) {
  OtaManifest m;
  strcpy(m.version, version);
  strcpy(m.url, "https://x.example/f.bin");
  strcpy(m.sha256, GOOD_SHA);
  return m;
}

static const int64_t T0 = 1796590000;   // an arbitrary "now"

static OtaContext idleCtx() {
  OtaContext c;
  c.currentVersion = "0.1.1";
  c.haveState = true;
  c.lastPollGood = true;
  c.state = GameState::Pre;
  c.nextKickoff = T0 + 2 * 86400;
  c.now = T0;
  return c;
}

// The relay has been silent for a day (model RelaySilence): its "good poll first" rule must not lock the board out of the
// update that carries the relay's new address.
static void test_ota_decide_relay_gone() {
  const OtaManifest newer = manifestVer("0.2.0");
  OtaContext c = idleCtx();
  c.lastPollGood = false;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipPollFailed, otaDecide(newer, c));   // a short outage: wait
  c.relayGone = true;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecide(manifestVer("0.1.1"), c));   // still only a newer version
  c.failedAttempts = OTA_MAX_ATTEMPTS;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipTooManyFailures, otaDecide(newer, c));       // still three strikes
  c.failedAttempts = 0;

  // what the board last heard is a day old: a game that was on then, or no state at all (a restart), blocks nothing
  c.state = GameState::In;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));
  c.state = GameState::Pre;
  c.nextKickoff = c.now + 60;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));
  c.haveState = false;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));

  // it answered this very poll: back, so every guard counts again
  c = idleCtx();
  c.relayGone = true;
  c.state = GameState::In;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipInGame, otaDecide(newer, c));
}

static void test_ota_relay_silence() {
  RelaySilence s;
  for (uint32_t i = 0; i + 1 < OTA_RELAY_GONE_S; i++) s.second(true, false);
  TEST_ASSERT_FALSE(s.gone());
  s.second(false, false);   // WiFi down: that says nothing about the relay
  TEST_ASSERT_FALSE(s.gone());
  s.second(true, false);
  TEST_ASSERT_TRUE(s.gone());
  s.second(false, false);   // and a WiFi drop does not forget it
  TEST_ASSERT_TRUE(s.gone());
  s.second(true, true);     // one good answer does
  TEST_ASSERT_FALSE(s.gone());
  TEST_ASSERT_EQUAL_UINT32(0, s.seconds());
  s.second(true, false);
  TEST_ASSERT_EQUAL_UINT32(1, s.seconds());
}

static void test_ota_decide() {
  const OtaManifest newer = manifestVer("0.2.0");
  OtaContext c = idleCtx();
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecide(manifestVer("0.1.1"), c));
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecide(manifestVer("0.1.0"), c));
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecide(manifestVer("0.1.1-beta.3"), c));
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(manifestVer("0.2.0-beta.1"), c));
  c.currentVersion = "0.2.0-beta.1";
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(manifestVer("0.2.0-beta.2"), c));
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(manifestVer("0.2.0"), c));   // beta board takes the stable release
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecide(manifestVer("0.2.0-beta.1"), c));
  c.currentVersion = "garbage";   // never update from/to an unparsable version
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecide(newer, c));
  c = idleCtx();

  // in-game guard
  c.state = GameState::In;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipInGame, otaDecide(newer, c));
  c.force = true;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));        // u! forces during a game
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecide(manifestVer("0.1.1"), c));   // but never a non-newer version
  c = idleCtx();
  c.state = GameState::Post;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));
  c.state = GameState::None;
  c.nextKickoff = 0;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));

  // kickoff guard: 3 h before up to 1 h after
  c = idleCtx();
  c.nextKickoff = c.now + 3 * 3600 + 1;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));
  c.nextKickoff = c.now + 3 * 3600;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipNearKickoff, otaDecide(newer, c));
  c.nextKickoff = c.now + 60;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipNearKickoff, otaDecide(newer, c));
  c.nextKickoff = c.now - 1800;   // delayed start, still "pre"
  TEST_ASSERT_EQUAL(OtaVerdict::SkipNearKickoff, otaDecide(newer, c));
  c.nextKickoff = c.now - 3600;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));
  c.nextKickoff = c.now + 60;
  c.force = true;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));

  // no state yet / no clock to judge the kickoff guard
  c = idleCtx();
  c.haveState = false;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipNoState, otaDecide(newer, c));
  c = idleCtx();
  c.now = 0;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipNoState, otaDecide(newer, c));
  c.nextKickoff = 0;   // no kickoff known: the clock is not needed
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));

  // 3-strike rule: a version installed OTA_MAX_ATTEMPTS times without validating is skipped (u! overrides)
  c = idleCtx();
  c.failedAttempts = OTA_MAX_ATTEMPTS - 1;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));
  c.failedAttempts = OTA_MAX_ATTEMPTS;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipTooManyFailures, otaDecide(newer, c));
  c.failedAttempts = 99;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipTooManyFailures, otaDecide(newer, c));
  c.force = true;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));

  // only start a download right after a successful /bills poll; u! overrides
  c = idleCtx();
  c.lastPollGood = false;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipPollFailed, otaDecide(newer, c));
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecide(manifestVer("0.1.1"), c));   // not newer: nothing to skip
  c.force = true;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));
  c.force = false;
  c.lastPollGood = true;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(newer, c));
}

static void test_ota_attempt_counter() {
  OtaAttempts a;
  TEST_ASSERT_EQUAL(0, otaAttemptCount(a, "0.2.0"));
  otaAttemptRecord(a, "0.2.0");
  TEST_ASSERT_EQUAL(1, otaAttemptCount(a, "0.2.0"));
  TEST_ASSERT_EQUAL(0, otaAttemptCount(a, "0.2.1"));   // the count belongs to one version
  otaAttemptRecord(a, "0.2.0");
  TEST_ASSERT_EQUAL(2, otaAttemptCount(a, "0.2.0"));

  // below the limit the version is still installed; at the limit it is skipped
  OtaManifest m = manifestVer("0.2.0");
  OtaContext c = idleCtx();
  c.failedAttempts = otaAttemptCount(a, m.version);
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(m, c));
  otaAttemptRecord(a, "0.2.0");   // 3rd failed install (e.g. a crash-loop revert counts like any other)
  TEST_ASSERT_EQUAL(OTA_MAX_ATTEMPTS, otaAttemptCount(a, "0.2.0"));
  c.failedAttempts = otaAttemptCount(a, m.version);
  TEST_ASSERT_EQUAL(OtaVerdict::SkipTooManyFailures, otaDecide(m, c));
  c.force = true;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(m, c));   // u!

  // a new version resets the counter
  m = manifestVer("0.2.1");
  c.force = false;
  c.failedAttempts = otaAttemptCount(a, m.version);
  TEST_ASSERT_EQUAL(0, c.failedAttempts);
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecide(m, c));
  otaAttemptRecord(a, "0.2.1");
  TEST_ASSERT_EQUAL(1, otaAttemptCount(a, "0.2.1"));
  TEST_ASSERT_EQUAL(0, otaAttemptCount(a, "0.2.0"));   // the old version's strikes are forgotten

  // validation clears it
  otaAttemptClear(a);
  TEST_ASSERT_EQUAL(0, otaAttemptCount(a, "0.2.1"));
  TEST_ASSERT_EQUAL(0, a.count);
  otaAttemptRecord(a, "0.2.1");
  TEST_ASSERT_EQUAL(1, otaAttemptCount(a, "0.2.1"));
}

// ---- owner "update now" switch ----------------------------------------------------------------------
static void test_manifest_now_flag() {
  char json[400];
  OtaManifest m;
  const char *fmt = "{\"version\":\"1.0.0\",\"url\":\"https://x.example/f.bin\",\"sha256\":\"%s\"%s}";
  snprintf(json, sizeof json, fmt, GOOD_SHA, "");
  TEST_ASSERT_EQUAL(ManifestError::None, manifestOf(json, &m));
  TEST_ASSERT_FALSE(m.now);   // absent = nightly only
  snprintf(json, sizeof json, fmt, GOOD_SHA, ",\"now\":true");
  TEST_ASSERT_EQUAL(ManifestError::None, manifestOf(json, &m));
  TEST_ASSERT_TRUE(m.now);
  // only the JSON boolean true counts; anything else is ignored and the manifest stays valid
  const char *notNow[] = {",\"now\":false", ",\"now\":\"true\"", ",\"now\":1", ",\"now\":null", ",\"now\":{}", ",\"now\":[true]"};
  for (const char *extra : notNow) {
    snprintf(json, sizeof json, fmt, GOOD_SHA, extra);
    m.now = true;
    TEST_ASSERT_EQUAL_MESSAGE(ManifestError::None, manifestOf(json, &m), extra);
    TEST_ASSERT_FALSE_MESSAGE(m.now, extra);
  }
}

static OtaNowContext nowCtx() {
  OtaNowContext c;
  c.currentVersion = "0.4.0-beta.2";
  c.lastPollGood = true;
  return c;
}

static OtaManifest urgent(const char *version) {
  OtaManifest m = manifestVer(version);
  m.now = true;
  return m;
}

static void test_ota_decide_now() {
  OtaNowContext c = nowCtx();
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecideNow(urgent("0.4.0-beta.3"), c));
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecideNow(urgent("0.4.0"), c));
  // no flag: nothing happens outside the nightly path
  TEST_ASSERT_EQUAL(OtaVerdict::SkipNotUrgent, otaDecideNow(manifestVer("0.4.0-beta.3"), c));
  // same or older version: never (re)installed, flag or not
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecideNow(urgent("0.4.0-beta.2"), c));
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecideNow(urgent("0.4.0-beta.1"), c));
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecideNow(urgent("0.3.9"), c));
  // pending verify: let the running image prove itself first
  c.pendingVerify = true;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipPendingVerify, otaDecideNow(urgent("0.4.0-beta.3"), c));
  c = nowCtx();
  // the attempt limit is NOT ignored (unlike u!)
  c.failedAttempts = OTA_MAX_ATTEMPTS - 1;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecideNow(urgent("0.4.0-beta.3"), c));
  c.failedAttempts = OTA_MAX_ATTEMPTS;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipTooManyFailures, otaDecideNow(urgent("0.4.0-beta.3"), c));
  c = nowCtx();
  c.downloadFailures = OTA_NOW_MAX_DL_FAILS - 1;
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecideNow(urgent("0.4.0-beta.3"), c));
  c.downloadFailures = OTA_NOW_MAX_DL_FAILS;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipDownloadFailures, otaDecideNow(urgent("0.4.0-beta.3"), c));
  c = nowCtx();
  c.lastPollGood = false;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipPollFailed, otaDecideNow(urgent("0.4.0-beta.3"), c));
  // the guards otaDecide applies at night do not exist here: OtaNowContext has no game state or start time by design,
  // and the nightly decision for the same board mid-game still says no
  OtaContext night = idleCtx();
  night.currentVersion = "0.4.0-beta.2";
  night.state = GameState::In;
  TEST_ASSERT_EQUAL(OtaVerdict::SkipInGame, otaDecide(urgent("0.4.0-beta.3"), night));
}

// A version that keeps rolling back is installed at most OTA_MAX_ATTEMPTS times, then the switch is ignored;
// a successful install ends it (same version); a newer flagged version starts again.
static void test_ota_now_cannot_loop() {
  OtaAttempts nvs;
  const OtaManifest m = urgent("0.4.0-beta.3");
  int installs = 0;
  for (int cycle = 0; cycle < 10; cycle++) {
    OtaNowContext c = nowCtx();   // old image, booted again after each rollback: valid, not pending
    c.failedAttempts = otaAttemptCount(nvs, m.version);
    if (otaDecideNow(m, c) != OtaVerdict::Update) break;
    otaAttemptRecord(nvs, m.version);   // counted before the reboot; the new image then never validates
    installs++;
  }
  TEST_ASSERT_EQUAL(OTA_MAX_ATTEMPTS, installs);

  // the new image boots pending verify: no second urgent install while it proves itself
  OtaNowContext c = nowCtx();
  c.currentVersion = "0.4.0-beta.3";
  c.pendingVerify = true;
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecideNow(m, c));
  // validated (counter cleared): the flag stays in the manifest but the version is no longer newer
  otaAttemptClear(nvs);
  c.pendingVerify = false;
  TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecideNow(m, c));
  // ... and stays that way on every later 5-minute check (a flag left on never reinstalls)
  for (int check = 0; check < 100; check++) TEST_ASSERT_EQUAL(OtaVerdict::UpToDate, otaDecideNow(m, c));
  // a newer flagged version starts again at 0
  c.failedAttempts = otaAttemptCount(nvs, "0.4.0-beta.4");
  TEST_ASSERT_EQUAL(OtaVerdict::Update, otaDecideNow(urgent("0.4.0-beta.4"), c));
}

static void test_ota_now_check_interval() {
  TEST_ASSERT_EQUAL_UINT32(5UL * 60 * 1000, otaNowCheckDelayMs(0));
  TEST_ASSERT_EQUAL_UINT32(5UL * 60 * 1000 + 60000, otaNowCheckDelayMs(60000));
  for (uint32_t r : {1u, 12345u, 60001u, 0xFFFFFFFFu}) {
    const uint32_t d = otaNowCheckDelayMs(r);
    TEST_ASSERT_TRUE(d >= OTA_NOW_INTERVAL_MS && d <= OTA_NOW_INTERVAL_MS + OTA_NOW_JITTER_MAX_MS);
  }
}

static void test_poll_backoff_cap_when_pending_verify() {
  // normal: 10, 20, 40, then 60 (capped)
  TEST_ASSERT_EQUAL_UINT32(10, pollBackoffSeconds(1, false));
  TEST_ASSERT_EQUAL_UINT32(20, pollBackoffSeconds(2, false));
  TEST_ASSERT_EQUAL_UINT32(60, pollBackoffSeconds(4, false));
  TEST_ASSERT_EQUAL_UINT32(60, pollBackoffSeconds(6, false));
  TEST_ASSERT_EQUAL_UINT32(60, pollBackoffSeconds(50, false));
  // pending verify: never above 60 s, small values unchanged
  TEST_ASSERT_EQUAL_UINT32(10, pollBackoffSeconds(1, true));
  TEST_ASSERT_EQUAL_UINT32(40, pollBackoffSeconds(3, true));
  TEST_ASSERT_EQUAL_UINT32(60, pollBackoffSeconds(4, true));
  TEST_ASSERT_EQUAL_UINT32(60, pollBackoffSeconds(6, true));
  TEST_ASSERT_EQUAL_UINT32(60, pollBackoffSeconds(50, true));
  TEST_ASSERT_EQUAL_UINT32(10, pollBackoffSeconds(0, true));   // defensive: fails < 1
}

static int64_t et(int y, int mo, int d, int h, int mi = 0, int s = 0) { return localToEpoch(y, mo, d, h, mi, s); }

static void test_ota_schedule() {
  TEST_ASSERT_EQUAL(20261204, otaNightKey(et(2026, 12, 4, 3, 10)));
  TEST_ASSERT_EQUAL(20261204, otaNightKey(et(2026, 12, 4, 23, 59)));
  TEST_ASSERT_EQUAL(20261205, otaNightKey(et(2026, 12, 5, 0, 1)));

  // jitter picks 0..45 min
  TEST_ASSERT_EQUAL(0, otaPickJitter(0));
  TEST_ASSERT_EQUAL(OTA_JITTER_MAX_S, otaPickJitter(OTA_JITTER_MAX_S));
  TEST_ASSERT_EQUAL(0, otaPickJitter(OTA_JITTER_MAX_S + 1));
  for (uint32_t r = 0; r < 100000; r += 977) {
    TEST_ASSERT_TRUE(otaPickJitter(r) >= 0 && otaPickJitter(r) <= OTA_JITTER_MAX_S);
    TEST_ASSERT_TRUE(otaPickJitter(r * 40503u + 7u) <= OTA_JITTER_MAX_S);
  }
  TEST_ASSERT_TRUE(otaPickJitter(0xFFFFFFFFu) <= OTA_JITTER_MAX_S);

  const int jit = 20 * 60;   // 03:20
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 2, 59, 59), 0, 0));          // before 03:00
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 12, 4, 3, 0, 0), 0, 0));             // 03:00 sharp, no jitter
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 3, 19, 59), jit, 0));        // before 03:00 + jitter
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 12, 4, 3, 20, 0), jit, 0));
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 12, 4, 3, 45, 0), OTA_JITTER_MAX_S, 0));   // latest jitter
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 3, 44, 59), OTA_JITTER_MAX_S, 0));
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 12, 4, 4, 29, 59), jit, 0));         // a late (offline) board still checks
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 4, 30, 0), jit, 0));         // 04:30: give up until the next night
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 6, 59, 59), jit, 0));
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 15, 0, 0), jit, 0));
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 23, 30, 0), 0, 0));
  // once per night
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 3, 30, 0), jit, 20261204));
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 12, 5, 3, 30, 0), jit, 20261204));   // next night is due again
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 12, 4, 3, 30, 0), jit, 20261203));
  // unknown clock
  TEST_ASSERT_FALSE(otaCheckDue(0, 0, 0));
  // Eastern time, not UTC: 03:30 EST is 08:30 UTC; 03:30 EDT is 07:30 UTC
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 7, 15, 3, 30), jit, 0));
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 7, 15, 2, 30), jit, 0));
  // DST change nights: spring forward (2026-03-08, 02:00 -> 03:00) and fall back (2026-11-01)
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 3, 8, 3, 30), jit, 0));
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 11, 1, 3, 30), jit, 0));
  TEST_ASSERT_EQUAL(20261101, otaNightKey(et(2026, 11, 1, 3, 30)));
}

// Walks a whole night minute by minute: exactly one check fires, however the jitter falls.
static void test_ota_schedule_fires_once_per_night() {
  for (int jit : {0, 1, 1234, OTA_JITTER_MAX_S}) {
    int lastDone = 0, fired = 0;
    const int64_t start = et(2026, 12, 4, 0, 0);
    for (int64_t t = start; t < start + 86400; t += 60) {
      if (otaCheckDue(t, jit, lastDone)) {
        fired++;
        lastDone = otaNightKey(t);
      }
    }
    TEST_ASSERT_EQUAL(1, fired);
    // the next night fires again
    TEST_ASSERT_TRUE(otaCheckDue(et(2026, 12, 5, 4, 29, 0), jit, lastDone));
  }
}

// Failed checks (network down / last /bills poll failed) retry every 10 min until 04:30 ET, then stop for the night.
static void test_ota_nightly_retry_until_0430() {
  const int jit = 10 * 60;   // 03:10
  int64_t lastFail = 0;
  int attempts = 0;
  int64_t lastAttemptAt = 0;
  const int64_t start = et(2026, 12, 4, 0, 0);
  for (int64_t t = start; t < start + 86400; t += 30) {   // every check fails
    if (otaCheckDue(t, jit, 0, lastFail)) {
      if (lastAttemptAt) TEST_ASSERT_TRUE(t - lastAttemptAt >= 600);
      lastAttemptAt = t;
      lastFail = t;
      attempts++;
      TEST_ASSERT_TRUE(t >= et(2026, 12, 4, 3, 10) && t < et(2026, 12, 4, 4, 30));
    }
  }
  // 03:10, 03:20, ... 04:20 = 8 tries; nothing at or after 04:30
  TEST_ASSERT_EQUAL(8, attempts);
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 4, 30, 0), jit, 0, lastFail));
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 9, 0, 0), jit, 0, lastFail));
  // next night starts fresh even though the last failure is from yesterday
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 12, 5, 3, 10, 0), jit, 0, lastFail));
  // not due again 9 min after a failure, due after 10
  TEST_ASSERT_FALSE(otaCheckDue(et(2026, 12, 4, 3, 29, 59), jit, 0, et(2026, 12, 4, 3, 20, 1)));
  TEST_ASSERT_TRUE(otaCheckDue(et(2026, 12, 4, 3, 30, 1), jit, 0, et(2026, 12, 4, 3, 20, 1)));
  // success on the 3rd try: the night is done, no more attempts
  int tries = 0, lastDone = 0;
  lastFail = 0;
  for (int64_t t = start; t < start + 86400; t += 30) {
    if (otaCheckDue(t, jit, lastDone, lastFail)) {
      tries++;
      if (tries < 3) lastFail = t;
      else lastDone = otaNightKey(t);
    }
  }
  TEST_ASSERT_EQUAL(3, tries);
}

static void test_rollback_gate() {
  RollbackGate g;
  TEST_ASSERT_EQUAL_UINT32(20UL * 60 * 1000, OTA_VALIDATE_TIMEOUT_MS);   // validation window: 20 minutes
  // not a pending image (USB flash / already valid): nothing ever happens
  g.begin(0, false, false);
  g.screenPresented();
  g.goodPoll();
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(10));
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(OTA_VALIDATE_TIMEOUT_MS + 1));

  // pending: needs BOTH a screen and a good poll
  g.begin(1000, true, false);
  TEST_ASSERT_TRUE(g.pending());
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(1000));
  g.screenPresented();
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(5000));
  g.goodPoll();
  TEST_ASSERT_EQUAL(RollbackGate::Action::Validate, g.update(6000));
  TEST_ASSERT_FALSE(g.pending());
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(6001));   // once only
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(1000 + OTA_VALIDATE_TIMEOUT_MS + 5));

  // poll but no screen -> reverts at the timeout
  g.begin(1000, true, false);
  g.goodPoll();
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(1000 + OTA_VALIDATE_TIMEOUT_MS - 1));
  TEST_ASSERT_EQUAL(RollbackGate::Action::Revert, g.update(1000 + OTA_VALIDATE_TIMEOUT_MS));
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(1000 + OTA_VALIDATE_TIMEOUT_MS + 1));

  // screen but no poll -> reverts
  g.begin(0, true, false);
  g.screenPresented();
  TEST_ASSERT_EQUAL(RollbackGate::Action::Revert, g.update(OTA_VALIDATE_TIMEOUT_MS));

  // validated just before the deadline is still valid
  g.begin(0, true, false);
  g.screenPresented();
  g.goodPoll();
  TEST_ASSERT_EQUAL(RollbackGate::Action::Validate, g.update(OTA_VALIDATE_TIMEOUT_MS - 1));

  // BB_FAIL_VALIDATION: everything is satisfied but it never validates; the timeout reverts it
  g.begin(0, true, true);
  g.screenPresented();
  g.goodPoll();
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(1000));
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(OTA_VALIDATE_TIMEOUT_MS - 1));
  TEST_ASSERT_EQUAL(RollbackGate::Action::Revert, g.update(OTA_VALIDATE_TIMEOUT_MS));

  // millis() wrap-around
  g.begin(0xFFFFFF00u, true, false);
  TEST_ASSERT_EQUAL(RollbackGate::Action::Wait, g.update(100));
  TEST_ASSERT_EQUAL(RollbackGate::Action::Revert, g.update(0xFFFFFF00u + OTA_VALIDATE_TIMEOUT_MS));
}



// ------------------------------------------------------------------ Phase 6: hardening
static void test_safe_mode_screen() {
  Frame f;
  screenSafeMode(f);
  assertFrameEquals(EXPECTED_safe_mode, f, "safe_mode");
  renderScreen(f, ScreenKind::SafeMode, BillsState(), SelectInput());
  assertFrameEquals(EXPECTED_safe_mode, f, "safe_mode (selector)");
}

static void test_safe_mode_screen_priority() {
  const BillsState live = parseCase("live-bills-ball");
  SelectInput in;
  in.safeMode = true;
  TEST_ASSERT_EQUAL(ScreenKind::SafeMode, chooseScreen(live, in));
  TEST_ASSERT_EQUAL(ScreenKind::SafeMode, chooseScreen(BillsState(), in));   // even before the first poll
  in.offlineLong = true;
  TEST_ASSERT_EQUAL(ScreenKind::SafeMode, chooseScreen(live, in));
  in.portalOpen = true;   // WiFi setup still wins: with no WiFi the board could never recover
  TEST_ASSERT_EQUAL(ScreenKind::WifiSetup, chooseScreen(live, in));
  TEST_ASSERT_EQUAL_STRING("safe_mode", screenName(ScreenKind::SafeMode));
}

static int litInRect(const Frame &f, int x0, int y0, int x1, int y1) {
  int n = 0;
  for (int y = y0; y <= y1; y++)
    for (int x = x0; x <= x1; x++)
      if (f.get(x, y) != 0) n++;
  return n;
}

static void test_live_stale_blanks_clock() {
  BillsState s = mockState();   // q Q3, clock 8:42, dd "2ND & 7"
  SelectInput in;
  in.liveStale = true;
  for (uint32_t ph : {0u, 1000u, 4500u, 5900u}) {   // never alternates back to the clock line
    in.phaseMs = ph;
    in.downPhase = ph >= LIVE_CLOCK_MS;
    TEST_ASSERT_EQUAL(ScreenKind::LiveStale, chooseScreen(s, in));
  }
  Frame f, down;
  renderScreen(f, ScreenKind::LiveStale, s, in);
  screenLive(down, s, true);
  TEST_ASSERT_EQUAL_MEMORY(down.rgb, f.rgb, sizeof f.rgb);   // exactly the live_down screen
  assertFrameEquals(EXPECTED_live_down, f, "live stale = live_down");

  // No down line (kickoff, between plays): the clock is simply gone, the quarter stays.
  s.dd[0] = 0;
  renderScreen(f, ScreenKind::LiveStale, s, in);
  Frame clock;
  screenLive(clock, s, false);
  TEST_ASSERT_TRUE(litInRect(clock, 28, 24, 62, 31) > 0);   // the normal screen draws the clock here
  TEST_ASSERT_EQUAL(0, litInRect(f, 20, 24, 63, 31));
  TEST_ASSERT_TRUE(litInRect(f, 0, 24, 19, 31) > 0);        // "3RD" still there
  TEST_ASSERT_EQUAL_MEMORY(clock.rgb, f.rgb, 24 * FRAME_W * 3);   // everything above the status line is unchanged

  // Not stale: normal alternation. Halftime and non-live states ignore the flag. Offline (>2 min) still wins.
  in.liveStale = false;
  in.downPhase = false;
  TEST_ASSERT_EQUAL(ScreenKind::Live, chooseScreen(mockState(), in));
  in.liveStale = true;
  BillsState half = mockState();
  strcpy(half.q, "HALF");
  TEST_ASSERT_EQUAL(ScreenKind::Halftime, chooseScreen(half, in));
  BillsState post = parseCase("final-win");
  TEST_ASSERT_EQUAL(ScreenKind::FinalWin, chooseScreen(post, in));
  in.offlineLong = true;
  TEST_ASSERT_EQUAL(ScreenKind::NoWifi, chooseScreen(mockState(), in));
  // Red zone while stale: no RED ZONE bar flashing, no clock.
  BillsState rz = mockState();
  rz.redzone = true;
  in.offlineLong = false;
  in.phaseMs = 100;
  TEST_ASSERT_EQUAL(ScreenKind::LiveStale, chooseScreen(rz, in));
}

static void test_event_skip_marks_handled_without_playing() {
  FakeStore mem;
  EventQueue p(&mem);
  p.begin(THREE);
  BillsState s = mockState();
  strcpy(s.eventId, "evt-1");
  strcpy(s.eventType, "TD");
  p.skipAll(billsBoard(s), false);
  TEST_ASSERT_FALSE(p.active());
  TEST_ASSERT_EQUAL_STRING("evt-1", p.lastPlayedId(Team::Bills));
  TEST_ASSERT_EQUAL(1, mem.saves);
  TEST_ASSERT_TRUE(feedBills(p, s, 1000, false) == EventDecision::Ignored);   // later: not replayed
  p.skipAll(billsBoard(s), false);
  TEST_ASSERT_EQUAL(1, mem.saves);   // same id: no extra flash write
  strcpy(s.eventId, "evt-2");        // a new event after safe mode still plays
  TEST_ASSERT_TRUE(feedBills(p, s, 2000, false) == EventDecision::Started);
  strcpy(s.eventId, "evt-3");
  TEST_ASSERT_TRUE(feedBills(p, evState("evt-q", "FG"), 2100, false) == EventDecision::Queued);
  p.skipAll(billsBoard(s), false);   // skip also drops a running animation and the queue
  TEST_ASSERT_FALSE(p.active());
  TEST_ASSERT_EQUAL(0, p.queuedCount());
  TEST_ASSERT_EQUAL_STRING("evt-3", p.lastPlayedId(Team::Bills));
  BillsState none = mockState();     // no event: nothing happens
  p.skipAll(billsBoard(none), false);
  TEST_ASSERT_EQUAL_STRING("evt-3", p.lastPlayedId(Team::Bills));
  // Every team is recorded; a mock is recorded in memory only.
  HockeyState r = hkNoEv("ht");
  p.skipAll(board3(none, hkEv("S9", "GOAL"), r), false);
  TEST_ASSERT_EQUAL_STRING("S9", mem.id[Team::Sabres]);
  const int saves = mem.saves;
  p.skipAll(board3(evState("MOCK", "TD"), hkEv("MS9", "GOAL"), r), true);
  TEST_ASSERT_EQUAL(saves, mem.saves);
  TEST_ASSERT_TRUE(p.onBoard(board3(evState("MOCK", "TD"), hkEv("MS9", "GOAL"), r), M_BILLS, 5000, true) ==
                   EventDecision::Ignored);   // the mock ids were recorded
}

// ---- night dimming

static void test_light_color_header_bars() {
  TEST_ASSERT_TRUE(isLightColor(0x99D9D9));
  TEST_ASSERT_FALSE(isLightColor(0x00205B));
  TEST_ASSERT_TRUE(isLightColor(0xFFB81C));
  Frame f;
  f.clear();
  hkHeader(f, Team::Sabres, "SEA", 0x99D9D9, HEADER_DIM);
  TEST_ASSERT_EQUAL_HEX32(dimColor(0x99D9D9, 0.175), f.get(33, 0));
  f.clear();
  hkHeader(f, Team::Sabres, "VAN", 0x00205B, HEADER_DIM);
  TEST_ASSERT_EQUAL_HEX32(dimColor(0x00205B, 0.35), f.get(33, 0));
  f.clear();
  hkHeader(f, Team::Sabres, "SEA", 0x99D9D9, 0.105);
  TEST_ASSERT_EQUAL_HEX32(dimColor(0x99D9D9, 0.0525), f.get(33, 0));
  f.clear();   // Bills win final: light test on the raw colour, then pre-dim by WIN_OPP_DIM
  drawHeader(f, "SEA", 0, 0, 0x99D9D9, WIN_OPP_DIM);
  TEST_ASSERT_EQUAL_HEX32(dimColor(dimColor(0x99D9D9, WIN_OPP_DIM), 0.175), f.get(33, 0));
}

static void test_brightness_constants() {
  TEST_ASSERT_EQUAL_UINT8(90, BRIGHTNESS_CAP);
  TEST_ASSERT_EQUAL_UINT8(81, BRIGHTNESS_DAY);   // owner decision: day 81 (10% below the cap), night 30
  TEST_ASSERT_EQUAL_UINT8(30, BRIGHTNESS_NIGHT);
  TEST_ASSERT_TRUE(BRIGHTNESS_NIGHT <= BRIGHTNESS_DAY && BRIGHTNESS_DAY <= BRIGHTNESS_CAP);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 11.8f, BRIGHTNESS_NIGHT * 100.0f / 255.0f);   // about 11.8%
}

static void test_brightness_day_night_boundaries() {
  for (int mo : {12, 7}) {   // EST and EDT: local wall clock either way
    const int y = 2026;
    TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_DAY, brightnessForEpoch(et(y, mo, 15, 21, 59), false));
    TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_NIGHT, brightnessForEpoch(et(y, mo, 15, 22, 0), false));
    TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_NIGHT, brightnessForEpoch(et(y, mo, 15, 23, 59), false));
    TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_NIGHT, brightnessForEpoch(et(y, mo, 16, 0, 0), false));
    TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_NIGHT, brightnessForEpoch(et(y, mo, 16, 6, 59), false));
    TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_DAY, brightnessForEpoch(et(y, mo, 16, 7, 0), false));
    TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_DAY, brightnessForEpoch(et(y, mo, 16, 12, 0), false));
  }
  // UTC midnight is 19:00/20:00 Eastern: still day (the zone, not UTC, decides)
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_DAY, brightnessForEpoch(1796601600, false));   // 2026-12-07 00:00 UTC
  // clock not known yet: day
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_DAY, brightnessForEpoch(0, false));
}

static void test_brightness_live_game_exception() {
  // an early live game = day brightness even in the middle of the night (Sunday Night Football, overtime)
  for (int h : {22, 23, 0, 3, 6})
    TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_DAY, brightnessForEpoch(et(2026, 12, 14, h, 30), true));
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_NIGHT, brightnessForEpoch(et(2026, 12, 14, 23, 30), false));   // game over
}

static void test_brightness_never_above_cap() {
  for (bool st : {false, true})
    for (int h = 0; h < 24; h++)
      for (int m : {0, 30, 59}) {
        const uint8_t b = brightnessForEpoch(et(2026, 11, 1, h, m), st);   // includes the DST change day
        TEST_ASSERT_TRUE(b <= BRIGHTNESS_CAP);
        TEST_ASSERT_TRUE(b >= BRIGHTNESS_NIGHT);
      }
}

static void test_brightness_fader() {
  BrightnessFader f;
  f.begin(BRIGHTNESS_DAY);
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_DAY, f.update(BRIGHTNESS_DAY, 1000));   // steady: no change
  TEST_ASSERT_FALSE(f.fading());
  // day -> night over BRIGHTNESS_FADE_MS, monotonic, never outside [night, day]
  uint8_t prev = f.update(BRIGHTNESS_NIGHT, 5000);   // fade starts now
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_DAY, prev);
  TEST_ASSERT_TRUE(f.fading());
  for (uint32_t t = 5000; t <= 5000 + BRIGHTNESS_FADE_MS; t += 50) {
    const uint8_t v = f.update(BRIGHTNESS_NIGHT, t);
    TEST_ASSERT_TRUE(v <= prev);
    TEST_ASSERT_TRUE(v >= BRIGHTNESS_NIGHT && v <= BRIGHTNESS_DAY);
    prev = v;
  }
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_NIGHT, prev);
  // halfway point is about halfway
  f.jumpTo(BRIGHTNESS_DAY);
  f.update(BRIGHTNESS_NIGHT, 100000);
  const int mid = f.update(BRIGHTNESS_NIGHT, 100000 + BRIGHTNESS_FADE_MS / 2);
  TEST_ASSERT_INT_WITHIN(2, (BRIGHTNESS_DAY + BRIGHTNESS_NIGHT) / 2, mid);
  // retarget mid-fade (a game starts at 22:30): fade up from the current value, not from the old start
  const uint8_t at = f.update(BRIGHTNESS_DAY, 100000 + BRIGHTNESS_FADE_MS / 2 + 10);
  TEST_ASSERT_TRUE(at >= BRIGHTNESS_NIGHT && at <= mid + 1);
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_DAY, f.update(BRIGHTNESS_DAY, 100000 + BRIGHTNESS_FADE_MS * 3));
  // a target above the cap is clamped
  f.update(255, 200000);
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_CAP, f.update(255, 200000 + 10 * BRIGHTNESS_FADE_MS));
  // millis() wrap-around
  f.jumpTo(BRIGHTNESS_DAY);
  f.update(BRIGHTNESS_NIGHT, 0xFFFFFF00u);
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_NIGHT, f.update(BRIGHTNESS_NIGHT, 0xFFFFFF00u + BRIGHTNESS_FADE_MS));
}

// ---- crash fallback
static const uint32_t FW_A = 0xAAAA0001;

// One boot: the previous boot ran `ranS` seconds (ticked once a second, last tick at ranS), then `reason`.
static CrashBootResult bootAfter(CrashRecord &r, uint32_t ranS, ResetReason reason, uint32_t fw = FW_A) {
  crashGuardTick(r, ranS);
  return crashGuardBoot(r, reason, fw);
}
static CrashRecord freshRecord() {
  CrashRecord r;
  memset(&r, 0xA5, sizeof r);   // RTC_NOINIT contents are garbage after a power loss
  crashGuardBoot(r, ResetReason::PowerOn, FW_A);
  return r;
}

static void test_crash_reason_classes() {
  for (ResetReason r : {ResetReason::Panic, ResetReason::IntWdt, ResetReason::TaskWdt, ResetReason::Wdt, ResetReason::Brownout})
    TEST_ASSERT_TRUE(resetIsAbnormal(r));
  for (ResetReason r : {ResetReason::PowerOn, ResetReason::External, ResetReason::Software, ResetReason::DeepSleep,
                        ResetReason::Unknown, ResetReason::Other})
    TEST_ASSERT_FALSE(resetIsAbnormal(r));
  TEST_ASSERT_TRUE(resetClearsHistory(ResetReason::PowerOn));
  TEST_ASSERT_TRUE(resetClearsHistory(ResetReason::External));
  TEST_ASSERT_FALSE(resetClearsHistory(ResetReason::Software));
  TEST_ASSERT_FALSE(resetClearsHistory(ResetReason::Panic));
  TEST_ASSERT_EQUAL_STRING("TASK_WDT", resetReasonName(ResetReason::TaskWdt));
  TEST_ASSERT_EQUAL_STRING("BROWNOUT", resetReasonName(ResetReason::Brownout));
}

static void test_crash_power_on_starts_clean() {
  CrashRecord r;
  memset(&r, 0xFF, sizeof r);   // garbage
  CrashBootResult b = crashGuardBoot(r, ResetReason::PowerOn, FW_A);
  TEST_ASSERT_TRUE(b.recordReset);
  TEST_ASSERT_FALSE(b.safe);
  TEST_ASSERT_FALSE(b.abnormal);
  TEST_ASSERT_TRUE(crashRecordValid(r));
  // garbage record after a panic (RTC memory lost): start over but still count this crash
  memset(&r, 0x5A, sizeof r);
  b = crashGuardBoot(r, ResetReason::Panic, FW_A);
  TEST_ASSERT_TRUE(b.recordReset);
  TEST_ASSERT_TRUE(b.abnormal);
  TEST_ASSERT_EQUAL(1, b.recentCrashes);
  TEST_ASSERT_FALSE(b.safe);
}

static void test_crash_three_in_ten_minutes_enters_safe_mode() {
  CrashRecord r = freshRecord();
  CrashBootResult b = bootAfter(r, 120, ResetReason::Panic);
  TEST_ASSERT_EQUAL(1, b.recentCrashes);
  TEST_ASSERT_FALSE(b.safe);
  b = bootAfter(r, 90, ResetReason::TaskWdt);
  TEST_ASSERT_EQUAL(2, b.recentCrashes);
  TEST_ASSERT_FALSE(b.safe);
  b = bootAfter(r, 60, ResetReason::Brownout);
  TEST_ASSERT_EQUAL(3, b.recentCrashes);
  TEST_ASSERT_TRUE(b.safe);
  TEST_ASSERT_TRUE(b.enteredNow);
  TEST_ASSERT_TRUE(b.brownout);
  TEST_ASSERT_EQUAL_UINT32(1, r.safeEntries);
  TEST_ASSERT_EQUAL_UINT32(3, r.abnormalTotal);
  // a normal (software) reboot in safe mode stays in safe mode; entering is not repeated
  b = bootAfter(r, 30, ResetReason::Software);
  TEST_ASSERT_TRUE(b.safe);
  TEST_ASSERT_FALSE(b.enteredNow);
  TEST_ASSERT_EQUAL_UINT32(1, r.safeEntries);
}

static void test_crash_spread_out_does_not_enter_safe_mode() {
  CrashRecord r = freshRecord();
  CrashBootResult b;
  for (int i = 0; i < 6; i++) {   // one crash every 400 s: never 3 inside 600 s
    b = bootAfter(r, 400, ResetReason::Panic);
    TEST_ASSERT_FALSE(b.safe);
    TEST_ASSERT_TRUE(b.recentCrashes <= 2);
  }
  TEST_ASSERT_EQUAL_UINT32(6, r.abnormalTotal);
  // exactly on the window edge counts, one second later does not
  r = freshRecord();
  bootAfter(r, 0, ResetReason::Panic);                 // t = 0
  bootAfter(r, 300, ResetReason::Panic);               // t = 300
  b = bootAfter(r, CRASH_WINDOW_S - 300, ResetReason::Panic);   // t = 600
  TEST_ASSERT_TRUE(b.safe);
  r = freshRecord();
  bootAfter(r, 0, ResetReason::Panic);
  bootAfter(r, 300, ResetReason::Panic);
  b = bootAfter(r, CRASH_WINDOW_S - 300 + 1, ResetReason::Panic);   // t = 601
  TEST_ASSERT_FALSE(b.safe);
}

static void test_crash_software_resets_do_not_count() {
  CrashRecord r = freshRecord();
  for (int i = 0; i < 10; i++) {   // OTA reboots, WiFi-setup restarts, rollbacks: normal
    const CrashBootResult b = bootAfter(r, 20, ResetReason::Software);
    TEST_ASSERT_FALSE(b.safe);
    TEST_ASSERT_EQUAL(0, b.recentCrashes);
  }
  // history survives a software reset in between
  bootAfter(r, 20, ResetReason::Panic);
  bootAfter(r, 20, ResetReason::Software);
  const CrashBootResult b = bootAfter(r, 20, ResetReason::Panic);
  TEST_ASSERT_EQUAL(2, b.recentCrashes);
}

static void test_crash_power_cycle_and_reset_button_clear() {
  CrashRecord r = freshRecord();
  bootAfter(r, 10, ResetReason::Panic);
  bootAfter(r, 10, ResetReason::Panic);
  CrashBootResult b = bootAfter(r, 10, ResetReason::Panic);
  TEST_ASSERT_TRUE(b.safe);
  b = bootAfter(r, 10, ResetReason::PowerOn);   // unplugged and plugged in again
  TEST_ASSERT_FALSE(b.safe);
  TEST_ASSERT_TRUE(b.recordReset);
  TEST_ASSERT_EQUAL_UINT32(0, r.abnormalTotal);
  bootAfter(r, 10, ResetReason::Panic);
  bootAfter(r, 10, ResetReason::Panic);
  b = bootAfter(r, 10, ResetReason::Panic);
  TEST_ASSERT_TRUE(b.safe);
  b = bootAfter(r, 10, ResetReason::External);   // RESET button or a USB flash
  TEST_ASSERT_FALSE(b.safe);
}

static void test_crash_new_firmware_and_corruption_start_over() {
  CrashRecord r = freshRecord();
  bootAfter(r, 10, ResetReason::Panic);
  bootAfter(r, 10, ResetReason::Panic);
  CrashBootResult b = bootAfter(r, 10, ResetReason::Panic);
  TEST_ASSERT_TRUE(b.safe);
  b = bootAfter(r, 10, ResetReason::Software, 0xBBBB0002);   // OTA delivered a different version
  TEST_ASSERT_TRUE(b.recordReset);
  TEST_ASSERT_FALSE(b.safe);
  // corrupted record (checksum): start over
  r = freshRecord();
  bootAfter(r, 10, ResetReason::Panic);
  crashGuardTick(r, 20);
  r.crashS[0] ^= 1;
  TEST_ASSERT_FALSE(crashRecordValid(r));
  b = crashGuardBoot(r, ResetReason::Panic, FW_A);
  TEST_ASSERT_TRUE(b.recordReset);
  TEST_ASSERT_EQUAL(1, b.recentCrashes);
  TEST_ASSERT_EQUAL_UINT32(crashFwHash("0.3.0"), crashFwHash("0.3.0"));
  TEST_ASSERT_TRUE(crashFwHash("0.3.0") != crashFwHash("0.3.1"));
}

static void test_crash_safe_mode_ends_after_30_min_without_crash() {
  CrashRecord r = freshRecord();
  bootAfter(r, 10, ResetReason::Panic);
  bootAfter(r, 10, ResetReason::Panic);
  CrashBootResult b = bootAfter(r, 10, ResetReason::Panic);
  TEST_ASSERT_TRUE(b.safe);
  TEST_ASSERT_EQUAL_UINT32(SAFE_EXIT_S, crashSafeRemainingS(r, 0));
  TEST_ASSERT_FALSE(crashGuardTick(r, SAFE_EXIT_S - 1));
  TEST_ASSERT_TRUE(r.safe);
  TEST_ASSERT_EQUAL_UINT32(1, crashSafeRemainingS(r, SAFE_EXIT_S - 1));
  TEST_ASSERT_TRUE(crashGuardTick(r, SAFE_EXIT_S));   // exactly 30 min: leaves, reported once
  TEST_ASSERT_FALSE(r.safe);
  TEST_ASSERT_EQUAL_UINT32(0, crashSafeRemainingS(r, SAFE_EXIT_S));
  TEST_ASSERT_FALSE(crashGuardTick(r, SAFE_EXIT_S + 1));
  // and the history is gone: it takes 3 fresh crashes to come back
  b = bootAfter(r, SAFE_EXIT_S + 5, ResetReason::Panic);
  TEST_ASSERT_FALSE(b.safe);
  TEST_ASSERT_EQUAL(1, b.recentCrashes);
}

static void test_crash_crash_in_safe_mode_restarts_the_30_minutes() {
  CrashRecord r = freshRecord();
  bootAfter(r, 10, ResetReason::Panic);
  bootAfter(r, 10, ResetReason::Panic);
  bootAfter(r, 10, ResetReason::Panic);
  TEST_ASSERT_TRUE(r.safe);
  // 25 min later it crashes again: the old crashes have left the 10-min window, but safe mode stays
  CrashBootResult b = bootAfter(r, 25 * 60, ResetReason::TaskWdt);
  TEST_ASSERT_TRUE(b.safe);
  TEST_ASSERT_FALSE(b.enteredNow);
  TEST_ASSERT_EQUAL_UINT32(SAFE_EXIT_S, crashSafeRemainingS(r, 0));   // the clock restarted at this crash
  TEST_ASSERT_FALSE(crashGuardTick(r, SAFE_EXIT_S - 1));
  TEST_ASSERT_TRUE(crashGuardTick(r, SAFE_EXIT_S));
  // a software reboot after the 30 min has passed (power-fail-free): the boot itself clears safe mode
  r = freshRecord();
  bootAfter(r, 5, ResetReason::Panic);
  bootAfter(r, 5, ResetReason::Panic);
  bootAfter(r, 5, ResetReason::Panic);
  TEST_ASSERT_TRUE(r.safe);
  b = bootAfter(r, SAFE_EXIT_S - 10, ResetReason::Software);   // 29:50 since the last crash: still safe
  TEST_ASSERT_TRUE(b.safe);
  b = bootAfter(r, 20, ResetReason::Software);                 // now past 30 min
  TEST_ASSERT_FALSE(b.safe);
}

static void test_crash_keeps_only_the_newest_crashes() {
  CrashRecord r = freshRecord();
  for (int i = 0; i < 20; i++) bootAfter(r, 1000, ResetReason::Panic);   // far apart: never safe
  TEST_ASSERT_TRUE(r.nCrash <= CRASH_LIMIT);
  TEST_ASSERT_EQUAL_UINT32(20, r.abnormalTotal);
  TEST_ASSERT_FALSE(r.safe);
}

// ---- watchdog supervision of blocked tasks
static void test_block_guard() {
  BlockGuard g;
  TEST_ASSERT_EQUAL(-1, g.overdue(1000000, WDT_BLOCKING_MAX_MS));
  g.enter(0, 1000);
  g.enter(1, 50000);
  TEST_ASSERT_TRUE(g.blocked(0));
  TEST_ASSERT_EQUAL(-1, g.overdue(1000 + WDT_BLOCKING_MAX_MS, WDT_BLOCKING_MAX_MS));       // exactly at the limit: ok
  TEST_ASSERT_EQUAL(0, g.overdue(1001 + WDT_BLOCKING_MAX_MS, WDT_BLOCKING_MAX_MS));
  g.leave(0);
  TEST_ASSERT_FALSE(g.blocked(0));
  TEST_ASSERT_EQUAL(-1, g.overdue(1001 + WDT_BLOCKING_MAX_MS, WDT_BLOCKING_MAX_MS));
  TEST_ASSERT_EQUAL(1, g.overdue(50001 + WDT_BLOCKING_MAX_MS, WDT_BLOCKING_MAX_MS));
  g.enter(2, 0);   // time 0 is stored as 1: still counts as blocked
  TEST_ASSERT_TRUE(g.blocked(2));
  g.enter(9, 5);   // out of range: ignored
  g.leave(-1);
  // wrap-around of millis()
  BlockGuard w;
  w.enter(0, 0xFFFFFFF0u);
  TEST_ASSERT_EQUAL(-1, w.overdue(100, WDT_BLOCKING_MAX_MS));
  TEST_ASSERT_EQUAL(0, w.overdue(WDT_BLOCKING_MAX_MS + 0x20u, WDT_BLOCKING_MAX_MS));
  TEST_ASSERT_TRUE(WDT_BLOCKING_MAX_MS > WDT_TIMEOUT_S * 1000);   // supervision is a longer leash than a plain feed
}

// ---- soak stats
static void test_soak_stats() {
  LoopGapTracker t;
  TEST_ASSERT_EQUAL_UINT32(0, t.maxGapMs());
  t.note(1000);   // first call only starts the clock
  t.note(1020);
  t.note(1050);
  TEST_ASSERT_EQUAL_UINT32(30, t.maxGapMs());
  t.note(1700);
  t.note(1710);
  TEST_ASSERT_EQUAL_UINT32(650, t.maxGapMs());
  LoopGapTracker w;
  w.note(0xFFFFFFF0u);
  w.note(0x10u);   // wrapped: a 32 ms gap, not 4 billion
  TEST_ASSERT_EQUAL_UINT32(32, w.maxGapMs());

  char b[64];
  formatDuration(45, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("45s", b);
  formatDuration(12 * 60 + 7, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("12m07s", b);
  formatDuration(3 * 3600 + 5 * 60, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("3h05m", b);
  formatDuration(86400 + 2 * 3600 + 13 * 60, b, sizeof b);
  TEST_ASSERT_EQUAL_STRING("1d02h13m", b);

  SoakStats s;
  s.uptimeS = 7500;
  s.minFreeHeap = 123456;
  s.maxLoopGapMs = 87;
  s.polls = 400;
  s.pollFails = 3;
  s.longestPollMs = 2100;
  s.resetReason = "TASK_WDT";
  s.safeEntries = 1;
  s.abnormalResets = 4;
  char line[220];
  formatStatsLine(s, line, sizeof line);
  TEST_ASSERT_NOT_NULL(strstr(line, "up=2h05m"));
  TEST_ASSERT_NOT_NULL(strstr(line, "heapMin=123456"));
  TEST_ASSERT_NOT_NULL(strstr(line, "loopMax=87ms"));
  TEST_ASSERT_NOT_NULL(strstr(line, "polls=400 fail=3"));
  TEST_ASSERT_NOT_NULL(strstr(line, "pollMax=2100ms"));
  TEST_ASSERT_NOT_NULL(strstr(line, "rst=TASK_WDT"));
  TEST_ASSERT_NULL(strstr(line, "SAFE-MODE"));
  TEST_ASSERT_NULL(strchr(line, '\n'));   // one line
  s.safeMode = true;
  formatStatsLine(s, line, sizeof line);
  TEST_ASSERT_NOT_NULL(strstr(line, "SAFE-MODE"));
  char sum[600];
  formatStatsSummary(s, sum, sizeof sum);
  TEST_ASSERT_NOT_NULL(strstr(sum, "min free heap     123456 bytes"));
  TEST_ASSERT_NOT_NULL(strstr(sum, "max loop gap      87 ms"));
  TEST_ASSERT_NOT_NULL(strstr(sum, "polls             400 (failed 3)"));
  TEST_ASSERT_NOT_NULL(strstr(sum, "longest poll      2100 ms"));
  TEST_ASSERT_NOT_NULL(strstr(sum, "ACTIVE"));
  int lines = 1;
  for (const char *c = sum; *c; c++) lines += *c == '\n';
  TEST_ASSERT_TRUE(lines <= 12);   // fits one terminal screen
  s.panelRestarts = 288;
  s.panelHealthRestarts = 2;
  s.panelRestartFails = 1;
  s.panelRestartMaxUs = 18340;
  formatStatsLine(s, line, sizeof line);
  TEST_ASSERT_NOT_NULL(strstr(line, "panel=288/2"));
  formatStatsSummary(s, sum, sizeof sum);
  TEST_ASSERT_NOT_NULL(strstr(sum, "panel restarts    288 (health check 2, failed 1; longest dark gap 18340 us)"));
  lines = 1;
  for (const char *c = sum; *c; c++) lines += *c == '\n';
  TEST_ASSERT_TRUE(lines <= 12);
  formatStatsLine(s, line, 20);    // truncation never overflows
  TEST_ASSERT_EQUAL(19, (int)strlen(line));
}


// ------------------------------------------------------------------ Phase 3.2: GET /board
static const char *boardJson(const char *name) {
  for (int i = 0; i < BOARD_CASE_COUNT; i++)
    if (!strcmp(BOARD_CASES[i].name, name)) return BOARD_CASES[i].json;
  TEST_FAIL_MESSAGE(name);
  return nullptr;
}

void test_board_live_fixture_parses() {
  const char *j = boardJson("board-live-20261205");
  BillsState s;
  TEST_ASSERT_TRUE(parseBoard(j, strlen(j), s));
  TEST_ASSERT_TRUE(s.valid);
  TEST_ASSERT_EQUAL((int)GameState::Pre, (int)s.state);
  TEST_ASSERT_EQUAL_STRING("NE", s.oppAbbr);
  TEST_ASSERT_EQUAL_STRING("SUN 12/6", s.nextDay);
  TEST_ASSERT_EQUAL_STRING("4:25 PM", s.nextTime);
  TEST_ASSERT_EQUAL_INT64(1796488916, s.ts);
  TEST_ASSERT_EQUAL(900, s.poll);
}

void test_board_mock_td_live_parses() {
  const char *j = boardJson("board-mock-td-live");
  TEST_ASSERT_EQUAL(1084, (int)strlen(j));
  BillsState s;
  TEST_ASSERT_TRUE(parseBoard(j, strlen(j), s));
  TEST_ASSERT_EQUAL((int)GameState::In, (int)s.state);
  TEST_ASSERT_EQUAL_STRING("401873105640", s.eventId);
  TEST_ASSERT_EQUAL_STRING("TD", s.eventType);
}

void test_board_uses_top_level_poll_and_ts() {
  const char *j =
      R"({"v":1,"ts":1796500000,"poll":10,"bills":{"v":1,"state":"pre","buf":{"score":0,"to":3,"rec":"10-1"},)"
      R"("opp":{"abbr":"NE","name":"PATRIOTS","score":0,"to":3,"bg":"C60C30","fg":"FFFFFF"},"home":false,)"
      R"("q":"","clock":"","poss":null,"dd":"","spot":"","redzone":false,"event":null,)"
      R"("next":{"day":"SUN 12/6","time":"4:25 PM","opp":"AT PATRIOTS","tv":"CBS","kickoff":1796592300},)"
      R"("poll":900,"ts":1796488916}})";
  BillsState s;
  TEST_ASSERT_TRUE(parseBoard(j, strlen(j), s));
  TEST_ASSERT_EQUAL(10, s.poll);
  TEST_ASSERT_EQUAL_INT64(1796500000, s.ts);
  // top-level poll goes through the clamp
  const char *k = R"({"ts":5,"poll":1,"bills":{"state":"none","poll":900,"ts":7}})";
  TEST_ASSERT_TRUE(parseBoard(k, strlen(k), s));
  TEST_ASSERT_EQUAL(3, s.poll);
  TEST_ASSERT_EQUAL_INT64(5, s.ts);
  // no top-level values: the block's stay
  const char *m = R"({"bills":{"state":"none","poll":900,"ts":7,"stale":true}})";
  TEST_ASSERT_TRUE(parseBoard(m, strlen(m), s));
  TEST_ASSERT_EQUAL(900, s.poll);
  TEST_ASSERT_EQUAL_INT64(7, s.ts);
  TEST_ASSERT_TRUE(s.stale);
}

void test_board_without_bills_is_failure() {
  const char *bad[] = {R"({"v":1,"ts":1,"poll":60})", R"({"bills":null})", R"({"bills":[]})",
                       R"({"bills":{"state":"weird"}})", "\"garbage\""};
  for (const char *j : bad) {
    BillsState s;
    s.bufScore = 42;
    strcpy(s.oppAbbr, "ZZ");
    s.ts = 99;
    s.poll = 77;
    s.valid = true;
    TEST_ASSERT_FALSE_MESSAGE(parseBoard(j, strlen(j), s), j);
    TEST_ASSERT_EQUAL(42, s.bufScore);
    TEST_ASSERT_EQUAL_STRING("ZZ", s.oppAbbr);
    TEST_ASSERT_EQUAL_INT64(99, s.ts);
    TEST_ASSERT_EQUAL(77, s.poll);
    TEST_ASSERT_TRUE(s.valid);
  }
}

void test_every_relay_case_as_board() {
  for (int i = 0; i < RELAY_CASE_COUNT; i++) {
    const char *name = RELAY_CASES[i].name;
    BillsState a = parseCase(name);
    static char wrapped[8192];
    snprintf(wrapped, sizeof wrapped, R"({"v":1,"ts":%lld,"poll":%d,"bills":%s})", (long long)a.ts, a.poll,
             RELAY_CASES[i].json);
    BillsState b;
    TEST_ASSERT_TRUE_MESSAGE(parseBoard(wrapped, strlen(wrapped), b), name);
    TEST_ASSERT_EQUAL_MESSAGE((int)a.state, (int)b.state, name);
    TEST_ASSERT_EQUAL_MESSAGE(a.bufScore, b.bufScore, name);
    TEST_ASSERT_EQUAL_MESSAGE(a.oppScore, b.oppScore, name);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.q, b.q, name);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.clock, b.clock, name);
    TEST_ASSERT_EQUAL_MESSAGE((int)a.poss, (int)b.poss, name);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.eventId, b.eventId, name);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.nextDay, b.nextDay, name);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.nextTime, b.nextTime, name);
    TEST_ASSERT_EQUAL_MESSAGE(a.poll, b.poll, name);
    TEST_ASSERT_EQUAL_INT64_MESSAGE(a.ts, b.ts, name);
  }
}

// ------------------------------------------------------------------ Bills next-game card: next.abbr / next.bg
static bool framesEqual(const Frame &a, const Frame &b) { return memcmp(a.rgb, b.rgb, sizeof a.rgb) == 0; }

static void test_parse_next_abbr_bg() {
  BillsState s = parseStr("{\"state\":\"post\",\"opp\":{\"abbr\":\"GB\",\"bg\":\"204E32\"},"
                          "\"next\":{\"day\":\"SAT 12/19\",\"opp\":\"VS BEARS\",\"abbr\":\"CHI\",\"bg\":\"C83803\"}}");
  TEST_ASSERT_EQUAL_STRING("GB", s.oppAbbr);
  TEST_ASSERT_EQUAL_HEX32(0x204E32, s.oppBg);
  TEST_ASSERT_EQUAL_STRING("CHI", s.nextAbbr);
  TEST_ASSERT_EQUAL_HEX32(0xC83803, s.nextBg);

  // Older relay: no next.abbr / next.bg -> empty abbr, default gray bg
  s = parseStr("{\"state\":\"post\",\"opp\":{\"abbr\":\"GB\"},\"next\":{\"day\":\"SAT 12/19\",\"opp\":\"VS BEARS\"}}");
  TEST_ASSERT_EQUAL_STRING("", s.nextAbbr);
  TEST_ASSERT_EQUAL_HEX32(BillsState().nextBg, s.nextBg);
  s = parseStr("{\"state\":\"none\",\"next\":null}");
  TEST_ASSERT_EQUAL_STRING("", s.nextAbbr);

  // Bad bg: abbr kept, gray default
  s = parseStr("{\"state\":\"pre\",\"next\":{\"abbr\":\"CHI\",\"bg\":\"zzz\"}}");
  TEST_ASSERT_EQUAL_STRING("CHI", s.nextAbbr);
  TEST_ASSERT_EQUAL_HEX32(BillsState().nextBg, s.nextBg);
}

static BillsState postWithNext(const char *lastAbbr, uint32_t lastBg, const char *nextAbbr, uint32_t nextBg) {
  BillsState s = idleMock();
  s.state = GameState::Post;
  snprintf(s.oppAbbr, sizeof s.oppAbbr, "%s", lastAbbr);
  s.oppBg = lastBg;
  snprintf(s.nextAbbr, sizeof s.nextAbbr, "%s", nextAbbr);
  s.nextBg = nextBg;
  strcpy(s.nextOpp, "VS BEARS");
  return s;
}

static void test_next_card_uses_next_opponent() {
  BillsState s = postWithNext("GB", 0x204E32, "CHI", 0xC83803);
  Frame want, got;
  want.clear();
  drawNextHeader(want, "CHI", false, 0xC83803);
  got.clear();
  drawNextHeader(got, "GB", false, 0x204E32);
  // header area only (y0-9): the CHI header differs from the GB one
  Frame f;
  screenNextGameStatic(f, s);
  bool match = true, gbMatch = true;
  for (int y = 0; y < 10; y++)
    for (int x = 0; x < FRAME_W; x++) {
      if (f.get(x, y) != want.get(x, y)) match = false;
      if (f.get(x, y) != got.get(x, y)) gbMatch = false;
    }
  TEST_ASSERT_TRUE_MESSAGE(match, "static next card header drawn from CHI / C83803");
  TEST_ASSERT_FALSE(gbMatch);
  TEST_ASSERT_EQUAL_UINT32(oppBarColor(0xC83803, HEADER_DIM), f.get(63, 0));

  screenNextGame(f, s, 6, 3, 20, 0, NextLine::Day);
  match = true;
  for (int y = 0; y < 10; y++)
    for (int x = 0; x < FRAME_W; x++)
      if (f.get(x, y) != want.get(x, y)) match = false;
  TEST_ASSERT_TRUE_MESSAGE(match, "animated next card header drawn from CHI");

  // Game day card: same opponent and bar color, label fitted
  screenGameDay(f, s, 3600);
  TEST_ASSERT_EQUAL_UINT32(oppBarColor(0xC83803, HEADER_DIM), f.get(63, 0));
  BillsState older = s;
  older.nextAbbr[0] = 0;   // no next.abbr: falls back to the (last) opponent
  Frame g;
  screenGameDay(g, older, 3600);
  TEST_ASSERT_EQUAL_UINT32(oppBarColor(0x204E32, HEADER_DIM), g.get(63, 0));
  TEST_ASSERT_FALSE(framesEqual(f, g));
}

// Game week (state pre): next.abbr is the block's own opponent and the schedule gave no color (gray): keep the
// scoreboard's bar color.
static void test_next_card_same_opponent_keeps_scoreboard_color() {
  BillsState s = postWithNext("CHI", 0xC83803, "CHI", 0x969696);
  s.state = GameState::Pre;
  Frame f;
  screenNextGameStatic(f, s);
  TEST_ASSERT_EQUAL_UINT32(oppBarColor(0xC83803, HEADER_DIM), f.get(63, 0));
}

static void test_next_card_falls_back_to_opp_without_next_abbr() {
  BillsState s = postWithNext("GB", 0x204E32, "", 0x969696);
  Frame want, f;
  want.clear();
  drawNextHeader(want, "GB", false, 0x204E32);
  screenNextGameStatic(f, s);
  for (int y = 0; y < 10; y++)
    for (int x = 0; x < FRAME_W; x++) TEST_ASSERT_EQUAL_UINT32(want.get(x, y), f.get(x, y));
  // and the pre-game case (older relay, opp is the next opponent) is unchanged
  BillsState pre = idleMock();
  Frame a, b;
  screenNextGameStatic(a, pre);
  b.clear();
  drawNextHeader(b, pre.oppAbbr, true, pre.oppBg);
  for (int y = 0; y < 10; y++)
    for (int x = 0; x < FRAME_W; x++) TEST_ASSERT_EQUAL_UINT32(b.get(x, y), a.get(x, y));
}

// Next-game header (Bills Board 7e2bebb): "BUF" at x2, AT/VS centered on the bar split, the team centered in x39-63.
// The old rule dropped AT/VS when "VS CHI" was wider than 30 px; every NFL abbreviation now fits (widest WSH, 19 px).
static void test_next_header_centered_vs() {
  BillsState s = idleMock();
  strcpy(s.nextDay, "SAT 12/19");
  Frame f;
  strcpy(s.oppAbbr, "CHI");
  strcpy(s.nextOpp, "VS BEARS");
  screenNextGame(f, s, 4, 3, 0, 0, NextLine::Day);
  assertFrameEquals(EXPECTED_next_game_vs_chi, f, "next_game_vs_chi");
  strcpy(s.oppAbbr, "WSH");
  strcpy(s.nextOpp, "AT COMMANDERS");
  screenNextGame(f, s, 4, 3, 0, 0, NextLine::Day);
  assertFrameEquals(EXPECTED_next_game_at_wsh, f, "next_game_at_wsh");

  // Exact positions: VS (11 px) and AT (12 px) both land at x26 = 32 - (w + 1) / 2; CHI / WSH centered in x39-63.
  const uint32_t bg = 0xC83803;
  struct Case { const char *opp; bool away; } cases[] = {{"CHI", false}, {"WSH", true}};
  for (const Case &c : cases) {
    Frame got, want;
    got.clear();
    drawNextHeader(got, c.opp, c.away, bg);
    want.clear();
    want.rect(0, 0, 31, 9, dimColor(COLOR_BLUE, HEADER_DIM));
    want.rect(32, 0, 63, 9, oppBarColor(bg, HEADER_DIM));
    drawText(want, "BUF", 2, 1, COLOR_WHITE);
    drawText(want, c.away ? "AT" : "VS", 26, 1, COLOR_WHITE);
    drawText(want, c.opp, 39 + (25 - textWidth(c.opp)) / 2, 1, COLOR_WHITE);
    TEST_ASSERT_TRUE_MESSAGE(framesEqual(got, want), c.opp);
  }
  TEST_ASSERT_EQUAL(19, textWidth("WSH"));
  TEST_ASSERT_EQUAL(39 + (25 - textWidth("CHI")) / 2, 39 + (25 - 16) / 2);   // CHI: x43

  const char *abbrs[] = {"ARI", "ATL", "BAL", "CAR", "CHI", "CIN", "CLE", "DAL", "DEN", "DET", "GB", "HOU", "IND",
                         "JAX", "KC", "LV", "LAC", "LAR", "MIA", "MIN", "NE", "NO", "NYG", "NYJ", "PHI", "PIT", "SF",
                         "SEA", "TB", "TEN", "WSH", "BUF"};
  TEST_ASSERT_EQUAL(32, (int)(sizeof abbrs / sizeof abbrs[0]));
  for (const char *a : abbrs) {
    TEST_ASSERT_LESS_OR_EQUAL_MESSAGE(NEXT_OPP_W, textWidth(a), a);
    const int x = NEXT_OPP_X + (NEXT_OPP_W - textWidth(a)) / 2;
    TEST_ASSERT_GREATER_OR_EQUAL_MESSAGE(NEXT_OPP_X, x, a);
    TEST_ASSERT_LESS_OR_EQUAL_MESSAGE(63, x + textWidth(a) - 1, a);   // nothing runs off the last column
    for (int away = 0; away < 2; away++) {
      Frame h;
      h.clear();
      drawNextHeader(h, a, away, bg);
      const uint32_t bar = h.get(63, 0);
      for (int y = 0; y < 10; y++) TEST_ASSERT_EQUAL_HEX32_MESSAGE(bar, h.get(63, y), a);
    }
  }
  // AT/VS clears BUF (last lit column x18, one dark column between) and the team area (from x39).
  for (const char *v : {"AT", "VS"}) {
    const int x = 32 - (textWidth(v) + 1) / 2;
    TEST_ASSERT_GREATER_THAN(2 + textWidth("BUF") + 1, x);
    TEST_ASSERT_LESS_OR_EQUAL(NEXT_OPP_X - 1, x + textWidth(v));
  }
}

// ------------------------------------------------------------------ hockey live screens
static constexpr uint32_t HK_SEA = 0x99D9D9;   // hockey.py SEA
static constexpr uint32_t HK_HFD = 0x1E5AC8;   // hockey.py HFD (30,90,200)

static HockeyState hkState(int us, int opp, const char *abbr, uint32_t bg, const char *per, const char *clock) {
  HockeyState s;
  s.valid = true;
  s.state = GameState::In;
  s.detail = true;
  s.usScore = us;
  s.oppScore = opp;
  snprintf(s.oppAbbr, sizeof s.oppAbbr, "%s", abbr);
  s.oppBg = bg;
  snprintf(s.per, sizeof s.per, "%s", per);
  snprintf(s.clock, sizeof s.clock, "%s", clock);
  return s;
}

static void test_hk_live_sabres() {
  static Frame f;
  HockeyState s = hkState(3, 2, "SEA", HK_SEA, "2ND", "8:42");
  hkLive(f, Team::Sabres, s, HkLine::Clock, "", 0);
  assertFrameEquals(EXPECTED_hk_live_sabres, f, "hk_live_sabres");
}

static bool anyLit(const Frame &f, int x0, int y0, int x1, int y1);

static HockeyState amerksSog(int us, int opp, const char *per, int sogUs, int sogOpp) {
  HockeyState s = hkState(us, opp, "HFD", HK_HFD, per, "14:07");
  s.sogKnown = true;
  s.sogUs = sogUs;
  s.sogOpp = sogOpp;
  return s;
}

// Amerks live (SPEC 5.2): the period between the scores (x32, y13-20), the shots on the bottom row as the SOG line.
static void test_hk_live_amerks() {
  static Frame f;
  HockeyState s = amerksSog(2, 1, "3RD", 24, 17);
  hkLive(f, Team::Amerks, s, HkLine::Clock, "", 0);
  assertFrameEquals(EXPECTED_hk_live_amerks, f, "hk_live_amerks");
  hkLive(f, Team::Amerks, s, HkLine::Sog, "", 0);   // the explicit SOG line is the same screen
  assertFrameEquals(EXPECTED_hk_live_amerks, f, "hk_live_amerks via Sog");
}

static void test_hk_live_amerks_worst() {
  static Frame f;
  HockeyState s = amerksSog(2, 1, "2ND", 38, 41);
  hkLive(f, Team::Amerks, s, HkLine::Clock, "", 0);
  assertFrameEquals(EXPECTED_hk_live_amerks_worst, f, "hk_live_amerks_worst");
}

// A two-digit score would come within 1 px of the period: the period goes back to the bottom row at x1, no shots.
static void test_hk_live_amerks_2digit() {
  static Frame f;
  HockeyState s = amerksSog(10, 2, "3RD", 24, 17);
  hkLive(f, Team::Amerks, s, HkLine::Clock, "", 0);
  assertFrameEquals(EXPECTED_hk_live_amerks_2digit, f, "hk_live_amerks_2digit");
  s.usScore = 2;
  s.oppScore = 10;   // the right score collides too
  hkLive(f, Team::Amerks, s, HkLine::Clock, "", 0);
  TEST_ASSERT_TRUE(anyLit(f, 1, 24, 20, 31));
  TEST_ASSERT_FALSE(anyLit(f, 21, 24, 63, 31));
  TEST_ASSERT_FALSE(anyLit(f, 25, 13, 38, 20));
  // OT is narrower (12 px): 10 still keeps 2 blank columns to it, so it stays between the scores.
  s = amerksSog(10, 2, "OT", 24, 17);
  hkLive(f, Team::Amerks, s, HkLine::Clock, "", 0);
  TEST_ASSERT_TRUE(anyLit(f, 26, 13, 37, 20));
  TEST_ASSERT_TRUE(anyLit(f, 13, 24, 19, 31));
}

// Shots unknown: the period stays between the scores and the bottom row is blank (never 0 SOG 0).
static void test_hk_live_amerks_unknown_shots() {
  static Frame f;
  HockeyState s = hkState(2, 1, "HFD", HK_HFD, "3RD", "14:07");
  TEST_ASSERT_FALSE(s.sogKnown);
  hkLive(f, Team::Amerks, s, HkLine::Clock, "", 0);
  TEST_ASSERT_TRUE(anyLit(f, 24, 13, 40, 20));
  TEST_ASSERT_FALSE(anyLit(f, 0, 24, 63, 31));
  hkLive(f, Team::Amerks, s, HkLine::Sog, "", 0);   // asking for the SOG line without shots is the same
  TEST_ASSERT_FALSE(anyLit(f, 0, 24, 63, 31));
  // The Sabres are untouched: period at x1 and the clock on the right, nothing between the scores.
  hkLive(f, Team::Sabres, s, HkLine::Clock, "", 0);
  TEST_ASSERT_TRUE(anyLit(f, 1, 24, 20, 31));
  TEST_ASSERT_TRUE(anyLit(f, 40, 24, 62, 31));
  TEST_ASSERT_FALSE(anyLit(f, 25, 13, 38, 20));
}

static void test_hk_pp_us_clock() {
  static Frame f;
  HockeyState s = hkState(3, 2, "SEA", HK_SEA, "2ND", "8:42");
  s.pp = PpSide::Us;
  hkLive(f, Team::Sabres, s, HkLine::Clock, "", 0);
  assertFrameEquals(EXPECTED_hk_pp_us_clock, f, "hk_pp_us_clock");
}

static void test_hk_pp_us_alt() {
  static Frame f;
  HockeyState s = hkState(3, 2, "SEA", HK_SEA, "2ND", "8:42");
  s.pp = PpSide::Us;
  snprintf(s.ppClock, sizeof s.ppClock, "1:32");
  char buf[16];
  uint32_t col = 0;
  hkPpText(s, buf, sizeof buf, col);
  hkLive(f, Team::Sabres, s, HkLine::Alt, buf, col);
  assertFrameEquals(EXPECTED_hk_pp_us_alt, f, "hk_pp_us_alt");
}

static void test_hk_pk_alt() {
  static Frame f;
  HockeyState s = hkState(2, 1, "HFD", HK_HFD, "2ND", "8:42");
  s.pp = PpSide::Opp;
  snprintf(s.ppClock, sizeof s.ppClock, "0:48");
  char buf[16];
  uint32_t col = 0;
  hkPpText(s, buf, sizeof buf, col);
  hkLive(f, Team::Amerks, s, HkLine::Alt, buf, col);
  assertFrameEquals(EXPECTED_hk_pk_alt, f, "hk_pk_alt");
}

// Amerks alternate: the period stays between the scores; only the bottom row changes.
static void test_hk_pp_amerks_alt() {
  static Frame f, live;
  HockeyState s = hkState(2, 1, "HFD", HK_HFD, "3RD", "14:07");
  s.pp = PpSide::Us;
  char buf[16];
  uint32_t col = 0;
  hkPpText(s, buf, sizeof buf, col);
  hkLive(f, Team::Amerks, s, HkLine::Alt, buf, col);
  assertFrameEquals(EXPECTED_hk_pp_amerks_alt, f, "hk_pp_amerks_alt");
  // Same pixels between the scores (x24-40, y13-20) as the period + shots screen; nothing alternates there.
  s.sogKnown = true;
  s.sogUs = 24;
  s.sogOpp = 17;
  hkLive(live, Team::Amerks, s, HkLine::Clock, "", 0);
  for (int y = 11; y <= 22; y++)
    for (int x = 22; x <= 42; x++)
      TEST_ASSERT_EQUAL_MEMORY(&live.rgb[(y * FRAME_W + x) * 3], &f.rgb[(y * FRAME_W + x) * 3], 3);
  // A two-digit score: the period is on the bottom row, so the alternate replaces it (nothing between the scores).
  s.usScore = 10;
  hkLive(f, Team::Amerks, s, HkLine::Alt, "PK 0:48", COLOR_RED);
  TEST_ASSERT_FALSE(anyLit(f, 25, 13, 38, 20));
  TEST_ASSERT_TRUE(anyLit(f, 1, 24, 62, 31));
  // The Sabres never get a period between the scores.
  s.usScore = 3;
  hkLive(f, Team::Sabres, s, HkLine::Alt, buf, col);
  TEST_ASSERT_FALSE(anyLit(f, 25, 13, 38, 20));
}

static void test_hk_pp_noclock() {
  static Frame f;
  HockeyState s = hkState(3, 2, "SEA", HK_SEA, "2ND", "8:42");
  s.pp = PpSide::Us;
  char buf[16];
  uint32_t col = 0;
  hkPpText(s, buf, sizeof buf, col);
  hkLive(f, Team::Sabres, s, HkLine::Alt, buf, col);
  assertFrameEquals(EXPECTED_hk_pp_noclock, f, "hk_pp_noclock");
}

static void test_hk_sog() {
  static Frame f;
  HockeyState s = hkState(3, 2, "SEA", HK_SEA, "2ND", "8:42");
  s.sogKnown = true;
  s.sogUs = 25;
  s.sogOpp = 19;
  char us[8], opp[8];
  TEST_ASSERT_TRUE(hkSogText(s, us, opp, sizeof us));
  TEST_ASSERT_EQUAL_STRING("25", us);
  TEST_ASSERT_EQUAL_STRING("19", opp);
  hkLive(f, Team::Sabres, s, HkLine::Sog, "", 0);
  assertFrameEquals(EXPECTED_hk_sog, f, "hk_sog");
  // The widest two-digit counts never touch "SOG" (x24-40): a dark column on each side.
  s.sogUs = 88;
  s.sogOpp = 88;
  hkLive(f, Team::Sabres, s, HkLine::Sog, "", 0);
  for (int y = 24; y < 32; y++)
    for (int x : {22, 23, 41, 42}) {
      const uint8_t *p = &f.rgb[(y * FRAME_W + x) * 3];
      TEST_ASSERT_EQUAL_UINT8(0, p[0] | p[1] | p[2]);
    }
  // The PP rail stays on the Sog line, as on the other alternate lines.
  s.pp = PpSide::Us;
  hkLive(f, Team::Sabres, s, HkLine::Sog, "", 0);
  const uint8_t *rail = &f.rgb[(15 * FRAME_W + 0) * 3];
  TEST_ASSERT_TRUE(rail[0] | rail[1] | rail[2]);
}

static void test_hk_sog_text_unknown() {
  static Frame f, want;
  HockeyState s = hkState(3, 2, "SEA", HK_SEA, "2ND", "8:42");
  char us[8] = "junk", opp[8] = "junk";
  TEST_ASSERT_FALSE(hkSogText(s, us, opp, sizeof us));   // unknown: never 0 SOG 0
  TEST_ASSERT_EQUAL_STRING("", us);
  TEST_ASSERT_EQUAL_STRING("", opp);
  hkLive(f, Team::Sabres, s, HkLine::Sog, "", 0);   // unknown shots: the Sog line falls back to the clock
  hkLive(want, Team::Sabres, s, HkLine::Clock, "", 0);
  for (int i = 0; i < FRAME_W * FRAME_H * 3; i++) TEST_ASSERT_EQUAL_UINT8(want.rgb[i], f.rgb[i]);
  s.sogKnown = true;   // a real 0-0 from the feed is shown
  TEST_ASSERT_TRUE(hkSogText(s, us, opp, sizeof us));
  TEST_ASSERT_EQUAL_STRING("0", us);
  TEST_ASSERT_EQUAL_STRING("0", opp);
  s.sogUs = 123;
  s.sogOpp = 31;
  TEST_ASSERT_TRUE(hkSogText(s, us, opp, 3));   // truncates, never overflows
  TEST_ASSERT_EQUAL_STRING("12", us);
  TEST_ASSERT_EQUAL_STRING("31", opp);
}

static HockeyState sumState() {
  HockeyState s = hkState(2, 1, "SEA", HK_SEA, "2ND", "");
  s.brk = true;
  snprintf(s.sumPer, sizeof s.sumPer, "2ND");
  s.sumGoalsKnown = true;
  s.sumGoalsUs = 1;
  s.sumGoalsOpp = 0;
  s.sumSogKnown = true;
  s.sumSogUs = 12;
  s.sumSogOpp = 8;
  s.sogKnown = true;
  s.sogUs = 25;
  s.sogOpp = 19;
  return s;
}

static void test_hk_sum_table() {
  HockeyState s = sumState();
  HkSumTable d;
  TEST_ASSERT_TRUE(hkSumTable(s, false, d));
  TEST_ASSERT_EQUAL_STRING("2ND", d.scope);
  TEST_ASSERT_TRUE(d.goalsKnown);
  TEST_ASSERT_EQUAL(1, d.goalsUs);
  TEST_ASSERT_EQUAL(0, d.goalsOpp);
  TEST_ASSERT_TRUE(d.sogKnown);
  TEST_ASSERT_EQUAL(12, d.sogUs);
  TEST_ASSERT_EQUAL(8, d.sogOpp);
  TEST_ASSERT_TRUE(hkSumTable(s, true, d));
  TEST_ASSERT_EQUAL_STRING("GAME", d.scope);
  TEST_ASSERT_TRUE(d.goalsKnown);
  TEST_ASSERT_EQUAL(2, d.goalsUs);
  TEST_ASSERT_EQUAL(1, d.goalsOpp);
  TEST_ASSERT_TRUE(d.sogKnown);
  TEST_ASSERT_EQUAL(25, d.sogUs);
  TEST_ASSERT_EQUAL(19, d.sogOpp);
  // The other periods and a real 0-0 (a scoreless period with shots is data, not missing).
  snprintf(s.sumPer, sizeof s.sumPer, "3RD");
  s.sumGoalsUs = s.sumGoalsOpp = 0;
  TEST_ASSERT_TRUE(hkSumTable(s, false, d));
  TEST_ASSERT_EQUAL_STRING("3RD", d.scope);
  TEST_ASSERT_TRUE(d.goalsKnown);
  TEST_ASSERT_EQUAL(0, d.goalsUs);
  snprintf(s.sumPer, sizeof s.sumPer, "OT");
  TEST_ASSERT_TRUE(hkSumTable(s, false, d));
  TEST_ASSERT_EQUAL_STRING("OT", d.scope);
}

static void test_hk_sum_table_missing_data() {
  HockeyState s = sumState();
  HkSumTable d;
  // Period frame with goals but no period shots: goals only.
  s.sumSogKnown = false;
  TEST_ASSERT_TRUE(hkSumTable(s, false, d));
  TEST_ASSERT_TRUE(d.goalsKnown);
  TEST_ASSERT_FALSE(d.sogKnown);
  // Shots but no goals: shots only (the frame stays).
  s.sumSogKnown = true;
  s.sumGoalsKnown = false;
  TEST_ASSERT_TRUE(hkSumTable(s, false, d));
  TEST_ASSERT_FALSE(d.goalsKnown);
  TEST_ASSERT_TRUE(d.sogKnown);
  // No period data at all: no period frame; the game frame stays (game shots are known).
  s.sumSogKnown = false;
  TEST_ASSERT_FALSE(hkSumTable(s, false, d));
  TEST_ASSERT_TRUE(hkSumTable(s, true, d));
  // No game sog: the game frame has goals only.
  s = sumState();
  s.sogKnown = false;
  TEST_ASSERT_TRUE(hkSumTable(s, true, d));
  TEST_ASSERT_TRUE(d.goalsKnown);
  TEST_ASSERT_FALSE(d.sogKnown);
  // No label: no period frame, never a table without its scope.
  s.sumPer[0] = 0;
  TEST_ASSERT_FALSE(hkSumTable(s, false, d));
  // Neither period data nor game shots: neither frame (the score is already the big numbers).
  s.sogKnown = false;
  TEST_ASSERT_FALSE(hkSumTable(s, true, d));
}

// True when any pixel in the rectangle (inclusive) is lit.
static bool anyLit(const Frame &f, int x0, int y0, int x1, int y1) {
  for (int y = y0; y <= y1; y++)
    for (int x = x0; x <= x1; x++) {
      const uint8_t *p = &f.rgb[(y * FRAME_W + x) * 3];
      if (p[0] || p[1] || p[2]) return true;
    }
  return false;
}

static void test_hk_sum_frames() {
  static Frame f;
  HockeyState s = sumState();
  hkPeriodSummary(f, Team::Sabres, s, false);
  assertFrameEquals(EXPECTED_hk_sum_period, f, "hk_sum_period");
  hkPeriodSummary(f, Team::Sabres, s, true);
  assertFrameEquals(EXPECTED_hk_sum_game, f, "hk_sum_game");
  // The Sabres period frame (no per-period shots): collapses to "2ND GOALS", numbers at x62.
  s.sumSogKnown = false;
  hkPeriodSummary(f, Team::Sabres, s, false);
  assertFrameEquals(EXPECTED_hk_sum_period_goals, f, "hk_sum_period_goals");
  // Amerks game frame against HFD: red bar, white ROC.
  HockeyState r = hkState(2, 1, "HFD", HK_HFD, "2ND", "");
  r.brk = true;
  r.sogKnown = true;
  r.sogUs = 24;
  r.sogOpp = 17;
  hkPeriodSummary(f, Team::Amerks, r, true);
  assertFrameEquals(EXPECTED_hk_sum_game_roc, f, "hk_sum_game_roc");
  // An unavailable frame is black.
  s.sumPer[0] = 0;
  s.sogKnown = false;
  hkPeriodSummary(f, Team::Sabres, s, true);
  for (int i = 0; i < FRAME_W * FRAME_H * 3; i++) TEST_ASSERT_EQUAL_UINT8(0, f.rgb[i]);
}

// The header row (y0-9) of `f` is exactly the scope at (2,1) YELLOW and `head` right-aligned to x62 GRAY.
static void assertSumHeader(const Frame &f, const char *scope, const char *head) {
  static Frame want;
  want.clear();
  drawText(want, scope, 2, 1, COLOR_YELLOW);
  drawTextRight(want, head, 62, 1, COLOR_GRAY);
  for (int i = 0; i < FRAME_W * 10 * 3; i++) TEST_ASSERT_EQUAL_UINT8_MESSAGE(want.rgb[i], f.rgb[i], head);
}

// Collapse rule: with one known column there is no blank column and no 0 for missing data; the lone column sits at x62
// under its full name. The G column (x30-40 with two-digit goals) is used only when both columns are known.
static void test_hk_sum_collapse() {
  static Frame f;
  // Game frame without game shots: "GAME GOALS"; the rows match the collapsed period golden (same 1-0 numbers).
  HockeyState s = sumState();
  s.sogKnown = false;
  s.usScore = 1;
  s.oppScore = 0;
  hkPeriodSummary(f, Team::Sabres, s, true);
  assertSumHeader(f, "GAME", "GOALS");
  for (int i = FRAME_W * 10 * 3; i < FRAME_W * FRAME_H * 3; i++)
    TEST_ASSERT_EQUAL_UINT8(EXPECTED_hk_sum_period_goals[i], f.rgb[i]);
  // Period frame with shots but no goals: "2ND SOG", shots at x62, nothing in the G column.
  s = sumState();
  s.sumGoalsKnown = false;
  hkPeriodSummary(f, Team::Sabres, s, false);
  assertSumHeader(f, "2ND", "SOG");
  TEST_ASSERT_FALSE_MESSAGE(anyLit(f, 21, 10, 51, 31), "no goals column, no 0 for unknown goals");
  TEST_ASSERT_TRUE(anyLit(f, 52, 12, 62, 19));   // "12"
  TEST_ASSERT_TRUE(anyLit(f, 58, 23, 62, 30));   // "8"
  // Both known: the G column is drawn.
  s = sumState();
  hkPeriodSummary(f, Team::Sabres, s, false);
  TEST_ASSERT_TRUE(anyLit(f, 36, 1, 40, 8));
  TEST_ASSERT_TRUE(anyLit(f, 36, 12, 40, 19));
  // Big numbers keep a gap between the columns: two-digit goals end at x40, three-digit shots start at x46.
  s.usScore = 12;
  s.oppScore = 10;
  s.sogUs = 100;
  s.sogOpp = 99;
  hkPeriodSummary(f, Team::Sabres, s, true);
  TEST_ASSERT_TRUE(anyLit(f, 30, 12, 40, 19));
  TEST_ASSERT_TRUE(anyLit(f, 46, 12, 62, 19));
  TEST_ASSERT_FALSE(anyLit(f, 41, 0, 45, 31));
}

static void test_hk_alt_pick() {
  // A power play takes the slot every cycle: the scorer and SOG are suspended while it lasts.
  const bool all[3] = {true, true, true};
  for (uint32_t c = 0; c < 6; c++) TEST_ASSERT_EQUAL(0, hkAltPick(all, c));
  const bool ppSog[3] = {true, false, true};
  for (uint32_t c = 0; c < 4; c++) TEST_ASSERT_EQUAL(0, hkAltPick(ppSog, c));
  const bool ppScorer[3] = {true, true, false};
  TEST_ASSERT_EQUAL(0, hkAltPick(ppScorer, 1));
  // PP over: the scorer and SOG alternate again.
  const bool scorerSog[3] = {false, true, true};
  TEST_ASSERT_EQUAL(1, hkAltPick(scorerSog, 0));
  TEST_ASSERT_EQUAL(2, hkAltPick(scorerSog, 1));
  TEST_ASSERT_EQUAL(1, hkAltPick(scorerSog, 2));
  TEST_ASSERT_EQUAL(2, hkAltPick(scorerSog, 3));
  const bool sogOnly[3] = {false, false, true};
  TEST_ASSERT_EQUAL(2, hkAltPick(sogOnly, 0));
  TEST_ASSERT_EQUAL(2, hkAltPick(sogOnly, 7));
  const bool none[3] = {false, false, false};
  TEST_ASSERT_EQUAL(-1, hkAltPick(none, 5));
}

static void test_hk_int_end() {
  static Frame f;
  HockeyState s = hkState(1, 0, "SEA", HK_SEA, "1ST", "");
  s.brk = true;
  hkLive(f, Team::Sabres, s, HkLine::End, "", 0);
  assertFrameEquals(EXPECTED_hk_int_end, f, "hk_int_end");
}

static void test_hk_int_clock() {
  static Frame f;
  HockeyState s = hkState(1, 0, "SEA", HK_SEA, "1ST", "12:45");
  s.brk = true;
  hkLive(f, Team::Sabres, s, HkLine::IntClock, "", 0);
  assertFrameEquals(EXPECTED_hk_int_clock, f, "hk_int_clock");
}

static void test_hk_shootout() {
  static Frame f;
  HockeyState s = hkState(2, 2, "SEA", HK_SEA, "SO", "");
  s.so = true;
  s.soUs = 1;
  s.soOpp = 0;
  hkLive(f, Team::Sabres, s, HkLine::Clock, "", 0);
  assertFrameEquals(EXPECTED_hk_shootout, f, "hk_shootout");
}

static void test_hk_ot() {
  static Frame f;
  HockeyState s = amerksSog(2, 2, "OT", 31, 29);
  hkLive(f, Team::Amerks, s, HkLine::Clock, "", 0);
  assertFrameEquals(EXPECTED_hk_ot, f, "hk_ot");
}

static void test_hk_scorer() {
  static Frame f;
  HockeyState s = hkState(4, 2, "SEA", HK_SEA, "2ND", "8:42");
  char buf[24];
  TEST_ASSERT_TRUE(hkScorerText("THOMPSON", buf, sizeof buf));
  hkLive(f, Team::Sabres, s, HkLine::Alt, buf, COLOR_SGOLD);
  assertFrameEquals(EXPECTED_hk_scorer, f, "hk_scorer");
}

static void test_hk_scorer_long() {
  static Frame f;
  HockeyState s = hkState(4, 2, "SEA", HK_SEA, "2ND", "8:42");
  char buf[24];
  TEST_ASSERT_TRUE(hkScorerText("SAMUELSSON", buf, sizeof buf));
  hkLive(f, Team::Sabres, s, HkLine::Alt, buf, COLOR_SGOLD);
  assertFrameEquals(EXPECTED_hk_scorer_long, f, "hk_scorer_long");
}

static void test_hk_opp_goal() {
  static Frame f;
  HockeyState s = hkState(3, 3, "SEA", HK_SEA, "2ND", "8:42");
  char buf[16];
  snprintf(buf, sizeof buf, "%s GOAL", s.oppAbbr);
  hkLive(f, Team::Sabres, s, HkLine::Alt, buf, COLOR_GRAY);
  assertFrameEquals(EXPECTED_hk_opp_goal, f, "hk_opp_goal");
}

static void test_hk_scorer_fit_rule() {
  char buf[24];
  // Fits in 62 px: drawn as is (upper-cased).
  TEST_ASSERT_TRUE(hkScorerText("Samuelsson", buf, sizeof buf));
  TEST_ASSERT_EQUAL_STRING("SAMUELSSON", buf);
  // Too long but hyphenated: the part after the last hyphen.
  TEST_ASSERT_GREATER_THAN_INT(62, textWidth("ABCDEFGHIJ-KLMNOPQRS-TUVWXYZ"));
  TEST_ASSERT_TRUE(hkScorerText("ABCDEFGHIJ-KLMNOPQRS-TUVWXYZ", buf, sizeof buf));
  TEST_ASSERT_EQUAL_STRING("TUVWXYZ", buf);
  // Too long without a hyphen: caller falls back to the period + clock line.
  TEST_ASSERT_FALSE(hkScorerText("ABCDEFGHIJKLMNOPQRSTUVWXYZ", buf, sizeof buf));
  // Hyphenated, but the last part is still too long: falls back too.
  TEST_ASSERT_FALSE(hkScorerText("AB-CDEFGHIJKLMNOPQRSTUVWXYZ", buf, sizeof buf));
  // Empty name or empty tail after a trailing hyphen: nothing to show.
  TEST_ASSERT_FALSE(hkScorerText("", buf, sizeof buf));
  TEST_ASSERT_FALSE(hkScorerText(nullptr, buf, sizeof buf));
  TEST_ASSERT_FALSE(hkScorerText("ABCDEFGHIJKLMNOPQRSTUVWXYZ-", buf, sizeof buf));
  // Every returned string fits in 62 px, whatever the 16-char relay limit allows.
  const char *names[] = {"WWWWWWWWWWWWWWWW", "MMMMMMMMMMMMMMMM", "VAN-WWWWWWWWWWWW", "OLOFSSON", "O'REILLY"};
  for (const char *n : names)
    if (hkScorerText(n, buf, sizeof buf)) TEST_ASSERT_LESS_OR_EQUAL_INT(62, textWidth(buf));
}

static void test_hk_opp_bg_default() {
  static Frame f;
  HockeyState s = hkState(3, 2, "SEA", HK_SEA, "2ND", "8:42");
  TEST_ASSERT_EQUAL_UINT32(COLOR_GRAY, HockeyState().oppBg);   // what the parser leaves when bg is bad
  s.oppBg = HockeyState().oppBg;
  hkLive(f, Team::Sabres, s, HkLine::Clock, "", 0);
  const uint32_t want = dimColor(COLOR_GRAY, 0.35);
  TEST_ASSERT_EQUAL_UINT32(rgb(52, 52, 52), want);
  TEST_ASSERT_EQUAL_UINT32(want, f.get(63, 0));
  TEST_ASSERT_EQUAL_UINT32(want, f.get(40, 9));
  TEST_ASSERT_EQUAL_UINT32(want, f.get(32, 5));
  // The left half still has the team bar and the opponent label is drawn.
  TEST_ASSERT_EQUAL_UINT32(dimColor(COLOR_SNAVY, 0.35), f.get(0, 0));
  int lit = 0;
  for (int x = 34; x < 52; x++)
    for (int y = 1; y < 9; y++) lit += f.get(x, y) == COLOR_WHITE;
  TEST_ASSERT_GREATER_THAN_INT(10, lit);
}

static int hkStatusLit(const Frame &f) {   // lit pixels on the status line, y24-31
  int n = 0;
  for (int y = 24; y < 32; y++)
    for (int x = 0; x < 64; x++) n += f.get(x, y) != 0;
  return n;
}

static void assertStatusLineEquals(const Frame &ref, const Frame &f) {
  for (int y = 24; y < 32; y++)
    for (int x = 0; x < 64; x++) TEST_ASSERT_EQUAL_UINT32(ref.get(x, y), f.get(x, y));
}

static void test_hk_odd_period_strings() {
  static Frame f, g, ref;
  // per "SO" with the shootout block null: SO 0-0.
  HockeyState so = hkState(2, 2, "SEA", HK_SEA, "SO", "");
  hkLive(f, Team::Sabres, so, HkLine::Clock, "", 0);
  HockeyState so00 = so;
  so00.so = true;
  hkLive(g, Team::Sabres, so00, HkLine::Clock, "", 0);
  TEST_ASSERT_EQUAL_MEMORY(g.rgb, f.rgb, sizeof f.rgb);
  ref.clear();
  const int x0 = 32 - textWidth("SO 0-0") / 2;
  const int x1 = drawText(ref, "SO ", x0, 24, COLOR_YELLOW);
  drawText(ref, "0-0", x1, 24, COLOR_WHITE);
  assertStatusLineEquals(ref, f);
  // Unknown period that fits in 30 px is drawn verbatim.
  HockeyState ot3 = hkState(2, 2, "SEA", HK_SEA, "3OT", "5:00");
  TEST_ASSERT_LESS_OR_EQUAL_INT(30, textWidth("3OT"));
  hkLive(f, Team::Sabres, ot3, HkLine::Clock, "", 0);
  ref.clear();
  drawText(ref, "3OT", 1, 24, COLOR_YELLOW);
  drawTextRight(ref, "5:00", 62, 24, COLOR_WHITE);
  assertStatusLineEquals(ref, f);
  // Unknown period too wide for 30 px: blank (the clock is still drawn).
  HockeyState wide = hkState(2, 2, "SEA", HK_SEA, "WWWWW", "5:00");
  TEST_ASSERT_GREATER_THAN_INT(30, textWidth("WWWWW"));
  hkLive(f, Team::Sabres, wide, HkLine::Clock, "", 0);
  ref.clear();
  drawTextRight(ref, "5:00", 62, 24, COLOR_WHITE);
  assertStatusLineEquals(ref, f);
  // Empty period and empty clock: nothing on the status line, nothing crashes.
  HockeyState none = hkState(0, 0, "SEA", HK_SEA, "", "");
  hkLive(f, Team::Sabres, none, HkLine::Clock, "", 0);
  TEST_ASSERT_EQUAL_INT(0, hkStatusLit(f));
  // 2OT is a normal period string.
  HockeyState ot2 = hkState(2, 2, "SEA", HK_SEA, "2OT", "1:11");
  hkLive(f, Team::Sabres, ot2, HkLine::Clock, "", 0);
  TEST_ASSERT_GREATER_THAN_INT(0, hkStatusLit(f));
}

static void test_hk_pp_text_variants() {
  char buf[16];
  uint32_t col = 12345;
  HockeyState s = hkState(0, 0, "SEA", HK_SEA, "2ND", "8:42");
  hkPpText(s, buf, sizeof buf, col);
  TEST_ASSERT_EQUAL_STRING("", buf);
  s.pp = PpSide::Us;
  snprintf(s.ppClock, sizeof s.ppClock, "1:32");
  hkPpText(s, buf, sizeof buf, col);
  TEST_ASSERT_EQUAL_STRING("PP 1:32", buf);
  TEST_ASSERT_EQUAL_UINT32(COLOR_YELLOW, col);
  s.pp = PpSide::Opp;
  snprintf(s.ppClock, sizeof s.ppClock, "0:48");
  hkPpText(s, buf, sizeof buf, col);
  TEST_ASSERT_EQUAL_STRING("PK 0:48", buf);
  TEST_ASSERT_EQUAL_UINT32(COLOR_RED, col);
  s.ppClock[0] = 0;
  hkPpText(s, buf, sizeof buf, col);
  TEST_ASSERT_EQUAL_STRING("PEN KILL", buf);
  TEST_ASSERT_EQUAL_UINT32(COLOR_RED, col);
  s.pp = PpSide::Us;
  hkPpText(s, buf, sizeof buf, col);
  TEST_ASSERT_EQUAL_STRING("POWER PLAY", buf);
  TEST_ASSERT_EQUAL_UINT32(COLOR_YELLOW, col);
  // Tiny buffer: truncated, always terminated.
  char tiny[4];
  hkPpText(s, tiny, sizeof tiny, col);
  TEST_ASSERT_EQUAL_STRING("POW", tiny);
}

void test_board_url_shape() {
  char buf[BOARD_URL_MAX];
  boardUrl(buf, sizeof buf, "https://x", DEF_ORDER);
  TEST_ASSERT_EQUAL_STRING("https://x/v2/board?teams=ahl.roc,nfl.buf,nhl.buf", buf);
  boardUrl(buf, sizeof buf, "https://x", TeamList{Team::NhlChi});
  TEST_ASSERT_EQUAL_STRING("https://x/v2/board?teams=nhl.chi", buf);
  boardUrl(buf, sizeof buf, "https://x", TeamList());   // no teams: still polled (updates, rollback check)
  TEST_ASSERT_EQUAL_STRING("https://x/v2/board?teams=", buf);
  boardListUrl(buf, sizeof buf, "https://x");
  TEST_ASSERT_EQUAL_STRING("https://x/v2/board?mock=1&teams=nfl.buf&cases=list", buf);
  char tiny[8];   // truncates, stays terminated
  boardUrl(tiny, sizeof tiny, "https://x", DEF_ORDER);
  TEST_ASSERT_EQUAL(7, (int)strlen(tiny));
}

// Test screens (m mock, d demo) give the board back to live data after TEST_SCREEN_TIMEOUT_MS (10 min).
void test_test_screen_timeout() {
  TEST_ASSERT_EQUAL_UINT32(600000UL, TEST_SCREEN_TIMEOUT_MS);
  TEST_ASSERT_FALSE(testScreenExpired(1000, 1000, TEST_SCREEN_TIMEOUT_MS));
  TEST_ASSERT_FALSE(testScreenExpired(1000, 1000 + TEST_SCREEN_TIMEOUT_MS - 1, TEST_SCREEN_TIMEOUT_MS));
  TEST_ASSERT_TRUE(testScreenExpired(1000, 1000 + TEST_SCREEN_TIMEOUT_MS, TEST_SCREEN_TIMEOUT_MS));
  TEST_ASSERT_TRUE(testScreenExpired(1000, 1000 + 3UL * 3600 * 1000, TEST_SCREEN_TIMEOUT_MS));   // 3 h (12/6 morning)
  // millis() wraps after ~49.7 days: started 1 min before the wrap, 2 min after it is 3 min, not expired.
  TEST_ASSERT_FALSE(testScreenExpired(0xFFFFFFFFUL - 60000UL, 120000UL, TEST_SCREEN_TIMEOUT_MS));
  TEST_ASSERT_TRUE(testScreenExpired(0xFFFFFFFFUL - 60000UL, TEST_SCREEN_TIMEOUT_MS, TEST_SCREEN_TIMEOUT_MS));
}

void test_mock_query_parser() {
  char q[BOARD_URL_MAX];
  TEST_ASSERT_TRUE(mockQueryParse("ahl.roc=live_away nhl.buf=live", q, sizeof q));   // the order given is the list's
  TEST_ASSERT_EQUAL_STRING("teams=ahl.roc,nhl.buf&cases=live_away,live", q);
  TEST_ASSERT_TRUE(mockQueryParse("td", q, sizeof q));
  TEST_ASSERT_EQUAL_STRING("teams=nfl.buf&cases=td", q);
  TEST_ASSERT_TRUE(mockQueryParse("  nfl.buf=redzone   ahl.roc=web_next ", q, sizeof q));
  TEST_ASSERT_EQUAL_STRING("teams=nfl.buf,ahl.roc&cases=redzone,web_next", q);
  TEST_ASSERT_TRUE(mockQueryParse("ahl.roc=int_away nhl.chi=live ahl.roc=final_so", q, sizeof q));   // last wins
  TEST_ASSERT_EQUAL_STRING("teams=ahl.roc,nhl.chi&cases=final_so,live", q);
  // Six teams with the longest case names fit; a seventh team does not.
  const char *six = "nhl.chi=abcdefghijklmnopqrstuvwxyz012345 nhl.uta=abcdefghijklmnopqrstuvwxyz012345 "
                    "nhl.vgk=abcdefghijklmnopqrstuvwxyz012345 nhl.lak=abcdefghijklmnopqrstuvwxyz012345 "
                    "nhl.tbl=abcdefghijklmnopqrstuvwxyz012345 nhl.fla=abcdefghijklmnopqrstuvwxyz012345";
  char seven[BOARD_URL_MAX];
  TEST_ASSERT_TRUE(mockQueryParse(six, q, sizeof q));
  boardMockUrl(seven, sizeof seven, "https://x", q);
  TEST_ASSERT_LESS_THAN(BOARD_URL_MAX - 100, strlen(seven));   // room for a real host name
  snprintf(seven, sizeof seven, "%s ahl.roc=live", six);
  TEST_ASSERT_FALSE(mockQueryParse(seven, q, sizeof q));
  // Rejected: bad name, unknown team, empty, bare name mixed with tokens, empty value, too long, small buffer.
  TEST_ASSERT_FALSE(mockQueryParse("ahl.roc=Bad!", q, sizeof q));
  TEST_ASSERT_EQUAL_STRING("", q);
  for (const char *bad : {"bad=live", "roc=live", "=live", "", "   ", "td nhl.buf=live", "ahl.roc=",
                          "ahl.roc=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"})
    TEST_ASSERT_FALSE_MESSAGE(mockQueryParse(bad, q, sizeof q), bad);
  TEST_ASSERT_FALSE(mockQueryParse("ahl.roc=live_away", q, 10));
  TEST_ASSERT_EQUAL_STRING("", q);
  boardMockUrl(q, sizeof q, "https://x", "teams=nfl.buf&cases=td");
  TEST_ASSERT_EQUAL_STRING("https://x/v2/board?mock=1&teams=nfl.buf&cases=td", q);
}

// ------------------------------------------------------------------ Phase 4.1: hockey blocks
static void parseHockeyFixture(const char *name, BoardState &b) {
  const char *j = boardJson(name);
  TEST_ASSERT_TRUE(parseBoardAll(j, strlen(j), b));
  TEST_ASSERT_TRUE(SABRES(b).valid);
}

// The next game after the live 481 capture (live and int fixtures): THU 12/10 7:00 PM vs EDM at home.
static void assertSabresNextEdm(const HockeyState &s) {
  TEST_ASSERT_TRUE(s.hasNext);
  TEST_ASSERT_EQUAL_INT64(1796947200, s.nextStart);
  TEST_ASSERT_EQUAL_STRING("THU 12/10", s.nextDay);
  TEST_ASSERT_EQUAL_STRING("7:00 PM", s.nextTime);
  TEST_ASSERT_TRUE(s.nextHome);
  TEST_ASSERT_EQUAL_STRING("EDM", s.nextAbbr);
  TEST_ASSERT_EQUAL_UINT32(0xFF4C00, s.nextBg);
}

static void assertSabresNext(const HockeyState &s) {
  TEST_ASSERT_TRUE(s.hasNext);
  TEST_ASSERT_EQUAL_INT64(1796605200, s.nextStart);
  TEST_ASSERT_EQUAL_STRING("SUN 12/6", s.nextDay);
  TEST_ASSERT_EQUAL_STRING("8:00 PM", s.nextTime);
  TEST_ASSERT_FALSE(s.nextHome);
  TEST_ASSERT_EQUAL_STRING("SEA", s.nextAbbr);
  TEST_ASSERT_EQUAL_UINT32(0x99D9D9, s.nextBg);
}

void test_hockey_pre_fixture() {
  BoardState b;
  parseHockeyFixture("board-sabres-pre", b);
  const HockeyState &s = SABRES(b);
  TEST_ASSERT_EQUAL((int)GameState::Pre, (int)s.state);
  TEST_ASSERT_TRUE(s.detail);
  TEST_ASSERT_FALSE(s.home);
  TEST_ASSERT_EQUAL(0, s.usScore);
  TEST_ASSERT_EQUAL_STRING("13-11-5", s.usRec);
  TEST_ASSERT_EQUAL_STRING("SEA", s.oppAbbr);
  TEST_ASSERT_EQUAL_UINT32(0x99D9D9, s.oppBg);
  TEST_ASSERT_EQUAL_STRING("", s.per);
  TEST_ASSERT_EQUAL_STRING("", s.clock);
  TEST_ASSERT_FALSE(s.brk);
  TEST_ASSERT_EQUAL((int)PpSide::None, (int)s.pp);
  TEST_ASSERT_FALSE(s.so);
  TEST_ASSERT_EQUAL_STRING("", s.eventId);
  TEST_ASSERT_EQUAL_STRING("", s.fin);
  assertSabresNext(s);
  TEST_ASSERT_EQUAL(900, s.poll);
  TEST_ASSERT_EQUAL_STRING("nhl", s.src);
  TEST_ASSERT_FALSE(s.stale);
  // Top level, and the other blocks of the same body.
  TEST_ASSERT_EQUAL_INT64(1796440500, b.ts);
  TEST_ASSERT_EQUAL(60, b.poll);
  TEST_ASSERT_TRUE(BILLS(b).valid);
  TEST_ASSERT_EQUAL((int)GameState::None, (int)BILLS(b).state);
  TEST_ASSERT_TRUE(AMERKS(b).valid);
  TEST_ASSERT_EQUAL((int)GameState::None, (int)AMERKS(b).state);
  TEST_ASSERT_FALSE(AMERKS(b).hasNext);
  TEST_ASSERT_EQUAL(21600, AMERKS(b).poll);
  TEST_ASSERT_EQUAL_STRING("web", AMERKS(b).src);
  TEST_ASSERT_EQUAL_UINT32(COLOR_GRAY, AMERKS(b).oppBg);   // "bg":"" is not hex
}

void test_hockey_live_fixture() {
  // Real capture of BUF @ SEA (game 481), 3rd period 17:45, the minute after BUF's first goal.
  BoardState b;
  parseHockeyFixture("board-sabres-live", b);
  const HockeyState &s = SABRES(b);
  TEST_ASSERT_EQUAL((int)GameState::In, (int)s.state);
  TEST_ASSERT_TRUE(s.detail);
  TEST_ASSERT_FALSE(s.home);
  TEST_ASSERT_EQUAL(1, s.usScore);
  TEST_ASSERT_EQUAL_STRING("13-11-5", s.usRec);
  TEST_ASSERT_EQUAL_STRING("SEA", s.oppAbbr);
  TEST_ASSERT_EQUAL(3, s.oppScore);
  TEST_ASSERT_EQUAL_UINT32(0x99D9D9, s.oppBg);
  TEST_ASSERT_EQUAL_STRING("3RD", s.per);
  TEST_ASSERT_EQUAL_STRING("17:45", s.clock);
  TEST_ASSERT_FALSE(s.brk);
  TEST_ASSERT_EQUAL((int)PpSide::None, (int)s.pp);
  TEST_ASSERT_FALSE(s.so);
  TEST_ASSERT_TRUE(s.sogKnown);
  TEST_ASSERT_EQUAL(27, s.sogUs);
  TEST_ASSERT_EQUAL(18, s.sogOpp);
  TEST_ASSERT_EQUAL_STRING("2026020481-823", s.eventId);
  TEST_ASSERT_EQUAL_STRING("GOAL", s.eventType);
  TEST_ASSERT_EQUAL_STRING("QUINN", s.who);
  TEST_ASSERT_EQUAL_STRING("", s.fin);
  assertSabresNextEdm(s);
  TEST_ASSERT_EQUAL(10, s.poll);
  TEST_ASSERT_EQUAL(10, b.poll);
}

void test_hockey_int_fixture() {
  // Real capture of BUF @ SEA (game 481), 2nd intermission: BUF 0-3, the break clock at 16:19, no goal by BUF yet.
  BoardState b;
  parseHockeyFixture("board-sabres-int", b);
  const HockeyState &s = SABRES(b);
  TEST_ASSERT_EQUAL((int)GameState::In, (int)s.state);
  TEST_ASSERT_TRUE(s.brk);
  TEST_ASSERT_EQUAL_STRING("2ND", s.per);
  TEST_ASSERT_EQUAL_STRING("16:19", s.clock);
  TEST_ASSERT_EQUAL(0, s.usScore);
  TEST_ASSERT_EQUAL(3, s.oppScore);
  TEST_ASSERT_EQUAL((int)PpSide::None, (int)s.pp);   // the landing's stale SEA power play is not passed on
  TEST_ASSERT_TRUE(s.sogKnown);
  TEST_ASSERT_EQUAL(27, s.sogUs);
  TEST_ASSERT_EQUAL(17, s.sogOpp);
  TEST_ASSERT_EQUAL_STRING("2ND", s.sumPer);
  TEST_ASSERT_TRUE(s.sumGoalsKnown);
  TEST_ASSERT_EQUAL(0, s.sumGoalsUs);
  TEST_ASSERT_EQUAL(1, s.sumGoalsOpp);
  TEST_ASSERT_FALSE(s.sumSogKnown);
  TEST_ASSERT_EQUAL_STRING("", s.eventId);   // BUF has not scored: no GOAL event
  TEST_ASSERT_EQUAL_STRING("", s.eventType);
  assertSabresNextEdm(s);
}

void test_hockey_final_w_fixture() {
  BoardState b;
  parseHockeyFixture("board-sabres-final_w", b);
  const HockeyState &s = SABRES(b);
  TEST_ASSERT_EQUAL((int)GameState::Post, (int)s.state);
  TEST_ASSERT_EQUAL(6, s.usScore);
  TEST_ASSERT_EQUAL(4, s.oppScore);
  TEST_ASSERT_EQUAL_STRING("VAN", s.oppAbbr);
  TEST_ASSERT_EQUAL_STRING("2026020462-final", s.eventId);
  TEST_ASSERT_EQUAL_STRING("WIN", s.eventType);
  TEST_ASSERT_EQUAL_STRING("", s.who);
  TEST_ASSERT_EQUAL_STRING("", s.fin);
  TEST_ASSERT_FALSE(s.so);
  assertSabresNext(s);
  TEST_ASSERT_EQUAL(900, s.poll);
}

void test_hockey_final_so_fixture() {
  BoardState b;
  parseHockeyFixture("board-sabres-final_so", b);
  const HockeyState &s = SABRES(b);
  TEST_ASSERT_EQUAL((int)GameState::Post, (int)s.state);
  TEST_ASSERT_EQUAL_STRING("SO", s.fin);
  TEST_ASSERT_EQUAL(2, s.usScore);
  TEST_ASSERT_EQUAL(3, s.oppScore);
  TEST_ASSERT_EQUAL_STRING("EDM", s.oppAbbr);
  TEST_ASSERT_EQUAL_UINT32(0xFF4C00, s.oppBg);
  TEST_ASSERT_TRUE(s.so);
  TEST_ASSERT_EQUAL(0, s.soUs);
  TEST_ASSERT_EQUAL(2, s.soOpp);
  TEST_ASSERT_EQUAL_STRING("", s.eventId);
  TEST_ASSERT_EQUAL_STRING("", s.eventType);
  assertSabresNext(s);
}

static bool parseSabresLiteral(const char *blockJson, BoardState &b) {
  char buf[600];
  snprintf(buf, sizeof buf, R"({"sabres":%s})", blockJson);
  return parseBoardAll(buf, strlen(buf), b);
}

void test_hockey_pp_and_so_shapes() {
  BoardState b;
  TEST_ASSERT_TRUE(parseSabresLiteral(R"({"state":"in","pp":{"side":"opp","clock":""},"so":{"us":1,"opp":0}})", b));
  TEST_ASSERT_EQUAL((int)PpSide::Opp, (int)SABRES(b).pp);
  TEST_ASSERT_EQUAL_STRING("", SABRES(b).ppClock);
  TEST_ASSERT_TRUE(SABRES(b).so);
  TEST_ASSERT_EQUAL(1, SABRES(b).soUs);
  TEST_ASSERT_EQUAL(0, SABRES(b).soOpp);

  TEST_ASSERT_TRUE(parseSabresLiteral(R"({"state":"in","pp":{"side":"us","clock":"1:32"},"so":null})", b));
  TEST_ASSERT_EQUAL((int)PpSide::Us, (int)SABRES(b).pp);
  TEST_ASSERT_EQUAL_STRING("1:32", SABRES(b).ppClock);
  TEST_ASSERT_FALSE(SABRES(b).so);

  // null, an unknown side and a wrong type are all "no power play".
  TEST_ASSERT_TRUE(parseSabresLiteral(R"({"state":"in","pp":null})", b));
  TEST_ASSERT_EQUAL((int)PpSide::None, (int)SABRES(b).pp);
  TEST_ASSERT_TRUE(parseSabresLiteral(R"({"state":"in","pp":{"side":"both","clock":"1:00"}})", b));
  TEST_ASSERT_EQUAL((int)PpSide::None, (int)SABRES(b).pp);
  TEST_ASSERT_TRUE(parseSabresLiteral(R"({"state":"in","pp":"us"})", b));
  TEST_ASSERT_EQUAL((int)PpSide::None, (int)SABRES(b).pp);
}

void test_hockey_bad_block_isolated() {
  const char *good =
      R"("bills":{"v":1,"state":"pre","buf":{"score":0,"to":3,"rec":"10-1"},"opp":{"abbr":"NE","name":"PATRIOTS","score":0,"to":3,"bg":"C60C30","fg":"FFFFFF"}})";
  const char *roc = R"("roc":{"state":"pre","us":{"score":0,"rec":"5-2-1"}})";
  const char *badSabres[] = {R"("sabres":null)", R"("sabres":[])", R"("sabres":{"state":"weird"})",
                             R"("sabres":"x")", R"("sabres":{})"};
  for (const char *bad : badSabres) {
    char buf[900];
    snprintf(buf, sizeof buf, "{\"ts\":5,\"poll\":20,%s,%s,%s}", good, bad, roc);
    BoardState b;
    TEST_ASSERT_TRUE_MESSAGE(parseBoardAll(buf, strlen(buf), b), bad);
    TEST_ASSERT_TRUE_MESSAGE(BILLS(b).valid, bad);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("NE", BILLS(b).oppAbbr, bad);
    TEST_ASSERT_FALSE_MESSAGE(SABRES(b).valid, bad);
    TEST_ASSERT_TRUE_MESSAGE(AMERKS(b).valid, bad);
    TEST_ASSERT_EQUAL_MESSAGE((int)GameState::Pre, (int)AMERKS(b).state, bad);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("5-2-1", AMERKS(b).usRec, bad);
    TEST_ASSERT_EQUAL_INT64(5, b.ts);
    TEST_ASSERT_EQUAL(20, b.poll);
  }
  // A bad Bills block does not take the hockey teams down.
  const char *j = R"({"bills":{"state":"weird"},"sabres":{"state":"post"},"roc":null})";
  BoardState b;
  TEST_ASSERT_TRUE(parseBoardAll(j, strlen(j), b));
  TEST_ASSERT_FALSE(BILLS(b).valid);
  TEST_ASSERT_TRUE(SABRES(b).valid);
  TEST_ASSERT_FALSE(AMERKS(b).valid);
  // No valid block at all, or not an object: failure, and `out` is untouched.
  BoardState keep;
  keep.ts = 77;
  const char *none = R"({"bills":null,"sabres":null,"roc":[]})";
  TEST_ASSERT_FALSE(parseBoardAll(none, strlen(none), keep));
  TEST_ASSERT_FALSE(parseBoardAll("[1]", 3, keep));
  TEST_ASSERT_FALSE(parseBoardAll("not json", 8, keep));
  TEST_ASSERT_FALSE(parseBoardAll(nullptr, 0, keep));
  TEST_ASSERT_EQUAL_INT64(77, keep.ts);
  // parseHockeyObject leaves `out` untouched on failure.
  JsonDocument doc;
  deserializeJson(doc, R"({"state":"weird"})");
  HockeyState h;
  h.usScore = 9;
  TEST_ASSERT_FALSE(parseHockeyObject(doc.as<JsonObjectConst>(), h));
  TEST_ASSERT_EQUAL(9, h.usScore);
  TEST_ASSERT_FALSE(h.valid);
}

void test_hockey_sog_parse() {
  BoardState b;
  TEST_ASSERT_TRUE(parseSabresLiteral(R"({"state":"in","sog":{"us":9,"opp":4}})", b));
  TEST_ASSERT_TRUE(SABRES(b).sogKnown);
  TEST_ASSERT_EQUAL(9, SABRES(b).sogUs);
  TEST_ASSERT_EQUAL(4, SABRES(b).sogOpp);
  TEST_ASSERT_TRUE(parseSabresLiteral(R"({"state":"in","sog":{"us":0,"opp":0}})", b));   // a real 0-0
  TEST_ASSERT_TRUE(SABRES(b).sogKnown);
  // null, absent, a missing or non-int field: not known.
  const char *bad[] = {R"({"state":"in","sog":null})", R"({"state":"in"})", R"({"state":"in","sog":{"us":9}})",
                       R"({"state":"in","sog":{"us":"9","opp":4}})", R"({"state":"in","sog":{"us":9,"opp":null}})",
                       R"({"state":"in","sog":{"us":9,"opp":4.5}})", R"({"state":"in","sog":[9,4]})"};
  for (const char *j : bad) {
    TEST_ASSERT_TRUE(parseSabresLiteral(j, b));
    TEST_ASSERT_FALSE_MESSAGE(SABRES(b).sogKnown, j);
  }
}

void test_hockey_persum_parse() {
  BoardState b;
  TEST_ASSERT_TRUE(parseSabresLiteral(
      R"({"state":"in","brk":true,"perSum":{"per":"2ND","goals":{"us":1,"opp":0},"sog":{"us":12,"opp":8}}})", b));
  const HockeyState &h = SABRES(b);
  TEST_ASSERT_EQUAL_STRING("2ND", h.sumPer);
  TEST_ASSERT_TRUE(h.sumGoalsKnown);
  TEST_ASSERT_EQUAL(1, h.sumGoalsUs);
  TEST_ASSERT_EQUAL(0, h.sumGoalsOpp);
  TEST_ASSERT_TRUE(h.sumSogKnown);
  TEST_ASSERT_EQUAL(12, h.sumSogUs);
  TEST_ASSERT_EQUAL(8, h.sumSogOpp);
  // Goals only (Sabres: sog null); shots only.
  TEST_ASSERT_TRUE(parseSabresLiteral(R"({"state":"in","perSum":{"per":"OT","goals":{"us":0,"opp":0},"sog":null}})", b));
  TEST_ASSERT_EQUAL_STRING("OT", SABRES(b).sumPer);
  TEST_ASSERT_TRUE(SABRES(b).sumGoalsKnown);
  TEST_ASSERT_FALSE(SABRES(b).sumSogKnown);
  TEST_ASSERT_TRUE(parseSabresLiteral(R"({"state":"in","perSum":{"per":"1ST","goals":null,"sog":{"us":3,"opp":4}}})", b));
  TEST_ASSERT_FALSE(SABRES(b).sumGoalsKnown);
  TEST_ASSERT_TRUE(SABRES(b).sumSogKnown);
  // Not known: null, absent, unknown label, nothing usable, negative / non-int / missing counts.
  const char *bad[] = {R"({"state":"in"})",
                       R"({"state":"in","perSum":null})",
                       R"({"state":"in","perSum":[1]})",
                       R"({"state":"in","perSum":{"per":"2OT","goals":{"us":1,"opp":0}}})",
                       R"({"state":"in","perSum":{"per":"SO","goals":{"us":1,"opp":0}}})",
                       R"({"state":"in","perSum":{"goals":{"us":1,"opp":0}}})",
                       R"({"state":"in","perSum":{"per":2,"goals":{"us":1,"opp":0}}})",
                       R"({"state":"in","perSum":{"per":"2ND","goals":null,"sog":null}})",
                       R"({"state":"in","perSum":{"per":"2ND"}})",
                       R"({"state":"in","perSum":{"per":"2ND","goals":{"us":-1,"opp":0},"sog":{"us":3}}})",
                       R"({"state":"in","perSum":{"per":"2ND","goals":{"us":"1","opp":0},"sog":{"us":1.5,"opp":2}}})"};
  for (const char *j : bad) {
    TEST_ASSERT_TRUE(parseSabresLiteral(j, b));
    TEST_ASSERT_EQUAL_STRING_MESSAGE("", SABRES(b).sumPer, j);
    TEST_ASSERT_FALSE_MESSAGE(SABRES(b).sumGoalsKnown, j);
    TEST_ASSERT_FALSE_MESSAGE(SABRES(b).sumSogKnown, j);
  }
  // One good piece next to a bad one keeps the good one.
  TEST_ASSERT_TRUE(parseSabresLiteral(
      R"({"state":"in","perSum":{"per":"3RD","goals":{"us":-1,"opp":0},"sog":{"us":6,"opp":5}}})", b));
  TEST_ASSERT_EQUAL_STRING("3RD", SABRES(b).sumPer);
  TEST_ASSERT_FALSE(SABRES(b).sumGoalsKnown);
  TEST_ASSERT_TRUE(SABRES(b).sumSogKnown);
}

void test_hockey_opp_bg_parse_default() {
  BoardState b;
  TEST_ASSERT_TRUE(parseSabresLiteral(R"({"state":"in","opp":{"abbr":"SEA","bg":"zz"}})", b));
  TEST_ASSERT_EQUAL_UINT32(COLOR_GRAY, SABRES(b).oppBg);
  TEST_ASSERT_TRUE(parseSabresLiteral(R"({"state":"in","opp":{"abbr":"SEA"}})", b));
  TEST_ASSERT_EQUAL_UINT32(COLOR_GRAY, SABRES(b).oppBg);
  TEST_ASSERT_TRUE(parseSabresLiteral(R"({"state":"in","opp":{"abbr":"SEA","bg":"12345"}})", b));
  TEST_ASSERT_EQUAL_UINT32(COLOR_GRAY, SABRES(b).oppBg);
  TEST_ASSERT_TRUE(parseSabresLiteral(R"({"state":"in","opp":{"abbr":"SEA","bg":12}})", b));
  TEST_ASSERT_EQUAL_UINT32(COLOR_GRAY, SABRES(b).oppBg);
  TEST_ASSERT_TRUE(parseSabresLiteral(R"({"state":"in","opp":{"abbr":"SEA","bg":"99D9D9"}})", b));
  TEST_ASSERT_EQUAL_UINT32(0x99D9D9, SABRES(b).oppBg);
  // next.bg follows the same rule.
  TEST_ASSERT_TRUE(parseSabresLiteral(R"({"state":"pre","next":{"abbr":"SEA","bg":"zz"}})", b));
  TEST_ASSERT_TRUE(SABRES(b).hasNext);
  TEST_ASSERT_EQUAL_UINT32(COLOR_GRAY, SABRES(b).nextBg);
}

void test_hockey_wrong_types_and_long_strings() {
  BoardState b;
  TEST_ASSERT_TRUE(parseSabresLiteral(
      R"({"state":"in","home":"yes","us":{"score":"3","rec":7},"per":2,"clock":null,"brk":1,"poll":"x","stale":true,)"
      R"("event":{"id":"0123456789012345678901234567890123456789ABC","type":"GOALIE","who":"ABCDEFGHIJKLMNOPQRSTUV"}})",
      b));
  const HockeyState &s = SABRES(b);
  TEST_ASSERT_FALSE(s.home);
  TEST_ASSERT_EQUAL(0, s.usScore);
  TEST_ASSERT_EQUAL_STRING("", s.usRec);
  TEST_ASSERT_EQUAL_STRING("", s.per);
  TEST_ASSERT_EQUAL_STRING("", s.clock);
  TEST_ASSERT_FALSE(s.brk);
  TEST_ASSERT_EQUAL(30, s.poll);
  TEST_ASSERT_TRUE(s.stale);
  TEST_ASSERT_EQUAL(39, (int)strlen(s.eventId));    // truncated, NUL-terminated
  TEST_ASSERT_EQUAL_STRING("GOALIE", s.eventType);
  TEST_ASSERT_EQUAL(16, (int)strlen(s.who));
  // Block poll below the floor is clamped.
  TEST_ASSERT_TRUE(parseSabresLiteral(R"({"state":"in","poll":1})", b));
  TEST_ASSERT_EQUAL(3, SABRES(b).poll);
}

void test_hockey_team_style_values() {
  const CatalogEntry &bu = catalog(Team::Bills);
  TEST_ASSERT_EQUAL_STRING("BUF", bu.abbr);
  TEST_ASSERT_EQUAL_STRING("BILLS", bu.shortName);
  TEST_ASSERT_EQUAL_UINT32(COLOR_BLUE, bu.bar);
  TEST_ASSERT_EQUAL_UINT32(COLOR_WHITE, bu.text);
  const CatalogEntry &sa = catalog(Team::Sabres);
  TEST_ASSERT_EQUAL_STRING("BUF", sa.abbr);
  TEST_ASSERT_EQUAL_STRING("SABRES", sa.shortName);
  TEST_ASSERT_EQUAL_UINT32(rgb(0, 45, 200), COLOR_SNAVY);
  TEST_ASSERT_EQUAL_UINT32(COLOR_SNAVY, sa.bar);
  TEST_ASSERT_EQUAL_UINT32(COLOR_SGOLD, sa.text);
  TEST_ASSERT_EQUAL_UINT32(COLOR_BLUE, sa.b);
  const CatalogEntry &am = catalog(Team::Amerks);
  TEST_ASSERT_EQUAL_STRING("ROC", am.abbr);
  TEST_ASSERT_EQUAL_STRING("AMERKS", am.shortName);
  TEST_ASSERT_EQUAL_UINT32(COLOR_RED, am.bar);
  TEST_ASSERT_EQUAL_UINT32(COLOR_WHITE, am.text);
  TEST_ASSERT_EQUAL_UINT32(COLOR_BLUE, am.stripes[2]);
}


// ------------------------------------------------------------------ hockey final / next / at-game / clock cards
static constexpr uint32_t HK_BEL = 0xC8102E;   // hockey.py BEL (200,16,46)
static constexpr uint32_t HK_MTL = 0xAF1E2D;   // hockey.py worst-case opponent (175,30,45)
static constexpr int64_t HK_NOW = 1796000000;  // arbitrary `now` for the countdown goldens

static HockeyState hkFinalState(int us, int opp, const char *abbr, uint32_t bg, const char *rec, const char *fin) {
  HockeyState s = hkState(us, opp, abbr, bg, "", "");
  s.state = GameState::Post;
  snprintf(s.usRec, sizeof s.usRec, "%s", rec);
  snprintf(s.fin, sizeof s.fin, "%s", fin);
  return s;
}

static void test_hk_final_a() {
  static Frame f;
  HockeyState s = hkFinalState(4, 3, "SEA", HK_SEA, "15-9-3", "OT");
  hkFinal(f, Team::Sabres, s, HkFinalLine::Status);
  assertFrameEquals(EXPECTED_hk_final_a, f, "hk_final_a");
}

static void test_hk_final_w() {
  static Frame f;
  HockeyState s = hkFinalState(4, 3, "SEA", HK_SEA, "15-9-3", "OT");
  hkFinal(f, Team::Sabres, s, HkFinalLine::Record);
  assertFrameEquals(EXPECTED_hk_final_w, f, "hk_final_w");
}

static void test_hk_final_l() {
  static Frame f;
  HockeyState s = hkFinalState(1, 4, "HFD", HK_HFD, "12-7-3", "");
  hkFinal(f, Team::Amerks, s, HkFinalLine::Record);
  assertFrameEquals(EXPECTED_hk_final_l, f, "hk_final_l");
}

static void test_hk_final_otl() {
  static Frame f;
  HockeyState s = hkFinalState(2, 3, "SEA", HK_SEA, "14-10-4", "OT");
  hkFinal(f, Team::Sabres, s, HkFinalLine::Record);
  assertFrameEquals(EXPECTED_hk_final_otl, f, "hk_final_otl");
}

// nextStart = HK_NOW + remaining, so the countdown shows `remaining` (days = remaining / 86400).
static HockeyState hkNextState(const char *abbr, uint32_t bg, bool home, int64_t remaining, const char *day,
                               const char *time) {
  HockeyState s;
  s.valid = true;
  s.state = GameState::Pre;
  s.hasNext = true;
  s.nextStart = HK_NOW + remaining;
  snprintf(s.nextAbbr, sizeof s.nextAbbr, "%s", abbr);
  s.nextBg = bg;
  s.nextHome = home;
  snprintf(s.nextDay, sizeof s.nextDay, "%s", day);
  snprintf(s.nextTime, sizeof s.nextTime, "%s", time);
  return s;
}

static void test_hk_next_sabres() {   // days=1: 1 day 1 h to go
  static Frame f;
  HockeyState s = hkNextState("SEA", HK_SEA, false, 86400 + 3600, "SUN 12/6", "8:00 PM");
  hkNext(f, Team::Sabres, s, HK_NOW, HkNextLine::Day);
  assertFrameEquals(EXPECTED_hk_next_sabres, f, "hk_next_sabres");
}

static void test_hk_next_sabres_worst() {   // days=12
  static Frame f;
  HockeyState s = hkNextState("MTL", HK_MTL, false, 12 * 86400 + 5000, "WED 12/16", "7:00 PM");
  hkNext(f, Team::Sabres, s, HK_NOW, HkNextLine::Day);
  assertFrameEquals(EXPECTED_hk_next_sabres_worst, f, "hk_next_sabres_worst");
}

static void test_hk_next_amerks_away() {   // days=6, third step "AWAY"
  static Frame f;
  HockeyState s = hkNextState("HFD", HK_HFD, false, 6 * 86400 + 5000, "FRI 12/11", "7:00 PM");
  hkNext(f, Team::Amerks, s, HK_NOW, HkNextLine::HomeAway);
  assertFrameEquals(EXPECTED_hk_next_amerks_away, f, "hk_next_amerks_away");
}

static void test_hk_next_amerks_home() {   // hms "3:22:10" = 12130 s, no "AT", third step "HOME"
  static Frame f;
  HockeyState s = hkNextState("BEL", HK_BEL, true, 3 * 3600 + 22 * 60 + 10, "FRI 12/11", "7:00 PM");
  hkNext(f, Team::Amerks, s, HK_NOW, HkNextLine::HomeAway);
  assertFrameEquals(EXPECTED_hk_next_amerks_home, f, "hk_next_amerks_home");
}

static void test_hk_gameday_sabres() {   // hms "5:14:09" = 18849 s
  static Frame f;
  HockeyState s = hkNextState("SEA", HK_SEA, false, 5 * 3600 + 14 * 60 + 9, "SUN 12/6", "8:00 PM");
  hkNext(f, Team::Sabres, s, HK_NOW, HkNextLine::GameDay);
  assertFrameEquals(EXPECTED_hk_gameday_sabres, f, "hk_gameday_sabres");
}

static void test_roc_at_game() {
  static Frame f;
  HockeyState s = hkState(0, 0, "BEL", HK_BEL, "", "");
  s.home = true;
  hkAtGame(f, Team::Amerks, s);
  assertFrameEquals(EXPECTED_roc_at_game, f, "roc_at_game");
}

static void test_roc_away_nofeed() {
  static Frame f;
  HockeyState s = hkState(0, 0, "HFD", HK_HFD, "", "");
  s.home = false;
  hkAtGame(f, Team::Amerks, s);
  assertFrameEquals(EXPECTED_roc_away_nofeed, f, "roc_away_nofeed");
}

static void test_clock_sabres() {   // 7:42 PM
  static Frame f;
  hkClockCard(f, Team::Sabres, 19, 42);
  assertFrameEquals(EXPECTED_clock_sabres, f, "clock_sabres");
}

static void test_clock_amerks() {
  static Frame f;
  hkClockCard(f, Team::Amerks, 19, 42);
  assertFrameEquals(EXPECTED_clock_amerks, f, "clock_amerks");
}

static void test_clock_bills_matches_offseason() {
  static Frame a, b;
  const int hm[][2] = {{19, 42}, {0, 5}, {12, 0}, {9, 30}};
  for (const auto &t : hm) {
    hkClockCard(a, Team::Bills, t[0], t[1]);
    screenOffseason(b, t[0], t[1]);
    TEST_ASSERT_EQUAL_MEMORY(b.rgb, a.rgb, sizeof a.rgb);
  }
}

static void test_hk_final_line_fit_rule() {
  static Frame f, ref;
  // Wider than 62 px: the prefix is dropped, the record alone in the same color.
  TEST_ASSERT_GREATER_THAN_INT(62, textWidth("OTL 114-110-14"));
  TEST_ASSERT_LESS_OR_EQUAL_INT(62, textWidth("114-110-14"));
  HockeyState s = hkFinalState(2, 3, "SEA", HK_SEA, "114-110-14", "SO");
  hkFinal(f, Team::Sabres, s, HkFinalLine::Record);
  ref.clear();
  drawTextCentered(ref, "114-110-14", 24, COLOR_AMBER);
  assertStatusLineEquals(ref, f);
  // A record that fits keeps its prefix.
  s = hkFinalState(4, 3, "SEA", HK_SEA, "15-9-3", "");
  hkFinal(f, Team::Sabres, s, HkFinalLine::Record);
  ref.clear();
  drawTextCentered(ref, "W 15-9-3", 24, COLOR_GREEN);
  assertStatusLineEquals(ref, f);
  // Empty record: WIN / LOSS / OT LOSS.
  s = hkFinalState(4, 3, "SEA", HK_SEA, "", "");
  hkFinal(f, Team::Sabres, s, HkFinalLine::Record);
  ref.clear();
  drawTextCentered(ref, "WIN", 24, COLOR_GREEN);
  assertStatusLineEquals(ref, f);
  s = hkFinalState(1, 3, "SEA", HK_SEA, "", "");
  hkFinal(f, Team::Sabres, s, HkFinalLine::Record);
  ref.clear();
  drawTextCentered(ref, "LOSS", 24, COLOR_GRAY);
  assertStatusLineEquals(ref, f);
  s = hkFinalState(1, 3, "SEA", HK_SEA, "", "SO");
  hkFinal(f, Team::Sabres, s, HkFinalLine::Record);
  ref.clear();
  drawTextCentered(ref, "OT LOSS", 24, COLOR_AMBER);
  assertStatusLineEquals(ref, f);
  // Status line: FINAL / FINAL OT / FINAL SO, always WHITE.
  const char *fins[][2] = {{"", "FINAL"}, {"OT", "FINAL OT"}, {"SO", "FINAL SO"}};
  for (const auto &p : fins) {
    s = hkFinalState(4, 3, "SEA", HK_SEA, "15-9-3", p[0]);
    hkFinal(f, Team::Sabres, s, HkFinalLine::Status);
    ref.clear();
    drawTextCentered(ref, p[1], 24, COLOR_WHITE);
    assertStatusLineEquals(ref, f);
  }
}

// Every pixel of `ref` inside the rectangle must equal `f` there.
static void assertRegionEquals(const Frame &ref, const Frame &f, int x0, int y0, int x1, int y1) {
  for (int y = y0; y <= y1; y++)
    for (int x = x0; x <= x1; x++) TEST_ASSERT_EQUAL_UINT32(ref.get(x, y), f.get(x, y));
}

static void test_hk_next_edges() {
  static Frame f, ref;
  // A label wider than 41 px drops "AT ".
  TEST_ASSERT_GREATER_THAN_INT(41, textWidth("AT WWWWW"));
  TEST_ASSERT_LESS_OR_EQUAL_INT(41, textWidth("WWWWW"));
  HockeyState s = hkNextState("WWWWW", HK_SEA, false, 2 * 86400, "SUN 12/6", "8:00 PM");
  hkNext(f, Team::Sabres, s, HK_NOW, HkNextLine::Day);
  ref.clear();
  ref.rect(21, 0, 63, 9, dimColor(HK_SEA, 0.175));   // light colour: half dim
  drawTextCentered(ref, "WWWWW", 1, COLOR_WHITE, FONT_B8, 1, 42);
  assertRegionEquals(ref, f, 21, 0, 63, 9);
  // "AT MTL" (37 px) keeps its prefix.
  TEST_ASSERT_LESS_OR_EQUAL_INT(41, textWidth("AT MTL"));
  s = hkNextState("MTL", HK_MTL, false, 2 * 86400, "SUN 12/6", "8:00 PM");
  hkNext(f, Team::Sabres, s, HK_NOW, HkNextLine::Day);
  ref.clear();
  ref.rect(21, 0, 63, 9, dimColor(HK_MTL, 0.35));
  drawTextCentered(ref, "AT MTL", 1, COLOR_WHITE, FONT_B8, 1, 42);
  assertRegionEquals(ref, f, 21, 0, 63, 9);
  // Time step is YELLOW; a start in the past clamps to 0:00:00.
  s = hkNextState("SEA", HK_SEA, false, -50, "SUN 12/6", "8:00 PM");
  hkNext(f, Team::Sabres, s, HK_NOW, HkNextLine::Time);
  ref.clear();
  drawTextCentered(ref, "8:00 PM", 24, COLOR_YELLOW);
  assertStatusLineEquals(ref, f);
  const TextPart zero[1] = {{"0:00:00", &FONT_B12, COLOR_YELLOW, 0}};
  ref.clear();
  drawGroup(ref, zero, 1, 22);
  assertRegionEquals(ref, f, 0, 11, 63, 22);
  // Unknown start: no countdown at all.
  s.nextStart = 0;
  hkNext(f, Team::Sabres, s, HK_NOW, HkNextLine::Time);
  ref.clear();
  assertRegionEquals(ref, f, 0, 11, 63, 22);
}

// ------------------------------------------------------------------ hockey goal / win animations
// hockey.py goal_anim tails: hk_live(t, opp, opp_bg, us, them, line="alt", alt=scorer, alt_col=t["text"]).
static HockeyState hkGoalTailState(Team t) {
  HockeyState s = t == Team::Sabres ? hkState(4, 2, "SEA", HK_SEA, "2ND", "8:42") : hkState(3, 1, "HFD", HK_HFD, "2ND", "8:42");
  snprintf(s.who, sizeof s.who, "%s", t == Team::Sabres ? "THOMPSON" : "ROSEN");
  return s;
}

// hockey.py win_anim tail: hk_final(t, 4, 2, "W 15-9-3", GRN) against the default opponent SEA, for both teams.
static HockeyState hkWinTailState() { return hkFinalState(4, 2, "SEA", HK_SEA, "15-9-3", ""); }

// Every GIF frame of the four hockey animations: the baked frames byte-exactly with the GIF's durations, the last
// frame drawn by renderHockeyAnimTail from the hockey.py inputs.
static void test_hk_anims_match_gifs() {
  static Frame f, want;
  TEST_ASSERT_EQUAL(4, EXP_HK_ANIM_COUNT);
  const struct { AnimId id; Team team; AnimTail tail; const uint8_t *last; } cases[] = {
      {AnimId::HockeyGoal, Team::Sabres, AnimTail::HockeyGoal, EXPECTED_goal_sabres_last},
      {AnimId::HockeyGoal, Team::Amerks, AnimTail::HockeyGoal, EXPECTED_goal_amerks_last},
      {AnimId::HockeyWin, Team::Sabres, AnimTail::HockeyWin, EXPECTED_win_sabres_last},
      {AnimId::HockeyWin, Team::Amerks, AnimTail::HockeyWin, EXPECTED_win_amerks_last}};
  for (int a = 0; a < EXP_HK_ANIM_COUNT; a++) {
    const ExpAnim &e = EXP_HK_ANIMS[a];
    const Anim *an = animFor(cases[a].id, cases[a].team);
    TEST_ASSERT_NOT_NULL_MESSAGE(an, e.name);
    TEST_ASSERT_EQUAL_STRING(e.name, an->name);
    TEST_ASSERT_EQUAL_PTR(hockeyAnim(cases[a].team, cases[a].tail == AnimTail::HockeyWin), an);
    TEST_ASSERT_EQUAL_MESSAGE(cases[a].tail, an->tail, e.name);
    TEST_ASSERT_EQUAL_MESSAGE(e.frameCount, an->frameCount, e.name);
    TEST_ASSERT_EQUAL_MESSAGE(e.tailMs, an->tailMs, e.name);
    uint32_t sum = 0;
    for (int i = 0; i < e.frameCount; i++) {
      char label[64];
      snprintf(label, sizeof label, "%s frame %d", e.name, i);
      TEST_ASSERT_EQUAL_MESSAGE(e.frames[i].ms, an->frames[i].ms, label);
      sum += e.frames[i].ms;
      for (int p = 0; p < FRAME_W * FRAME_H; p++) {
        const int idx = expIndex(e.frames[i].px[p]);
        TEST_ASSERT_TRUE_MESSAGE(idx >= 0 && idx < e.paletteSize, label);
        want.rgb[p * 3] = rgbR(e.palette[idx]);
        want.rgb[p * 3 + 1] = rgbG(e.palette[idx]);
        want.rgb[p * 3 + 2] = rgbB(e.palette[idx]);
      }
      f.clear(0xFF00FF);
      TEST_ASSERT_TRUE_MESSAGE(animDecodeFrame(*an, i, f), label);
      assertFrameEquals(want.rgb, f, label);
    }
    TEST_ASSERT_EQUAL_UINT32(sum, animBakedMs(*an));
    TEST_ASSERT_EQUAL_UINT32(sum + e.tailMs, animTotalMs(*an));
    const HockeyState s = cases[a].tail == AnimTail::HockeyGoal ? hkGoalTailState(cases[a].team) : hkWinTailState();
    f.clear(0xFF00FF);
    renderHockeyAnimTail(f, cases[a].id, cases[a].team, s);
    char label[64];
    snprintf(label, sizeof label, "%s tail", e.name);
    assertFrameEquals(cases[a].last, f, label);
  }
  // SPEC 5.3: goal ~6 s (3 s tail), win ~4.5 s (2 s tail).
  TEST_ASSERT_EQUAL(HK_GOAL_TAIL_MS, animFor(AnimId::HockeyGoal, Team::Sabres)->tailMs);
  TEST_ASSERT_EQUAL(3000, HK_GOAL_TAIL_MS);
  TEST_ASSERT_EQUAL(5000, HK_GOAL_TAIL_UNFEATURED_MS);
  TEST_ASSERT_EQUAL(HK_WIN_TAIL_MS, animFor(AnimId::HockeyWin, Team::Amerks)->tailMs);
  TEST_ASSERT_EQUAL(2000, HK_WIN_TAIL_MS);
  TEST_ASSERT_EQUAL_UINT32(6000, animTotalMs(*animFor(AnimId::HockeyGoal, Team::Sabres)));
  TEST_ASSERT_EQUAL_UINT32(6000, animTotalMs(*animFor(AnimId::HockeyGoal, Team::Amerks)));
  TEST_ASSERT_EQUAL_UINT32(4520, animTotalMs(*animFor(AnimId::HockeyWin, Team::Sabres)));
  TEST_ASSERT_EQUAL_UINT32(4520, animTotalMs(*animFor(AnimId::HockeyWin, Team::Amerks)));
  TEST_ASSERT_EQUAL_UINT32(8000, animTotalMs(*animFor(AnimId::HockeyGoal, Team::Sabres), HK_GOAL_TAIL_UNFEATURED_MS));
}

// The tails follow the real state; the scorer line falls back to period + clock per hkScorerText.
static void test_hk_anim_tails_follow_state() {
  static Frame f, ref;
  HockeyState s = hkGoalTailState(Team::Sabres);
  s.usScore = 5;
  renderHockeyAnimTail(f, AnimId::HockeyGoal, Team::Sabres, s);
  hkLive(ref, Team::Sabres, s, HkLine::Alt, "THOMPSON", catalog(Team::Sabres).text);
  assertFrameEquals(ref.rgb, f, "goal tail follows score");
  snprintf(s.who, sizeof s.who, "%s", "SAMUELSSON");   // 10 chars but fits: shown as is (hk_scorer_long)
  renderHockeyAnimTail(f, AnimId::HockeyGoal, Team::Sabres, s);
  hkLive(ref, Team::Sabres, s, HkLine::Alt, "SAMUELSSON", catalog(Team::Sabres).text);
  assertFrameEquals(ref.rgb, f, "goal tail long name");
  snprintf(s.who, sizeof s.who, "%s", "VANDERMEERSCHEN");   // too wide, no hyphen: period + clock
  char buf[24];
  TEST_ASSERT_FALSE(hkScorerText(s.who, buf, sizeof buf));
  renderHockeyAnimTail(f, AnimId::HockeyGoal, Team::Sabres, s);
  hkLive(ref, Team::Sabres, s, HkLine::Clock, "", 0);
  assertFrameEquals(ref.rgb, f, "goal tail clock fallback");
  s.who[0] = 0;   // no scorer (ESPN fallback): period + clock
  renderHockeyAnimTail(f, AnimId::HockeyGoal, Team::Sabres, s);
  assertFrameEquals(ref.rgb, f, "goal tail without scorer");
  HockeyState a = hkGoalTailState(Team::Amerks);
  renderHockeyAnimTail(f, AnimId::HockeyGoal, Team::Amerks, a);
  hkLive(ref, Team::Amerks, a, HkLine::Alt, "ROSEN", catalog(Team::Amerks).text);
  assertFrameEquals(ref.rgb, f, "amerks goal tail in white lettering");
  HockeyState w = hkWinTailState();
  w.usScore = 6;
  snprintf(w.usRec, sizeof w.usRec, "%s", "16-9-3");
  renderHockeyAnimTail(f, AnimId::HockeyWin, Team::Sabres, w);
  hkFinal(ref, Team::Sabres, w, HkFinalLine::Record);
  assertFrameEquals(ref.rgb, f, "win tail follows state");
  // A Bills id draws nothing hockey-specific: the frame is left as it was.
  f.clear(0x123456);
  renderHockeyAnimTail(f, AnimId::Touchdown, Team::Sabres, w);
  renderHockeyAnimTail(f, AnimId::None, Team::Sabres, w);
  TEST_ASSERT_EQUAL_HEX32(0x123456, f.get(10, 10));
}

static void test_anim_for_hockey() {
  TEST_ASSERT_EQUAL(AnimId::HockeyGoal, animForHockey(Team::Sabres, "GOAL"));
  TEST_ASSERT_EQUAL(AnimId::HockeyGoal, animForHockey(Team::Amerks, "GOAL"));
  TEST_ASSERT_EQUAL(AnimId::HockeyWin, animForHockey(Team::Sabres, "WIN"));
  TEST_ASSERT_EQUAL(AnimId::HockeyWin, animForHockey(Team::Amerks, "WIN"));
  TEST_ASSERT_EQUAL(AnimId::None, animForHockey(Team::Sabres, ""));
  TEST_ASSERT_EQUAL(AnimId::None, animForHockey(Team::Sabres, nullptr));
  TEST_ASSERT_EQUAL(AnimId::None, animForHockey(Team::Amerks, "TD"));
  TEST_ASSERT_EQUAL(AnimId::None, animForHockey(Team::Amerks, "goal"));
  TEST_ASSERT_EQUAL(AnimId::None, animForHockey(Team::Bills, "GOAL"));   // Bills events go through animForEvent
  TEST_ASSERT_EQUAL(AnimId::None, animForHockey(Team::Bills, "WIN"));
  // The Bills ids and table are untouched; the hockey ids follow them.
  TEST_ASSERT_EQUAL(9, ANIM_TABLE_COUNT);
  TEST_ASSERT_EQUAL(ANIM_TABLE_COUNT, (int)AnimId::HockeyGoal);
  for (int i = 0; i < ANIM_TABLE_COUNT; i++) TEST_ASSERT_EQUAL_PTR(ANIM_TABLE[i], animFor((AnimId)i));
  for (Team t : {Team::Sabres, Team::Amerks}) {
    TEST_ASSERT_EQUAL_PTR(hockeyAnim(t, false), animFor(AnimId::HockeyGoal, t));
    TEST_ASSERT_EQUAL_PTR(hockeyAnim(t, true), animFor(AnimId::HockeyWin, t));
  }
  TEST_ASSERT_NULL(animFor(AnimId::HockeyGoal));   // a hockey id alone names nothing
  TEST_ASSERT_NULL(animFor(AnimId::HockeyWin, Team::Bills));
  TEST_ASSERT_NULL(animFor((AnimId)((int)AnimId::HockeyWin + 1), Team::Sabres));
}

// Goal tail 3 s by default; the caller can stretch it to 5 s (not featured). Other animations ignore the override.
static void test_hk_anim_tail_override_timeline() {
  static Frame f;
  const Anim *g = animFor(AnimId::HockeyGoal, Team::Sabres);
  const uint32_t baked = animBakedMs(*g);
  TEST_ASSERT_EQUAL_UINT32(3000, baked);
  EventQueue p(nullptr);
  p.playDirect(AnimId::HockeyGoal, 1000, 0, Team::Sabres);
  TEST_ASSERT_EQUAL(0, p.position(1000).frame);
  TEST_ASSERT_TRUE(p.position(1000 + baked - 1).active);
  TEST_ASSERT_FALSE(p.position(1000 + baked - 1).tail);
  TEST_ASSERT_TRUE(p.position(1000 + baked).tail);
  TEST_ASSERT_TRUE(p.position(1000 + 5999).tail);
  TEST_ASSERT_FALSE(p.position(1000 + 6000).active);
  p.update(0, 1000 + 5999);
  TEST_ASSERT_TRUE(p.active());
  p.update(0, 1000 + 6000);
  TEST_ASSERT_FALSE(p.active());

  p.playDirect(AnimId::HockeyGoal, 0, HK_GOAL_TAIL_UNFEATURED_MS, Team::Amerks);
  TEST_ASSERT_TRUE(p.position(6000).tail);
  TEST_ASSERT_TRUE(p.position(7999).tail);
  TEST_ASSERT_FALSE(p.position(8000).active);
  p.update(0, 7999);
  TEST_ASSERT_TRUE(p.active());
  p.update(0, 8000);
  TEST_ASSERT_FALSE(p.active());

  // A later playDirect without an override is back to the animation's own tail.
  p.playDirect(AnimId::HockeyGoal, 0, 0, Team::Amerks);
  TEST_ASSERT_FALSE(p.position(6000).active);
  // Win: 2 s tail.
  p.playDirect(AnimId::HockeyWin, 0, 0, Team::Sabres);
  TEST_ASSERT_TRUE(p.position(4519).tail);
  TEST_ASSERT_FALSE(p.position(4520).active);
  // No tail to stretch: the override is ignored.
  p.playDirect(AnimId::Safety, 0, 5000);
  TEST_ASSERT_FALSE(p.position(animTotalMs(*animFor(AnimId::Safety))).active);

  // Whole timeline renders for every hockey animation.
  for (int i = 0; i < 4; i++) {
    const AnimId id = i / 2 ? AnimId::HockeyWin : AnimId::HockeyGoal;
    const Team t = i % 2 ? Team::Amerks : Team::Sabres;
    const HockeyState s = animFor(id, t)->tail == AnimTail::HockeyGoal ? hkGoalTailState(t) : hkWinTailState();
    EventQueue q(nullptr);
    q.playDirect(id, 0, 0, t);
    const uint32_t total = animTotalMs(*animFor(id, t));
    for (uint32_t ms = 0; ms < total; ms += 20) {
      const AnimPos pos = q.position(ms);
      TEST_ASSERT_TRUE(pos.active);
      TEST_ASSERT_EQUAL(id, pos.anim);
      TEST_ASSERT_TRUE(pos.team == t);
      if (pos.tail) renderHockeyAnimTail(f, pos.anim, t, s);
      else TEST_ASSERT_TRUE(animDecodeFrame(*animFor(pos.anim, pos.team), pos.frame, f));
    }
    TEST_ASSERT_FALSE(q.position(total).active);
  }
}

// ------------------------------------------------------------------ hockey demo loop
// Every golden-tested hockey still and animation appears in the demo step table exactly once, and the demo sample
// draws the same pixels as the golden (the demo mirrors the golden-test inputs).
static void test_demo_covers_every_hockey_screen() {
  static Frame f;
  struct Still { const char *name; const uint8_t *px; };
  const Still stills[] = {
      {"hk_live_sabres", EXPECTED_hk_live_sabres}, {"hk_live_amerks", EXPECTED_hk_live_amerks},
      {"hk_live_amerks_worst", EXPECTED_hk_live_amerks_worst}, {"hk_live_amerks_2digit", EXPECTED_hk_live_amerks_2digit},
      {"hk_pp_us_clock", EXPECTED_hk_pp_us_clock}, {"hk_pp_us_alt", EXPECTED_hk_pp_us_alt},
      {"hk_pk_alt", EXPECTED_hk_pk_alt}, {"hk_pp_amerks_alt", EXPECTED_hk_pp_amerks_alt},           {"hk_pp_noclock", EXPECTED_hk_pp_noclock},
      {"hk_int_end", EXPECTED_hk_int_end},         {"hk_int_clock", EXPECTED_hk_int_clock},
      {"hk_sum_period", EXPECTED_hk_sum_period},   {"hk_sum_game", EXPECTED_hk_sum_game},
      {"hk_sum_period_goals", EXPECTED_hk_sum_period_goals},
      {"hk_sum_game_roc", EXPECTED_hk_sum_game_roc},
      {"hk_shootout", EXPECTED_hk_shootout},       {"hk_ot", EXPECTED_hk_ot},
      {"hk_scorer", EXPECTED_hk_scorer},           {"hk_scorer_long", EXPECTED_hk_scorer_long},
      {"hk_opp_goal", EXPECTED_hk_opp_goal},       {"hk_final_a", EXPECTED_hk_final_a},
      {"hk_final_w", EXPECTED_hk_final_w},         {"hk_final_l", EXPECTED_hk_final_l},
      {"hk_final_otl", EXPECTED_hk_final_otl},     {"hk_next_sabres", EXPECTED_hk_next_sabres},
      {"hk_next_sabres_worst", EXPECTED_hk_next_sabres_worst},
      {"hk_next_amerks_away", EXPECTED_hk_next_amerks_away},
      {"hk_next_amerks_home", EXPECTED_hk_next_amerks_home},
      {"hk_gameday_sabres", EXPECTED_hk_gameday_sabres},
      {"roc_at_game", EXPECTED_roc_at_game},       {"roc_away_nofeed", EXPECTED_roc_away_nofeed},
      {"clock_sabres", EXPECTED_clock_sabres},     {"clock_amerks", EXPECTED_clock_amerks}};
  struct Anim4 { const char *name; AnimId id; Team team; const uint8_t *last; };
  const Anim4 anims[] = {
      {"goal_sabres", AnimId::HockeyGoal, Team::Sabres, EXPECTED_goal_sabres_last},
      {"goal_amerks", AnimId::HockeyGoal, Team::Amerks, EXPECTED_goal_amerks_last},
      {"win_sabres", AnimId::HockeyWin, Team::Sabres, EXPECTED_win_sabres_last},
      {"win_amerks", AnimId::HockeyWin, Team::Amerks, EXPECTED_win_amerks_last}};
  const int nStills = (int)(sizeof stills / sizeof stills[0]);
  const int nAnims = (int)(sizeof anims / sizeof anims[0]);

  int hockeySteps = 0, firstHockey = -1;
  for (int i = 0; i < demoStepCount(); i++) {
    if (!demoStepIsHockey(demoStep(i))) {
      TEST_ASSERT_EQUAL_MESSAGE(-1, firstHockey, "Bills steps all come before the hockey steps");
      continue;
    }
    if (firstHockey < 0) firstHockey = i;
    hockeySteps++;
  }
  TEST_ASSERT_EQUAL_MESSAGE(nStills + nAnims, hockeySteps, "no hockey step beyond the golden-tested ones");
  TEST_ASSERT_GREATER_THAN(0, firstHockey);   // the Bills steps are still there, unchanged, first

  for (int k = 0; k < nStills; k++) {
    int found = 0;
    for (int i = 0; i < demoStepCount(); i++) {
      const DemoStep &st = demoStep(i);
      if (strcmp(st.name, stills[k].name)) continue;
      found++;
      TEST_ASSERT_EQUAL_MESSAGE(firstHockey + k, i, stills[k].name);   // hockey.py / sheet order
      TEST_ASSERT_TRUE_MESSAGE(demoStepIsHockey(st), stills[k].name);
      TEST_ASSERT_TRUE_MESSAGE(st.anim == AnimId::None, stills[k].name);
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(4000, st.ms, stills[k].name);
      f.clear(0xFF00FF);
      demoRenderHockey(f, st, 0);
      assertFrameEquals(stills[k].px, f, stills[k].name);
      for (uint32_t t = 1000; t < 4000; t += 1000) demoRenderHockey(f, st, t);   // the ticking never crashes
    }
    TEST_ASSERT_EQUAL_MESSAGE(1, found, stills[k].name);
    TEST_ASSERT_EQUAL(firstHockey + k, demoFindStep(stills[k].name));
  }
  for (int k = 0; k < nAnims; k++) {
    int found = 0;
    for (int i = 0; i < demoStepCount(); i++) {
      const DemoStep &st = demoStep(i);
      if (strcmp(st.name, anims[k].name)) continue;
      found++;
      TEST_ASSERT_EQUAL_MESSAGE(firstHockey + nStills + k, i, anims[k].name);
      TEST_ASSERT_TRUE_MESSAGE(demoStepIsHockey(st), anims[k].name);
      TEST_ASSERT_TRUE_MESSAGE(st.anim == anims[k].id, anims[k].name);
      TEST_ASSERT_TRUE_MESSAGE(demoStepTeam(st) == anims[k].team, anims[k].name);
      TEST_ASSERT_NOT_NULL_MESSAGE(animFor(st.anim, demoStepTeam(st)), anims[k].name);
      HockeyState h;
      demoPrepareHockey(st, h);
      f.clear(0xFF00FF);
      renderHockeyAnimTail(f, st.anim, demoStepTeam(st), h);
      assertFrameEquals(anims[k].last, f, anims[k].name);
    }
    TEST_ASSERT_EQUAL_MESSAGE(1, found, anims[k].name);
  }
}

static void test_demo_find_step_and_teams() {
  TEST_ASSERT_EQUAL(0, demoFindStep("live"));
  TEST_ASSERT_EQUAL(0, demoFindStep("LIVE"));
  TEST_ASSERT_GREATER_OR_EQUAL(0, demoFindStep("Next Game < 24 H"));
  TEST_ASSERT_EQUAL(-1, demoFindStep("nope"));
  TEST_ASSERT_EQUAL(-1, demoFindStep(""));
  TEST_ASSERT_EQUAL(-1, demoFindStep(nullptr));
  TEST_ASSERT_EQUAL(-1, demoFindStep("goal_sabre"));   // exact match only
  for (int i = 0; i < demoStepCount(); i++) {          // names are unique, so a jump lands on one step
    TEST_ASSERT_EQUAL_MESSAGE(i, demoFindStep(demoStep(i).name), demoStep(i).name);
    if (!demoStepIsHockey(demoStep(i))) TEST_ASSERT_TRUE(demoStepTeam(demoStep(i)) == Team::Bills);
  }
  TEST_ASSERT_TRUE(demoStepTeam(demoStep(demoFindStep("hk_live_sabres"))) == Team::Sabres);
  TEST_ASSERT_TRUE(demoStepTeam(demoStep(demoFindStep("hk_live_amerks"))) == Team::Amerks);
}

// Task 4.4 review: the Bills tail renderer must never draw a Bills screen for a hockey tail kind.
static void test_render_anim_tail_ignores_hockey_tails() {
  static Frame f;
  const BillsState td = tdState();
  SelectInput in;
  in.now = 1796000000;
  for (AnimTail tail : {AnimTail::HockeyGoal, AnimTail::HockeyWin}) {
    f.clear(0x123456);
    renderAnimTail(f, tail, td, in);
    for (int p = 0; p < FRAME_W * FRAME_H; p++) {
      TEST_ASSERT_EQUAL_UINT8(0x12, f.rgb[p * 3]);
      TEST_ASSERT_EQUAL_UINT8(0x34, f.rgb[p * 3 + 1]);
      TEST_ASSERT_EQUAL_UINT8(0x56, f.rgb[p * 3 + 2]);
    }
  }
  f.clear(0x123456);   // control: the Bills tail kinds still draw
  renderAnimTail(f, AnimTail::Live, td, in);
  TEST_ASSERT_NOT_EQUAL_UINT8(0x12, f.rgb[0]);
}

// renderAnimPos (what main.cpp's drawAnimation calls): a hockey tail comes from the HockeyState and the animation's
// own team, never from the Bills state; Bills tails and baked frames are unchanged.
static void test_render_anim_pos_hockey_vs_bills() {
  static Frame f, ref, bills;
  const BillsState td = tdState();
  SelectInput in;
  in.now = 1796000000;
  HockeyState g = hkGoalTailState(Team::Amerks);
  HockeyState w = hkWinTailState();
  AnimPos pos;
  pos.active = true;
  pos.tail = true;

  pos.anim = AnimId::HockeyGoal;
  pos.team = Team::Amerks;
  renderAnimPos(f, pos, td, in, g);
  renderHockeyAnimTail(ref, AnimId::HockeyGoal, Team::Amerks, g);
  assertFrameEquals(ref.rgb, f, "goal tail = hockey tail, Amerks");
  pos.anim = AnimId::HockeyGoal;
  pos.team = Team::Sabres;   // same state, the other team: the team comes from the position
  renderAnimPos(f, pos, td, in, g);
  renderHockeyAnimTail(ref, AnimId::HockeyGoal, Team::Sabres, g);
  assertFrameEquals(ref.rgb, f, "goal tail = hockey tail, Sabres");
  pos.anim = AnimId::HockeyWin;
  pos.team = Team::Sabres;
  renderAnimPos(f, pos, td, in, w);
  renderHockeyAnimTail(ref, AnimId::HockeyWin, Team::Sabres, w);
  assertFrameEquals(ref.rgb, f, "win tail = hockey tail");
  renderScreen(bills, chooseScreen(td, in), td, in);
  TEST_ASSERT_TRUE(memcmp(bills.rgb, f.rgb, sizeof f.rgb) != 0);   // not the Bills screen

  pos.anim = AnimId::Touchdown;   // Bills tail: unchanged path
  renderAnimPos(f, pos, td, in, g);
  renderAnimTail(ref, animFor(AnimId::Touchdown)->tail, td, in);
  assertFrameEquals(ref.rgb, f, "bills tail");

  pos.tail = false;   // baked frame
  pos.frame = 0;
  pos.anim = AnimId::HockeyGoal;
  pos.team = Team::Sabres;
  renderAnimPos(f, pos, td, in, g);
  TEST_ASSERT_TRUE(animDecodeFrame(*animFor(AnimId::HockeyGoal, Team::Sabres), 0, ref));
  assertFrameEquals(ref.rgb, f, "baked frame");

  pos.active = false;   // inactive: blank, no crash
  f.clear(0x111111);
  renderAnimPos(f, pos, td, in, g);
  TEST_ASSERT_EQUAL_UINT8(0, f.rgb[0]);
}

// ------------------------------------------------------------------ Phase 5.1: order/stale and per-team merge
static BoardState parseLit(const char *json) {
  BoardState b;
  TEST_ASSERT_TRUE_MESSAGE(parseBoardAll(json, strlen(json), b), json);
  return b;
}

void test_board_order_parsed_and_defaulted() {
  BoardState b = parseLit(R"({"order":["sabres","roc","bills"],"sabres":{"state":"none"}})");
  TEST_ASSERT_EQUAL((int)Team::Sabres, (int)b.blocks[0].team);
  TEST_ASSERT_EQUAL((int)Team::Amerks, (int)b.blocks[1].team);
  TEST_ASSERT_EQUAL((int)Team::Bills, (int)b.blocks[2].team);
  TEST_ASSERT_FALSE(b.stale);
  b = parseLit(R"({"order":["roc","roc","x"],"sabres":{"state":"none"}})");
  TEST_ASSERT_EQUAL((int)Team::Amerks, (int)b.blocks[0].team);
  TEST_ASSERT_EQUAL((int)Team::Bills, (int)b.blocks[1].team);
  TEST_ASSERT_EQUAL((int)Team::Sabres, (int)b.blocks[2].team);
  b = parseLit(R"({"sabres":{"state":"none"}})");
  TEST_ASSERT_EQUAL((int)Team::Amerks, (int)b.blocks[0].team);
  TEST_ASSERT_EQUAL((int)Team::Bills, (int)b.blocks[1].team);
  TEST_ASSERT_EQUAL((int)Team::Sabres, (int)b.blocks[2].team);
  b = parseLit(R"({"order":"bills","sabres":{"state":"none"}})");
  TEST_ASSERT_EQUAL((int)Team::Amerks, (int)b.blocks[0].team);
  b = parseLit(R"({"stale":true,"sabres":{"state":"none"}})");
  TEST_ASSERT_TRUE(b.stale);
}

void test_board_all_equals_parse_board_for_every_fixture() {
  int n = 0;
  for (int i = 0; i < BOARD_CASE_COUNT; i++) {
    const char *j = BOARD_CASES[i].json;
    if (strncmp(BOARD_CASES[i].name, "board-", 6)) continue;
    n++;
    BillsState a;
    BoardState all;
    TEST_ASSERT_TRUE_MESSAGE(parseBoard(j, strlen(j), a), BOARD_CASES[i].name);
    TEST_ASSERT_TRUE_MESSAGE(parseBoardAll(j, strlen(j), all), BOARD_CASES[i].name);
    const BillsState &c = BILLS(all);
    const char *m = BOARD_CASES[i].name;
    TEST_ASSERT_EQUAL_MESSAGE(a.valid, c.valid, m);
    TEST_ASSERT_EQUAL_MESSAGE((int)a.state, (int)c.state, m);
    TEST_ASSERT_EQUAL_MESSAGE(a.bufScore, c.bufScore, m);
    TEST_ASSERT_EQUAL_MESSAGE(a.bufTo, c.bufTo, m);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.bufRec, c.bufRec, m);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.oppAbbr, c.oppAbbr, m);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.oppName, c.oppName, m);
    TEST_ASSERT_EQUAL_MESSAGE(a.oppScore, c.oppScore, m);
    TEST_ASSERT_EQUAL_MESSAGE(a.oppTo, c.oppTo, m);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(a.oppBg, c.oppBg, m);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(a.oppFg, c.oppFg, m);
    TEST_ASSERT_EQUAL_MESSAGE(a.home, c.home, m);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.q, c.q, m);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.clock, c.clock, m);
    TEST_ASSERT_EQUAL_MESSAGE((int)a.poss, (int)c.poss, m);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.dd, c.dd, m);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.spot, c.spot, m);
    TEST_ASSERT_EQUAL_MESSAGE(a.redzone, c.redzone, m);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.eventId, c.eventId, m);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.eventType, c.eventType, m);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.eventKind, c.eventKind, m);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.nextDay, c.nextDay, m);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.nextTime, c.nextTime, m);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.nextOpp, c.nextOpp, m);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.nextTv, c.nextTv, m);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(a.nextRound, c.nextRound, m);
    TEST_ASSERT_EQUAL_INT64_MESSAGE(a.nextKickoff, c.nextKickoff, m);
    TEST_ASSERT_EQUAL_MESSAGE(a.poll, c.poll, m);
    TEST_ASSERT_EQUAL_INT64_MESSAGE(a.ts, c.ts, m);
    TEST_ASSERT_EQUAL_MESSAGE(a.stale, c.stale, m);
  }
  TEST_ASSERT_EQUAL(BOARD_CASE_COUNT, n);
}

static const char *SABRES_LIVE = R"({"state":"in","detail":true,"home":true,"us":{"score":2},"opp":{"abbr":"BOS","score":1},"per":"2ND","clock":"8:00"})";
static const char *SABRES_EMPTY = R"({"state":"none","poll":60})";
static const char *SABRES_PRE_7H_AGO = R"({"state":"pre","next":{"start":1000000,"day":"X","time":"1","home":true,"abbr":"BOS"}})";
static const char *SABRES_PRE_FUTURE = R"({"state":"pre","next":{"start":2000000,"day":"X","time":"1","home":true,"abbr":"BOS"}})";

static BoardState sabresBody(const char *block, const char *extra = "") {
  char buf[900];
  snprintf(buf, sizeof buf, R"({"ts":5,"poll":20,%s"sabres":%s})", extra, block);
  return parseLit(buf);
}

static KeptBoard keptWithSabres(const char *block, uint32_t nowMs = 1000, int64_t now = 1500000) {
  static KeptBoard k;
  k = KeptBoard();
  BoardState f = sabresBody(block);
  TEST_ASSERT_TRUE(SABRES(f).valid);
  mergeBoard(k, f, nowMs, now);
  return k;
}

void test_merge_empty_block_keeps_live_sabres() {
  KeptBoard k = keptWithSabres(SABRES_LIVE);
  TEST_ASSERT_EQUAL(1000, (int)freshOf(k, Team::Sabres));
  mergeBoard(k, sabresBody(SABRES_EMPTY), 61000, 1500060);
  TEST_ASSERT_EQUAL((int)GameState::In, (int)SABRES(k.b).state);
  TEST_ASSERT_EQUAL(2, SABRES(k.b).usScore);
  TEST_ASSERT_EQUAL(1, SABRES(k.b).oppScore);
  TEST_ASSERT_EQUAL(1000, (int)freshOf(k, Team::Sabres));
  TEST_ASSERT_EQUAL(61000, (int)emptySinceOf(k, Team::Sabres));
}

void test_merge_empty_block_accepted_after_6h() {
  KeptBoard k = keptWithSabres(SABRES_LIVE);
  mergeBoard(k, sabresBody(SABRES_EMPTY), 61000, 1500060);
  mergeBoard(k, sabresBody(SABRES_EMPTY), 61000 + EMPTY_ACCEPT_MS - 1, 1500060);
  TEST_ASSERT_EQUAL((int)GameState::In, (int)SABRES(k.b).state);
  mergeBoard(k, sabresBody(SABRES_EMPTY), 61000 + EMPTY_ACCEPT_MS, 1500060);
  TEST_ASSERT_EQUAL((int)GameState::None, (int)SABRES(k.b).state);
  TEST_ASSERT_EQUAL((int)(61000 + EMPTY_ACCEPT_MS), (int)freshOf(k, Team::Sabres));
  TEST_ASSERT_EQUAL(0, (int)emptySinceOf(k, Team::Sabres));
}

void test_merge_non_empty_block_resets_empty_run() {
  KeptBoard k = keptWithSabres(SABRES_LIVE);
  mergeBoard(k, sabresBody(SABRES_EMPTY), 61000, 1500060);
  mergeBoard(k, sabresBody(SABRES_LIVE), 121000, 1500120);
  TEST_ASSERT_EQUAL(0, (int)emptySinceOf(k, Team::Sabres));
  TEST_ASSERT_EQUAL(121000, (int)freshOf(k, Team::Sabres));
}

void test_merge_empty_block_accepted_when_kept_is_over() {
  // kept pre, next start 1000000; now = 1000000 + 7 h
  KeptBoard k = keptWithSabres(SABRES_PRE_7H_AGO, 1000, 1000000 - 100);
  TEST_ASSERT_EQUAL((int)GameState::Pre, (int)SABRES(k.b).state);
  mergeBoard(k, sabresBody(SABRES_EMPTY), 2000, 1000000 + 7 * 3600);
  TEST_ASSERT_EQUAL((int)GameState::None, (int)SABRES(k.b).state);
  // not yet over: only 1 h past the start
  k = keptWithSabres(SABRES_PRE_7H_AGO, 1000, 1000000 - 100);
  mergeBoard(k, sabresBody(SABRES_EMPTY), 2000, 1000000 + 3600);
  TEST_ASSERT_EQUAL((int)GameState::Pre, (int)SABRES(k.b).state);
  // kept pre with a future game is not over
  k = keptWithSabres(SABRES_PRE_FUTURE, 1000, 1000000);
  mergeBoard(k, sabresBody(SABRES_EMPTY), 2000, 1000000);
  TEST_ASSERT_EQUAL((int)GameState::Pre, (int)SABRES(k.b).state);
}

void test_merge_stale_block_only_fills_empty_slot() {
  KeptBoard k = keptWithSabres(SABRES_LIVE);
  char stale[300];
  snprintf(stale, sizeof stale, R"({"state":"post","detail":true,"stale":true,"us":{"score":9}})");
  mergeBoard(k, sabresBody(stale), 5000, 1500100);
  TEST_ASSERT_EQUAL((int)GameState::In, (int)SABRES(k.b).state);
  TEST_ASSERT_EQUAL(1000, (int)freshOf(k, Team::Sabres));
  // empty slot: filled, but freshness stays 0
  KeptBoard e;
  mergeBoard(e, sabresBody(stale), 5000, 1500100);
  TEST_ASSERT_EQUAL((int)GameState::Post, (int)SABRES(e.b).state);
  TEST_ASSERT_EQUAL(9, SABRES(e.b).usScore);
  TEST_ASSERT_EQUAL(0, (int)freshOf(e, Team::Sabres));
  // top-level stale flag always follows the fresh body
  mergeBoard(e, sabresBody(SABRES_LIVE, R"("stale":true,)"), 6000, 1500100);
  TEST_ASSERT_TRUE(e.b.stale);
  TEST_ASSERT_EQUAL((int)GameState::Post, (int)SABRES(e.b).state);
}

void test_merge_missing_block_leaves_team() {
  KeptBoard k = keptWithSabres(SABRES_LIVE);
  BoardState f = parseLit(R"({"ts":9,"poll":15,"order":["bills","roc","sabres"],"bills":{"state":"none"}})");
  mergeBoard(k, f, 9000, 1500200);
  TEST_ASSERT_EQUAL((int)GameState::In, (int)SABRES(k.b).state);
  TEST_ASSERT_EQUAL(1000, (int)freshOf(k, Team::Sabres));
  TEST_ASSERT_EQUAL(9, (int)k.b.ts);
  TEST_ASSERT_EQUAL(15, k.b.poll);
  TEST_ASSERT_EQUAL((int)Team::Bills, (int)k.b.blocks[0].team);
  TEST_ASSERT_TRUE(BILLS(k.b).valid);
}

void test_merge_one_bad_block_others_fresh() {
  KeptBoard k = keptWithSabres(SABRES_LIVE);
  BoardState f = parseLit(R"({"bills":{"state":"pre","buf":{"score":0,"to":3,"rec":"10-1"},"opp":{"abbr":"NE"},"next":{"kickoff":2000000}},"sabres":{"state":"bogus"}})");
  TEST_ASSERT_FALSE(SABRES(f).valid);
  mergeBoard(k, f, 7000, 1500300);
  TEST_ASSERT_TRUE(BILLS(k.b).valid);
  TEST_ASSERT_EQUAL_STRING("NE", BILLS(k.b).oppAbbr);
  TEST_ASSERT_EQUAL(7000, (int)freshOf(k, Team::Bills));
  TEST_ASSERT_EQUAL((int)GameState::In, (int)SABRES(k.b).state);
  TEST_ASSERT_EQUAL(1000, (int)freshOf(k, Team::Sabres));
}

void test_merge_fresh_block_replaces_and_marks_fresh() {
  KeptBoard k = keptWithSabres(SABRES_LIVE);
  BoardState f = sabresBody(R"({"state":"in","detail":true,"us":{"score":3},"opp":{"abbr":"BOS","score":1}})");
  mergeBoard(k, f, 0, 1500400);   // nowMs 0 is stamped as 1
  TEST_ASSERT_EQUAL(3, SABRES(k.b).usScore);
  TEST_ASSERT_EQUAL(1, (int)freshOf(k, Team::Sabres));
  TEST_ASSERT_EQUAL(0, (int)freshOf(k, Team::Bills));
  TEST_ASSERT_FALSE(BILLS(k.b).valid);
  TEST_ASSERT_TRUE(&hockeyOf(k.b, Team::Sabres) == &SABRES(k.b));
  TEST_ASSERT_TRUE(&hockeyOf(k.b, Team::Amerks) == &AMERKS(k.b));
  const KeptBoard &ck = k;
  TEST_ASSERT_TRUE(&hockeyOf(ck.b, Team::Amerks) == &AMERKS(ck.b));
}

void test_block_empty_definitions() {
  BillsState b;
  b.valid = true;
  TEST_ASSERT_TRUE(blockEmpty(b));
  b.nextKickoff = 5;
  TEST_ASSERT_FALSE(blockEmpty(b));
  b.nextKickoff = 0;
  b.state = GameState::Post;
  TEST_ASSERT_FALSE(blockEmpty(b));
  HockeyState h;
  h.valid = true;
  TEST_ASSERT_TRUE(blockEmpty(h));
  h.hasNext = true;
  TEST_ASSERT_FALSE(blockEmpty(h));
}

// ------------------------------------------------------------------ phase tracker (SPEC 8.1, R3, R4, R5, R8)
static int64_t sat(int h, int m = 0) { return localToEpoch(2026, 12, 12, h, m, 0); }
static int64_t sun(int h, int m = 0) { return localToEpoch(2026, 12, 13, h, m, 0); }

static void setBills(KeptBoard &k, GameState st, int64_t kickoff, const char *q = "") {
  BILLS(k.b) = BillsState();
  BILLS(k.b).valid = true;
  BILLS(k.b).state = st;
  BILLS(k.b).nextKickoff = kickoff;
  snprintf(BILLS(k.b).q, sizeof BILLS(k.b).q, "%s", q);
}

// Post-game hold lengths (SPEC 8.5) in ms.
static const uint32_t HOLD_LOSS_MS = (uint32_t)FINAL_HOLD_LOSS_S * 1000;
static const uint32_t HOLD_WIN_MS = (uint32_t)FINAL_HOLD_WIN_S * 1000;

static HockeyState &setHockey(KeptBoard &k, Team t, GameState st, bool detail, int64_t nextStart) {
  HockeyState &h = hockeyOf(k.b, t);
  h = HockeyState();
  h.valid = true;
  h.state = st;
  h.detail = detail;
  h.hasNext = nextStart != 0;
  h.nextStart = nextStart;
  return h;
}

void test_phase_next_today_boundary_0800() {
  KeptBoard k;
  setBills(k, GameState::Pre, sun(13));
  PhaseTracker p;
  p.update(k, sat(20), 1000);
  TEST_ASSERT_EQUAL((int)Phase::Next, (int)p.view(Team::Bills).phase);
  TEST_ASSERT_EQUAL_INT64(sun(13), p.view(Team::Bills).start);
  p.update(k, sun(7, 59), 2000);
  TEST_ASSERT_EQUAL((int)Phase::Next, (int)p.view(Team::Bills).phase);
  p.update(k, sun(8), 3000);
  TEST_ASSERT_EQUAL((int)Phase::Today, (int)p.view(Team::Bills).phase);
  TEST_ASSERT_TRUE(p.view(Team::Bills).valid);
  // teams without a valid block
  TEST_ASSERT_FALSE(p.view(Team::Sabres).valid);
  TEST_ASSERT_EQUAL((int)Phase::None, (int)p.view(Team::Sabres).phase);
}

void test_phase_horizon_21_days_is_none() {
  KeptBoard k;
  const int64_t now = sat(12);
  setBills(k, GameState::Pre, now + (int64_t)NEXT_GAME_HORIZON_DAYS * 86400);
  setHockey(k, Team::Sabres, GameState::Pre, true, now + (int64_t)NEXT_GAME_HORIZON_DAYS * 86400 + 1);
  setHockey(k, Team::Amerks, GameState::None, false, 0);
  PhaseTracker p;
  p.update(k, now, 1000);
  TEST_ASSERT_EQUAL((int)Phase::Next, (int)p.view(Team::Bills).phase);
  TEST_ASSERT_EQUAL((int)Phase::None, (int)p.view(Team::Sabres).phase);
  TEST_ASSERT_EQUAL((int)Phase::None, (int)p.view(Team::Amerks).phase);
}

void test_phase_hockey_detail_false_is_atgame() {
  KeptBoard k;
  setHockey(k, Team::Amerks, GameState::In, false, 0);
  setHockey(k, Team::Sabres, GameState::Pre, true, sat(19));
  PhaseTracker p;
  p.update(k, sat(19, 30), 1000);
  TEST_ASSERT_EQUAL((int)Phase::AtGame, (int)p.view(Team::Amerks).phase);
  TEST_ASSERT_FALSE(p.anyLive());   // R5: ATGAME is not live
  setHockey(k, Team::Sabres, GameState::In, true, 0);
  freshOf(k, Team::Sabres) = 2000;
  p.update(k, sat(19, 31), 2000);
  TEST_ASSERT_EQUAL((int)Phase::Live, (int)p.view(Team::Sabres).phase);
  TEST_ASSERT_TRUE(p.anyLive());
}

void test_phase_live_break_and_bills_half() {
  KeptBoard k;
  setBills(k, GameState::In, 0, "HALF");
  setHockey(k, Team::Sabres, GameState::In, true, 0).brk = true;
  setHockey(k, Team::Amerks, GameState::In, true, 0);
  for (int i = 0; i < 3; i++) k.freshMs[i] = 1000;
  PhaseTracker p;
  p.update(k, sun(14), 1000);
  TEST_ASSERT_EQUAL((int)Phase::Live, (int)p.view(Team::Bills).phase);
  TEST_ASSERT_TRUE(p.view(Team::Bills).brk);
  TEST_ASSERT_TRUE(p.view(Team::Sabres).brk);
  TEST_ASSERT_FALSE(p.view(Team::Amerks).brk);
  setBills(k, GameState::In, 0, "Q3");
  p.update(k, sun(14, 20), 1000);
  TEST_ASSERT_FALSE(p.view(Team::Bills).brk);
}

void test_phase_final_until_0600_then_next() {
  KeptBoard k;
  setHockey(k, Team::Sabres, GameState::In, true, 0);
  PhaseTracker p;
  p.update(k, sat(21), 1000);
  setHockey(k, Team::Sabres, GameState::Post, true, sun(19)).usScore = 3;
  p.update(k, sat(22), 2000);
  TEST_ASSERT_EQUAL((int)Phase::Final, (int)p.view(Team::Sabres).phase);
  TEST_ASSERT_EQUAL_INT64(sat(22), p.view(Team::Sabres).postSince);
  p.update(k, sun(5, 59), 3000);
  TEST_ASSERT_EQUAL((int)Phase::Final, (int)p.view(Team::Sabres).phase);
  TEST_ASSERT_EQUAL_INT64(sat(22), p.view(Team::Sabres).postSince);
  p.update(k, sun(6), 4000);
  TEST_ASSERT_EQUAL((int)Phase::Next, (int)p.view(Team::Sabres).phase);   // before 08:00 on game day
  TEST_ASSERT_EQUAL_INT64(sun(19), p.view(Team::Sabres).start);
  p.update(k, sun(8), 5000);
  TEST_ASSERT_EQUAL((int)Phase::Today, (int)p.view(Team::Sabres).phase);
  // the extracted 06:00 rule itself
  TEST_ASSERT_TRUE(finalShownAt(sat(22), sun(5, 59)));
  TEST_ASSERT_FALSE(finalShownAt(sat(22), sun(6)));
  TEST_ASSERT_TRUE(finalShownAt(0, sun(12)));
  TEST_ASSERT_TRUE(finalShownAt(sat(22), 0));
  // Final before 06:00 (a late game ending after midnight): until the next 06:00, the same morning (I2).
  TEST_ASSERT_TRUE(finalShownAt(sat(0, 30), sat(5, 59)));
  TEST_ASSERT_FALSE(finalShownAt(sat(0, 30), sat(6)));
  TEST_ASSERT_TRUE(finalShownAt(sun(3, 15), sun(5, 59)));
  TEST_ASSERT_FALSE(finalShownAt(sun(3, 15), sun(6)));
  TEST_ASSERT_FALSE(finalShownAt(sun(3, 15), sun(12)));
  TEST_ASSERT_TRUE(finalShownAt(sun(0, 40), sun(5, 59)));
  TEST_ASSERT_FALSE(finalShownAt(sun(0, 40), sun(6)));
  // From 06:00 on: until 06:00 the next day.
  TEST_ASSERT_TRUE(finalShownAt(sat(6), sun(5, 59)));
  TEST_ASSERT_FALSE(finalShownAt(sat(6), sun(6)));
}

// A reboot / OTA the day after a final: the 06:00 cutoff runs from the relay's endTs, not from the boot.
void test_phase_final_cutoff_from_endts_after_reboot() {
  KeptBoard k;
  setBills(k, GameState::Post, sat(20));
  BILLS(k.b).endTs = sun(23);   // game ended Sunday 23:00
  PhaseTracker boot;
  boot.update(k, sun(23) + 23 * 3600, 1000);   // board reboots Monday 22:00
  TEST_ASSERT_EQUAL_INT64(sun(23), boot.view(Team::Bills).postSince);
  TEST_ASSERT_NOT_EQUAL((int)Phase::Final, (int)boot.view(Team::Bills).phase);
  // Without endTs (older relay): the boot time, as before.
  BILLS(k.b).endTs = 0;
  PhaseTracker old;
  old.update(k, sun(23) + 23 * 3600, 1000);
  TEST_ASSERT_EQUAL((int)Phase::Final, (int)old.view(Team::Bills).phase);
}

void test_phase_hold_fallback_only_after_seen_transition() {
  KeptBoard k;
  setHockey(k, Team::Sabres, GameState::Post, true, 0).usScore = 4;
  PhaseTracker boot;   // R3: board boots while the final is up
  boot.update(k, sat(22), 5000);
  TEST_ASSERT_EQUAL((int)Phase::Final, (int)boot.view(Team::Sabres).phase);
  TEST_ASSERT_FALSE(boot.view(Team::Sabres).held);
  TEST_ASSERT_EQUAL_INT64(sat(22), boot.view(Team::Sabres).postSince);
  boot.update(k, sat(22, 1), 6000);
  TEST_ASSERT_FALSE(boot.view(Team::Sabres).held);

  KeptBoard k2;
  setHockey(k2, Team::Sabres, GameState::In, true, 0);
  PhaseTracker seen;
  seen.update(k2, sat(21, 50), 1000);
  TEST_ASSERT_FALSE(seen.view(Team::Sabres).held);
  setHockey(k2, Team::Sabres, GameState::Post, true, 0).usScore = 4;
  seen.update(k2, sat(22), 5000);
  TEST_ASSERT_TRUE(seen.view(Team::Sabres).held);
}

// No endTs (older relay): the hold runs from the change to post seen in this boot; a tie holds like a loss (20 min).
void test_phase_hold_fallback_tie_expires_after_20_min() {
  KeptBoard k;
  setBills(k, GameState::In, 0, "Q4");
  PhaseTracker p;
  p.update(k, sun(16), 1000);
  setBills(k, GameState::Post, sun(16) + 7 * 86400, "FINAL");
  p.update(k, sun(16, 5), 10000);
  TEST_ASSERT_TRUE(p.view(Team::Bills).held);
  p.update(k, sun(16, 7), 10000 + HOLD_LOSS_MS - 1);
  TEST_ASSERT_TRUE(p.view(Team::Bills).held);
  p.update(k, sun(16, 8), 10000 + HOLD_LOSS_MS);
  TEST_ASSERT_FALSE(p.view(Team::Bills).held);
  TEST_ASSERT_EQUAL((int)Phase::Final, (int)p.view(Team::Bills).phase);
}

void test_phase_stale_after_3_min_without_fresh_block() {
  KeptBoard k;
  setHockey(k, Team::Sabres, GameState::In, true, 0);
  setHockey(k, Team::Amerks, GameState::In, false, 0);
  freshOf(k, Team::Sabres) = 1000;
  freshOf(k, Team::Amerks) = 1000;
  PhaseTracker p;
  p.update(k, sat(20), 1000 + LIVE_STALE_MS);
  TEST_ASSERT_FALSE(p.view(Team::Sabres).stale);
  p.update(k, sat(20, 3), 1000 + LIVE_STALE_MS + 1);
  TEST_ASSERT_TRUE(p.view(Team::Sabres).stale);
  TEST_ASSERT_EQUAL((int)Phase::Live, (int)p.view(Team::Sabres).phase);   // keeps its screen
  TEST_ASSERT_FALSE(p.view(Team::Amerks).stale);                         // only LIVE goes stale
  // a live block that only ever came from a stale relay block (freshMs 0) is stale
  KeptBoard e;
  setHockey(e, Team::Sabres, GameState::In, true, 0);
  PhaseTracker q;
  q.update(e, sat(20), 5000);
  TEST_ASSERT_TRUE(q.view(Team::Sabres).stale);
  // with the real merge: an empty block keeps the live game but does not refresh it
  KeptBoard m = keptWithSabres(SABRES_LIVE, 1000, sat(20));
  mergeBoard(m, sabresBody(SABRES_EMPTY), 1000 + LIVE_STALE_MS + 1, sat(20, 3));
  PhaseTracker r;
  r.update(m, sat(20, 3), 1000 + LIVE_STALE_MS + 1);
  TEST_ASSERT_EQUAL((int)Phase::Live, (int)r.view(Team::Sabres).phase);
  TEST_ASSERT_TRUE(r.view(Team::Sabres).stale);
}

void test_phase_web_final_without_scores_skips_final() {
  KeptBoard k;
  setHockey(k, Team::Amerks, GameState::In, false, 0);
  PhaseTracker p;
  p.update(k, sat(21), 1000);
  setHockey(k, Team::Amerks, GameState::Post, false, sun(15));   // web fallback: 0-0
  p.update(k, sat(22), 2000);
  TEST_ASSERT_EQUAL((int)Phase::Next, (int)p.view(Team::Amerks).phase);
  TEST_ASSERT_FALSE(p.view(Team::Amerks).held);
  TEST_ASSERT_EQUAL_INT64(sun(15), p.view(Team::Amerks).start);
  // with scores it is a normal final
  HockeyState &h = setHockey(k, Team::Amerks, GameState::Post, false, sun(15));
  h.usScore = 3;
  h.oppScore = 2;
  p.update(k, sat(22, 1), 3000);
  TEST_ASSERT_EQUAL((int)Phase::Final, (int)p.view(Team::Amerks).phase);
  // R8 is only for detail:false: a detail:true 0-0 post still gets its final card
  setHockey(k, Team::Amerks, GameState::Post, true, sun(15));
  p.update(k, sat(22, 2), 4000);
  TEST_ASSERT_EQUAL((int)Phase::Final, (int)p.view(Team::Amerks).phase);
}

void test_phase_no_clock_next_or_none() {
  KeptBoard k;
  setBills(k, GameState::Pre, sun(13) + 100 * 86400);   // no horizon check without a clock
  setHockey(k, Team::Sabres, GameState::None, true, 0);
  setHockey(k, Team::Amerks, GameState::Pre, false, sun(15));
  PhaseTracker p;
  p.update(k, 0, 1000);
  TEST_ASSERT_EQUAL((int)Phase::Next, (int)p.view(Team::Bills).phase);
  TEST_ASSERT_EQUAL((int)Phase::None, (int)p.view(Team::Sabres).phase);
  TEST_ASSERT_EQUAL((int)Phase::Next, (int)p.view(Team::Amerks).phase);
  setBills(k, GameState::None, 0);
  p.update(k, 0, 2000);
  TEST_ASSERT_EQUAL((int)Phase::None, (int)p.view(Team::Bills).phase);
}

void test_phase_live_early_rules() {
  // start 19:00, seen while pre, kept through in -> early
  KeptBoard k;
  setHockey(k, Team::Sabres, GameState::Pre, true, sat(19));
  PhaseTracker p;
  p.update(k, sat(18), 1000);
  TEST_ASSERT_FALSE(p.liveEarly(sat(18)));   // nothing live
  setHockey(k, Team::Sabres, GameState::In, true, 0);
  freshOf(k, Team::Sabres) = 2000;
  p.update(k, sat(22, 30), 2000);
  TEST_ASSERT_EQUAL_INT64(sat(19), p.view(Team::Sabres).start);
  TEST_ASSERT_TRUE(p.liveEarly(sat(22, 30)));

  // start 21:30 -> late
  KeptBoard l;
  setHockey(l, Team::Sabres, GameState::Pre, true, sat(21, 30));
  PhaseTracker q;
  q.update(l, sat(21), 1000);
  setHockey(l, Team::Sabres, GameState::In, true, sun(19));   // next during "in" is ignored (R4)
  freshOf(l, Team::Sabres) = 2000;
  q.update(l, sat(22, 30), 2000);
  TEST_ASSERT_EQUAL_INT64(sat(21, 30), q.view(Team::Sabres).start);
  TEST_ASSERT_FALSE(q.liveEarly(sat(22, 30)));

  // booted mid-game: start unknown -> early
  KeptBoard u;
  setHockey(u, Team::Sabres, GameState::In, true, 0);
  freshOf(u, Team::Sabres) = 1000;
  PhaseTracker r;
  r.update(u, sat(22, 30), 1000);
  TEST_ASSERT_EQUAL_INT64(0, r.view(Team::Sabres).start);
  TEST_ASSERT_TRUE(r.liveEarly(sat(22, 30)));

  // an early ATGAME game is not live (R5)
  KeptBoard a;
  setHockey(a, Team::Amerks, GameState::Pre, false, sat(19, 5));
  PhaseTracker s;
  s.update(a, sat(18), 1000);
  setHockey(a, Team::Amerks, GameState::In, false, 0);
  s.update(a, sat(22, 30), 2000);
  TEST_ASSERT_EQUAL((int)Phase::AtGame, (int)s.view(Team::Amerks).phase);
  TEST_ASSERT_EQUAL_INT64(sat(19, 5), s.view(Team::Amerks).start);
  TEST_ASSERT_FALSE(s.liveEarly(sat(22, 30)));
}

// M1: a stale live game (no fresh block for LIVE_STALE_MS) does not keep day brightness at night.
void test_phase_live_early_skips_stale() {
  KeptBoard k;
  setHockey(k, Team::Sabres, GameState::Pre, true, sat(19));
  PhaseTracker p;
  p.update(k, sat(18), 1000);
  setHockey(k, Team::Sabres, GameState::In, true, 0);
  freshOf(k, Team::Sabres) = 2000;
  p.update(k, sat(22, 30), 2000);
  TEST_ASSERT_TRUE(p.liveEarly(sat(22, 30)));
  p.update(k, sat(22, 40), 2000 + LIVE_STALE_MS + 1);
  TEST_ASSERT_TRUE(p.view(Team::Sabres).stale);
  TEST_ASSERT_EQUAL((int)Phase::Live, (int)p.view(Team::Sabres).phase);
  TEST_ASSERT_FALSE(p.liveEarly(sat(22, 40)));
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_NIGHT, brightnessForEpoch(sat(22, 40), p.liveEarly(sat(22, 40))));
}

// ---- Task 5.7: brightness from the phase tracker (8.7), OTA gate over all teams (9)

static void test_brightness_live_early_keeps_day_at_night() {
  // Sabres 7:00 PM start, still live at 22:30 and 00:30: day brightness
  KeptBoard k;
  setHockey(k, Team::Sabres, GameState::Pre, true, sat(19));
  PhaseTracker p;
  p.update(k, sat(18), 1000);
  setHockey(k, Team::Sabres, GameState::In, true, 0);
  freshOf(k, Team::Sabres) = 2000;
  p.update(k, sat(22, 30), 2000);
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_DAY, brightnessForEpoch(sat(22, 30), p.liveEarly(sat(22, 30))));
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_DAY, brightnessFor(toLocal(sat(22, 30)), true));
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_DAY, brightnessForEpoch(et(2026, 12, 13, 0, 30), true));
  // nothing live at night: night
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_NIGHT, brightnessForEpoch(sat(22, 30), false));
  // never above the cap either way
  TEST_ASSERT_TRUE(brightnessForEpoch(sat(22, 30), true) <= BRIGHTNESS_CAP);
}

static void test_brightness_late_start_dims_after_22() {
  // a 21:30 start is late (8.7): day until 22:00, night after, while still live
  KeptBoard k;
  setHockey(k, Team::Sabres, GameState::Pre, true, sat(21, 30));
  PhaseTracker p;
  p.update(k, sat(21), 1000);
  setHockey(k, Team::Sabres, GameState::In, true, 0);
  freshOf(k, Team::Sabres) = 2000;
  p.update(k, sat(21, 45), 2000);
  TEST_ASSERT_TRUE(p.anyLive());
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_DAY, brightnessForEpoch(sat(21, 45), p.liveEarly(sat(21, 45))));
  freshOf(k, Team::Sabres) = 3000;
  p.update(k, sat(22, 15), 3000);
  TEST_ASSERT_TRUE(p.anyLive());
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_NIGHT, brightnessForEpoch(sat(22, 15), p.liveEarly(sat(22, 15))));
}

static void test_ota_summary_any_team_in() {
  KeptBoard k;
  setBills(k, GameState::Pre, sun(13));
  setHockey(k, Team::Sabres, GameState::None, true, 0);
  setHockey(k, Team::Amerks, GameState::Pre, false, sat(19, 5));
  GameState st = GameState::Post;
  int64_t next = -1;
  otaBoardSummary(k.b, st, next);
  TEST_ASSERT_TRUE(st != GameState::In);
  for (Team t : {Team::Sabres, Team::Amerks}) {
    KeptBoard m = k;
    hockeyOf(m.b, t).state = GameState::In;
    otaBoardSummary(m.b, st, next);
    TEST_ASSERT_EQUAL((int)GameState::In, (int)st);
  }
  KeptBoard b = k;
  BILLS(b.b).state = GameState::In;
  otaBoardSummary(b.b, st, next);
  TEST_ASSERT_EQUAL((int)GameState::In, (int)st);
  // an invalid block never counts
  KeptBoard inv = k;
  hockeyOf(inv.b, Team::Sabres).state = GameState::In;
  hockeyOf(inv.b, Team::Sabres).valid = false;
  otaBoardSummary(inv.b, st, next);
  TEST_ASSERT_TRUE(st != GameState::In);
  // and the OTA gate skips while any team is in
  OtaContext c = idleCtx();
  otaBoardSummary(b.b, c.state, c.nextKickoff);
  OtaManifest m;
  snprintf(m.version, sizeof m.version, "%s", "0.2.0");
  TEST_ASSERT_EQUAL(OtaVerdict::SkipInGame, otaDecide(m, c));
}

static void test_ota_summary_earliest_future_start() {
  KeptBoard k;
  setBills(k, GameState::Pre, sun(13));
  setHockey(k, Team::Sabres, GameState::Pre, true, sat(19));
  setHockey(k, Team::Amerks, GameState::Pre, false, sat(19, 5));
  GameState st;
  int64_t next = 0;
  otaBoardSummary(k.b, st, next, sat(3));
  TEST_ASSERT_EQUAL_INT64(sat(19), next);
  // a start long gone (more than the 1 h delayed-start window) is not ahead
  otaBoardSummary(k.b, st, next, sat(21));
  TEST_ASSERT_EQUAL_INT64(sun(13), next);
  // within an hour after a start (delayed kickoff still "pre") it still counts, as otaDecide's guard does
  otaBoardSummary(k.b, st, next, sat(19, 30));
  TEST_ASSERT_EQUAL_INT64(sat(19), next);
  // Bills earliest; invalid blocks and unknown (0) starts are ignored
  KeptBoard b;
  setBills(b, GameState::Pre, sat(12));
  setHockey(b, Team::Sabres, GameState::None, true, 0);
  setHockey(b, Team::Amerks, GameState::Pre, false, sat(11));
  hockeyOf(b.b, Team::Amerks).valid = false;
  otaBoardSummary(b.b, st, next, sat(3));
  TEST_ASSERT_EQUAL_INT64(sat(12), next);
  // nothing ahead: 0
  KeptBoard none;
  otaBoardSummary(none.b, st, next, sat(3));
  TEST_ASSERT_EQUAL_INT64(0, next);
  TEST_ASSERT_TRUE(st != GameState::In);
  // no clock (now 0): the earliest known start
  otaBoardSummary(k.b, st, next);
  TEST_ASSERT_EQUAL_INT64(sat(19), next);
}

static void test_mock_session_restores_tracker_and_director() {
  // R7: real Bills final -> mock "in" -> m live -> real final again: not a fresh final, postSince unchanged
  KeptBoard real;
  setBills(real, GameState::Post, 0);
  PhaseTracker p;
  Director d;
  MockSession ms;
  const TeamList order = {Team::Bills, Team::Sabres, Team::Amerks};
  ms.update(false, p, d);
  p.update(real, sat(20), 1000);
  d.tick(p, order, sat(20), 1000);
  const int64_t since = p.view(Team::Bills).postSince;
  TEST_ASSERT_EQUAL_INT64(sat(20), since);
  TEST_ASSERT_FALSE(p.view(Team::Bills).held);
  const Card before = d.tick(p, order, sat(20), 2000);

  KeptBoard mock;
  setBills(mock, GameState::In, 0, "Q3");
  freshOf(mock, Team::Bills) = 3000;
  TEST_ASSERT_EQUAL((int)MockSession::Edge::Entered, (int)ms.update(true, p, d));
  p.update(mock, sat(21), 3000);
  d.tick(p, order, sat(21), 3000);
  TEST_ASSERT_TRUE(p.anyLive());
  TEST_ASSERT_TRUE(d.liveMode());
  TEST_ASSERT_EQUAL((int)MockSession::Edge::None, (int)ms.update(true, p, d));   // still in the mock: no re-snapshot
  p.update(mock, sat(21), 4000);

  TEST_ASSERT_EQUAL((int)MockSession::Edge::Left, (int)ms.update(false, p, d));
  TEST_ASSERT_FALSE(d.liveMode());
  TEST_ASSERT_TRUE(sameCard(before, d.tick(p, order, sat(20), 2000)));   // director as it was before the mock
  p.update(real, sat(21, 1), 60000);
  TEST_ASSERT_FALSE(p.view(Team::Bills).held);
  TEST_ASSERT_EQUAL_INT64(since, p.view(Team::Bills).postSince);
  TEST_ASSERT_EQUAL((int)Phase::Final, (int)p.view(Team::Bills).phase);
  TEST_ASSERT_EQUAL((int)MockSession::Edge::None, (int)ms.update(false, p, d));

  // without the session (the bug): the same sequence makes the final fresh and resets postSince
  PhaseTracker q;
  q.update(real, sat(20), 1000);
  q.update(mock, sat(21), 3000);
  q.update(real, sat(21, 1), 60000);
  TEST_ASSERT_TRUE(q.view(Team::Bills).held);
}

// No endTs: a win holds 45 min from the seen change to post.
void test_phase_hold_left_ms_fallback_win() {
  KeptBoard k;
  setHockey(k, Team::Sabres, GameState::In, true, 0);
  PhaseTracker p;
  p.update(k, sat(21, 50), 1000);
  TEST_ASSERT_EQUAL_UINT32(0, p.view(Team::Sabres).holdLeftMs);
  setHockey(k, Team::Sabres, GameState::Post, true, 0).usScore = 4;
  p.update(k, sat(22), 10000);
  TEST_ASSERT_EQUAL_UINT32(HOLD_WIN_MS, p.view(Team::Sabres).holdLeftMs);
  p.update(k, sat(22, 1), 70000);
  TEST_ASSERT_EQUAL_UINT32(HOLD_WIN_MS - 60000, p.view(Team::Sabres).holdLeftMs);
  p.update(k, sat(22, 3), 10000 + HOLD_WIN_MS);
  TEST_ASSERT_FALSE(p.view(Team::Sabres).held);
  TEST_ASSERT_EQUAL_UINT32(0, p.view(Team::Sabres).holdLeftMs);
}

// ------------------------------------------------------------------ director: cards, idle playlist (SPEC 8.2)

static void assertCard(CardKind kind, Team team, uint32_t dwell, const Card &c, const char *msg) {
  TEST_ASSERT_EQUAL_MESSAGE((int)kind, (int)c.kind, msg);
  TEST_ASSERT_EQUAL_MESSAGE((int)team, (int)c.team, msg);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(dwell, c.dwellMs, msg);
}

// Steps nowMs in 100 ms ticks (updating the tracker at each tick) until a new card starts; returns it.
static Card nextCard(Director &d, PhaseTracker &p, const KeptBoard &k, int64_t now, uint32_t &ms) {
  const uint32_t start = d.cardStartMs();
  for (int i = 0; i < 100000; i++) {
    ms += 100;
    p.update(k, now, ms);
    const Card c = d.tick(p, DEF_ORDER, now, ms);
    if (d.cardStartMs() != start) return c;
  }
  TEST_FAIL_MESSAGE("no new card");
  return Card();
}

void test_idle_quiet_day_cycle_46s() {
  KeptBoard k;
  setBills(k, GameState::Pre, sun(13));
  setHockey(k, Team::Sabres, GameState::Pre, true, sun(19));
  setHockey(k, Team::Amerks, GameState::Pre, false, sun(17));
  const int64_t now = sat(12);
  PhaseTracker p;
  uint32_t ms = 1000;
  p.update(k, now, ms);
  Card out[8];
  TEST_ASSERT_EQUAL(4, buildIdlePlaylist(p, now, Team::Bills, out));
  assertCard(CardKind::Next, Team::Bills, IDLE_NEXT_MS, out[0], "next 1");
  assertCard(CardKind::Next, Team::Amerks, IDLE_NEXT_MS, out[1], "next 2");
  assertCard(CardKind::Next, Team::Sabres, IDLE_NEXT_MS, out[2], "next 3");
  assertCard(CardKind::Clock, Team::Bills, IDLE_CLOCK_MS, out[3], "clock");
  TEST_ASSERT_EQUAL_UINT32(46000, out[0].dwellMs + out[1].dwellMs + out[2].dwellMs + out[3].dwellMs);

  Director d;
  Card c = d.tick(p, DEF_ORDER, now, ms);
  assertCard(CardKind::Next, Team::Bills, IDLE_NEXT_MS, c, "first card");
  TEST_ASSERT_FALSE(d.liveMode());
  TEST_ASSERT_EQUAL_UINT32(1000, d.cardStartMs());
  TEST_ASSERT_TRUE(d.isFeatured(Team::Bills));
  TEST_ASSERT_FALSE(d.isFeatured(Team::Sabres));
  const Team slogans[4] = {Team::Bills, Team::Sabres, Team::Amerks, Team::Bills};
  for (int cycle = 0; cycle < 4; cycle++) {
    TEST_ASSERT_EQUAL((int)slogans[cycle], (int)d.clockTeam());
    const uint32_t cycleStart = d.cardStartMs();
    c = nextCard(d, p, k, now, ms);
    assertCard(CardKind::Next, Team::Amerks, IDLE_NEXT_MS, c, "amerks next");
    TEST_ASSERT_EQUAL_UINT32(cycleStart + 12000, d.cardStartMs());
    TEST_ASSERT_TRUE(d.isFeatured(Team::Amerks));
    c = nextCard(d, p, k, now, ms);
    assertCard(CardKind::Next, Team::Sabres, IDLE_NEXT_MS, c, "sabres next");
    TEST_ASSERT_EQUAL_UINT32(cycleStart + 24000, d.cardStartMs());
    c = nextCard(d, p, k, now, ms);
    assertCard(CardKind::Clock, slogans[cycle], IDLE_CLOCK_MS, c, "clock card");
    TEST_ASSERT_EQUAL_UINT32(cycleStart + 36000, d.cardStartMs());
    c = nextCard(d, p, k, now, ms);
    assertCard(CardKind::Next, Team::Bills, IDLE_NEXT_MS, c, "bills next again");
    TEST_ASSERT_EQUAL_UINT32(cycleStart + 46000, d.cardStartMs());   // 46 s cycle
  }
}

void test_idle_order_finals_today_atgame_next_clock() {
  Card out[8];
  // Sabres final, Bills game day, Amerks home game in progress.
  {
    KeptBoard k;
    setHockey(k, Team::Sabres, GameState::Post, true, 0).usScore = 3;
    setBills(k, GameState::Pre, sat(20));
    setHockey(k, Team::Amerks, GameState::In, false, 0);
    PhaseTracker p;
    p.update(k, sat(16), 1000);
    TEST_ASSERT_EQUAL(4, buildIdlePlaylist(p, sat(16), Team::Sabres, out));
    assertCard(CardKind::Final, Team::Sabres, IDLE_FINAL_MS, out[0], "final");
    assertCard(CardKind::Today, Team::Bills, IDLE_TODAY_MS, out[1], "today");
    assertCard(CardKind::AtGame, Team::Amerks, IDLE_ATGAME_MS, out[2], "atgame");
    assertCard(CardKind::Clock, Team::Sabres, IDLE_CLOCK_MS, out[3], "clock");
  }
  // Two finals newest first, then the Bills next card.
  {
    KeptBoard k;
    setHockey(k, Team::Sabres, GameState::Post, true, sun(19)).usScore = 3;
    setBills(k, GameState::Pre, sun(13));
    PhaseTracker p;
    p.update(k, sat(21, 40), 1000);
    HockeyState &a = setHockey(k, Team::Amerks, GameState::Post, true, sun(15));
    a.usScore = 1;
    a.oppScore = 2;
    p.update(k, sat(21, 55), 2000);   // first seen post: not fresh, postSince 21:55
    TEST_ASSERT_FALSE(p.view(Team::Amerks).held);
    TEST_ASSERT_EQUAL(4, buildIdlePlaylist(p, sat(22), Team::Amerks, out));
    assertCard(CardKind::Final, Team::Amerks, IDLE_FINAL_MS, out[0], "newest final");
    assertCard(CardKind::Final, Team::Sabres, IDLE_FINAL_MS, out[1], "older final");
    assertCard(CardKind::Next, Team::Bills, IDLE_NEXT_MS, out[2], "next");
    assertCard(CardKind::Clock, Team::Amerks, IDLE_CLOCK_MS, out[3], "clock");
  }
  // SPEC 8.8 2:00 PM: Sabres game-day 15 s -> Amerks game-day 15 s -> Bills next 12 s -> clock 10 s.
  {
    KeptBoard k;
    setHockey(k, Team::Sabres, GameState::Pre, true, sat(19));
    setHockey(k, Team::Amerks, GameState::Pre, true, sat(19, 5));
    setBills(k, GameState::Pre, sun(13));
    PhaseTracker p;
    p.update(k, sat(14), 1000);
    TEST_ASSERT_EQUAL(4, buildIdlePlaylist(p, sat(14), Team::Bills, out));
    assertCard(CardKind::Today, Team::Sabres, IDLE_TODAY_MS, out[0], "today 1");
    assertCard(CardKind::Today, Team::Amerks, IDLE_TODAY_MS, out[1], "today 2");
    assertCard(CardKind::Next, Team::Bills, IDLE_NEXT_MS, out[2], "next");
    assertCard(CardKind::Clock, Team::Bills, IDLE_CLOCK_MS, out[3], "clock");
  }
}

void test_idle_pregame_focus_30min() {
  KeptBoard k;
  setHockey(k, Team::Sabres, GameState::Pre, true, sat(19));
  setHockey(k, Team::Amerks, GameState::Pre, true, sat(19, 5));
  setBills(k, GameState::Pre, sun(13));
  PhaseTracker p;
  Card out[8];
  // SPEC 8.8 6:35 PM: only the two game-day cards, 15 s each.
  p.update(k, sat(18, 35), 1000);
  TEST_ASSERT_EQUAL(2, buildIdlePlaylist(p, sat(18, 35), Team::Bills, out));
  assertCard(CardKind::Today, Team::Sabres, IDLE_TODAY_MS, out[0], "focus 1");
  assertCard(CardKind::Today, Team::Amerks, IDLE_TODAY_MS, out[1], "focus 2");
  // edges: 30:01 before the first start = full rotation; exactly 30:00 = that game alone; at its start only the other
  p.update(k, sat(18, 29) + 59, 2000);
  TEST_ASSERT_EQUAL(4, buildIdlePlaylist(p, sat(18, 29) + 59, Team::Bills, out));
  p.update(k, sat(18, 30), 3000);
  TEST_ASSERT_EQUAL(1, buildIdlePlaylist(p, sat(18, 30), Team::Bills, out));
  assertCard(CardKind::Today, Team::Sabres, IDLE_TODAY_MS, out[0], "focus sabres only");
  p.update(k, sat(19), 4000);
  TEST_ASSERT_EQUAL(1, buildIdlePlaylist(p, sat(19), Team::Bills, out));
  assertCard(CardKind::Today, Team::Amerks, IDLE_TODAY_MS, out[0], "focus amerks only");

  // director: the two cards alternate every 15 s
  uint32_t ms = 10000;
  p.update(k, sat(18, 35), ms);
  Director d;
  Card c = d.tick(p, DEF_ORDER, sat(18, 35), ms);
  assertCard(CardKind::Today, Team::Sabres, IDLE_TODAY_MS, c, "seq 1");
  for (int i = 0; i < 3; i++) {
    c = nextCard(d, p, k, sat(18, 35), ms);
    assertCard(CardKind::Today, Team::Amerks, IDLE_TODAY_MS, c, "seq amerks");
    c = nextCard(d, p, k, sat(18, 35), ms);
    assertCard(CardKind::Today, Team::Sabres, IDLE_TODAY_MS, c, "seq sabres");
  }
  TEST_ASSERT_EQUAL_UINT32(10000 + 6 * 15000, d.cardStartMs());
}

void test_idle_held_final_holds_alone_win_45min() {
  KeptBoard k;
  setHockey(k, Team::Sabres, GameState::In, true, 0);
  setHockey(k, Team::Amerks, GameState::Pre, false, sun(15));
  setBills(k, GameState::Pre, sun(13));
  freshOf(k, Team::Sabres) = 1000;
  PhaseTracker p;
  uint32_t ms = 1000;
  p.update(k, sat(21, 50), ms);
  setHockey(k, Team::Sabres, GameState::Post, true, sun(19)).usScore = 4;
  ms = 10000;
  p.update(k, sat(22), ms);
  TEST_ASSERT_TRUE(p.view(Team::Sabres).held);
  Card out[8];
  TEST_ASSERT_EQUAL(1, buildIdlePlaylist(p, sat(22), Team::Bills, out));
  assertCard(CardKind::Final, Team::Sabres, HOLD_WIN_MS, out[0], "held alone");
  p.update(k, sat(22, 1), ms + 60000);
  TEST_ASSERT_EQUAL(1, buildIdlePlaylist(p, sat(22, 1), Team::Bills, out));
  assertCard(CardKind::Final, Team::Sabres, HOLD_WIN_MS - 60000, out[0], "hold time left");

  Director d;
  p.update(k, sat(22), ms);
  Card c = d.tick(p, DEF_ORDER, sat(22), ms);
  assertCard(CardKind::Final, Team::Sabres, HOLD_WIN_MS, c, "hold");
  c = nextCard(d, p, k, sat(22), ms);
  // SPEC 8.5: held 45 min (a win), then the idle rotation from the top: the final 10 s, the next cards, the clock
  uint32_t t = 10000 + HOLD_WIN_MS;
  TEST_ASSERT_EQUAL_UINT32(t, d.cardStartMs());
  assertCard(CardKind::Final, Team::Sabres, IDLE_FINAL_MS, c, "final 10 s after the hold");
  c = nextCard(d, p, k, sat(22), ms);
  TEST_ASSERT_EQUAL_UINT32(t += IDLE_FINAL_MS, d.cardStartMs());
  assertCard(CardKind::Next, Team::Bills, IDLE_NEXT_MS, c, "bills next");
  c = nextCard(d, p, k, sat(22), ms);
  TEST_ASSERT_EQUAL_UINT32(t += IDLE_NEXT_MS, d.cardStartMs());
  assertCard(CardKind::Next, Team::Amerks, IDLE_NEXT_MS, c, "amerks next");
  c = nextCard(d, p, k, sat(22), ms);
  TEST_ASSERT_EQUAL_UINT32(t += IDLE_NEXT_MS, d.cardStartMs());
  assertCard(CardKind::Clock, Team::Bills, IDLE_CLOCK_MS, c, "clock: the hold did not advance the slogan");
  c = nextCard(d, p, k, sat(22), ms);
  assertCard(CardKind::Final, Team::Sabres, IDLE_FINAL_MS, c, "next cycle");
  TEST_ASSERT_EQUAL((int)Team::Sabres, (int)d.clockTeam());   // the real wrap advances it
  TEST_ASSERT_EQUAL(4, buildIdlePlaylist(p, sat(22, 3), Team::Bills, out));
  assertCard(CardKind::Final, Team::Sabres, IDLE_FINAL_MS, out[0], "final 10 s");

  // with another game live the held final does not hold the screen alone
  setBills(k, GameState::In, 0, "Q2");
  freshOf(k, Team::Bills) = 20000;
  KeptBoard k2 = k;
  setHockey(k2, Team::Sabres, GameState::In, true, 0);
  PhaseTracker q;
  q.update(k2, sat(21, 50), 20000);
  q.update(k, sat(22), 20000);
  TEST_ASSERT_TRUE(q.view(Team::Sabres).held);
  TEST_ASSERT_TRUE(q.anyLive());
  TEST_ASSERT_TRUE(buildIdlePlaylist(q, sat(22), Team::Bills, out) > 1);
  assertCard(CardKind::Final, Team::Sabres, IDLE_FINAL_MS, out[0], "not alone while live");
}

void test_idle_clock_only_60s_slogan_advances() {
  KeptBoard k;   // deep off-season: nothing within 21 days
  setBills(k, GameState::None, 0);
  setHockey(k, Team::Sabres, GameState::None, true, 0);
  setHockey(k, Team::Amerks, GameState::Pre, false, sat(12) + 40 * 86400);
  PhaseTracker p;
  uint32_t ms = 500;
  p.update(k, sat(12), ms);
  Card out[8];
  TEST_ASSERT_EQUAL(1, buildIdlePlaylist(p, sat(12), Team::Sabres, out));
  assertCard(CardKind::Clock, Team::Sabres, CLOCK_ONLY_MS, out[0], "clock only");
  Director d;
  Card c = d.tick(p, DEF_ORDER, sat(12), ms);
  assertCard(CardKind::Clock, Team::Bills, CLOCK_ONLY_MS, c, "first clock");
  TEST_ASSERT_FALSE(d.isFeatured(Team::Bills));   // the clock card features no team
  const Team next[4] = {Team::Sabres, Team::Amerks, Team::Bills, Team::Sabres};
  for (int i = 0; i < 4; i++) {
    c = nextCard(d, p, k, sat(12), ms);
    assertCard(CardKind::Clock, next[i], CLOCK_ONLY_MS, c, "slogan advances");
    TEST_ASSERT_EQUAL((int)next[i], (int)d.clockTeam());
    TEST_ASSERT_EQUAL_UINT32(500 + (i + 1) * CLOCK_ONLY_MS, d.cardStartMs());
  }
}

void test_idle_card_cut_when_phase_changes() {
  KeptBoard k;
  setHockey(k, Team::Sabres, GameState::Pre, true, sat(19));
  setBills(k, GameState::Pre, sun(13));
  setHockey(k, Team::Amerks, GameState::Pre, false, sun(15));
  PhaseTracker p;
  uint32_t ms = 1000;
  p.update(k, sat(7, 59), ms);
  Director d;
  Card c = d.tick(p, DEF_ORDER, sat(7, 59), ms);
  assertCard(CardKind::Next, Team::Sabres, IDLE_NEXT_MS, c, "sabres next");
  ms = 5000;   // 08:00: the Sabres card no longer fits and ends at once
  p.update(k, sat(8), ms);
  c = d.tick(p, DEF_ORDER, sat(8), ms);
  assertCard(CardKind::Today, Team::Sabres, IDLE_TODAY_MS, c, "cut to game day");
  TEST_ASSERT_EQUAL_UINT32(5000, d.cardStartMs());
  // a card that still fits is not cut: Bills next runs its full 12 s, then the list goes on after it
  c = nextCard(d, p, k, sat(8), ms);
  assertCard(CardKind::Next, Team::Bills, IDLE_NEXT_MS, c, "bills next");
  TEST_ASSERT_EQUAL_UINT32(20000, d.cardStartMs());
  setHockey(k, Team::Sabres, GameState::Pre, true, sat(19, 1));   // still today: no cut
  c = nextCard(d, p, k, sat(8), ms);
  TEST_ASSERT_EQUAL_UINT32(32000, d.cardStartMs());
  assertCard(CardKind::Next, Team::Amerks, IDLE_NEXT_MS, c, "amerks next");
}

void test_idle_no_clock_shows_next_and_clock_cards() {
  KeptBoard k;
  setBills(k, GameState::Pre, sun(13));
  setHockey(k, Team::Sabres, GameState::None, true, 0);
  setHockey(k, Team::Amerks, GameState::Pre, false, sat(19));
  PhaseTracker p;
  p.update(k, 0, 1000);
  Card out[8];
  TEST_ASSERT_EQUAL(3, buildIdlePlaylist(p, 0, Team::Bills, out));
  assertCard(CardKind::Next, Team::Amerks, IDLE_NEXT_MS, out[0], "next soonest");
  assertCard(CardKind::Next, Team::Bills, IDLE_NEXT_MS, out[1], "next");
  assertCard(CardKind::Clock, Team::Bills, IDLE_CLOCK_MS, out[2], "clock");
  Director d;
  assertCard(CardKind::Next, Team::Amerks, IDLE_NEXT_MS, d.tick(p, DEF_ORDER, 0, 1000), "first");
}

void test_director_restart_and_mode_change_at_boundary() {
  KeptBoard k;
  setBills(k, GameState::Pre, sun(13));
  setHockey(k, Team::Sabres, GameState::Pre, true, sat(19));
  setHockey(k, Team::Amerks, GameState::Pre, false, sun(15));
  PhaseTracker p;
  uint32_t ms = 1000;
  p.update(k, sat(18), ms);   // 60 min before: [Today S, Next B, Next A, Clock]
  Director d;
  d.tick(p, DEF_ORDER, sat(18), ms);
  Card c = nextCard(d, p, k, sat(18), ms);
  assertCard(CardKind::Next, Team::Bills, IDLE_NEXT_MS, c, "bills next");
  // restartAtFeatured: the next tick is a boundary at index 0
  d.restartAtFeatured();
  ms += 100;
  c = d.tick(p, DEF_ORDER, sat(18), ms);
  assertCard(CardKind::Today, Team::Sabres, IDLE_TODAY_MS, c, "restart");
  TEST_ASSERT_EQUAL_UINT32(ms, d.cardStartMs());
  c = nextCard(d, p, k, sat(18), ms);
  assertCard(CardKind::Next, Team::Bills, IDLE_NEXT_MS, c, "bills next 2");
  // Amerks (not on screen) goes live: the mode changes at the boundary, not before
  setHockey(k, Team::Amerks, GameState::In, true, 0);
  freshOf(k, Team::Amerks) = ms;
  const uint32_t billsStart = d.cardStartMs();
  ms += 100;
  p.update(k, sat(18), ms);
  d.tick(p, DEF_ORDER, sat(18), ms);
  TEST_ASSERT_FALSE(d.liveMode());
  TEST_ASSERT_EQUAL_UINT32(billsStart, d.cardStartMs());
  nextCard(d, p, k, sat(18), ms);
  TEST_ASSERT_EQUAL_UINT32(billsStart + IDLE_NEXT_MS, d.cardStartMs());
  TEST_ASSERT_TRUE(d.liveMode());
  // the Sabres game day card on screen when Sabres go live is cut at once
  d.restartAtFeatured();
  ms += 100;
  setHockey(k, Team::Amerks, GameState::Pre, false, sun(15));
  p.update(k, sat(18), ms);
  c = d.tick(p, DEF_ORDER, sat(18), ms);
  assertCard(CardKind::Today, Team::Sabres, IDLE_TODAY_MS, c, "sabres today");
  TEST_ASSERT_FALSE(d.liveMode());
  setHockey(k, Team::Sabres, GameState::In, true, 0);
  freshOf(k, Team::Sabres) = ms;
  ms += 100;
  p.update(k, sat(19), ms);
  d.tick(p, DEF_ORDER, sat(19), ms);
  TEST_ASSERT_EQUAL_UINT32(ms, d.cardStartMs());
  TEST_ASSERT_TRUE(d.liveMode());
}

// ------------------------------------------------------------------ director: live playlist (SPEC 8.3, 8.5, 8.6)
// A live hockey block (detail true) with a fresh poll at ms.
static HockeyState &setLiveHockey(KeptBoard &k, Team t, bool brk, uint32_t ms) {
  HockeyState &h = setHockey(k, t, GameState::In, true, 0);
  h.brk = brk;
  freshOf(k, t) = ms;
  return h;
}

// nextCard for live tests: every tick, teams in `freshMask` (teamBit) that are "in" get a fresh poll,
// so they do not go stale over long runs.
static Card nextLiveCard(Director &d, PhaseTracker &p, KeptBoard &k, int64_t now, uint32_t &ms,
                         const TeamList &order = DEF_ORDER,
                         uint64_t freshMask = M_BILLS | M_SABRES | M_AMERKS) {
  const uint32_t start = d.cardStartMs();
  for (int i = 0; i < 100000; i++) {
    ms += 100;
    for (int t = 0; t < 3; t++) {
      const Team team = THREE.t[t];
      const GameState st = t == 0 ? BILLS(k.b).state : hockeyOf(k.b, team).state;
      if ((freshMask & teamBit(team)) && st == GameState::In) freshOf(k, team) = ms;
    }
    p.update(k, now, ms);
    const Card c = d.tick(p, order, now, ms);
    if (d.cardStartMs() != start) return c;
  }
  TEST_FAIL_MESSAGE("no new card");
  return Card();
}

void test_live_single_in_play_holds() {
  KeptBoard k;
  uint32_t ms = 1000;
  setLiveHockey(k, Team::Sabres, false, ms);
  setBills(k, GameState::Pre, sun(13));
  setHockey(k, Team::Amerks, GameState::Pre, false, sun(15));
  PhaseTracker p;
  p.update(k, sat(19), ms);
  Card out[8];
  int cursor = 0;
  Team f = Team::Bills;
  TEST_ASSERT_EQUAL(1, buildLivePlaylist(p, DEF_ORDER, ms, cursor, f, out));
  assertCard(CardKind::Live, Team::Sabres, LIVE_HOLD_MS, out[0], "hold");
  TEST_ASSERT_EQUAL((int)Team::Sabres, (int)f);

  Director d;
  Card c = d.tick(p, DEF_ORDER, sat(19), ms);
  assertCard(CardKind::Live, Team::Sabres, LIVE_HOLD_MS, c, "first");
  TEST_ASSERT_TRUE(d.liveMode());
  for (int i = 1; i <= 30; i++) {
    c = nextLiveCard(d, p, k, sat(19), ms);
    assertCard(CardKind::Live, Team::Sabres, LIVE_HOLD_MS, c, "still holding");
    TEST_ASSERT_EQUAL_UINT32(1000 + i * LIVE_HOLD_MS, d.cardStartMs());
  }
  TEST_ASSERT_EQUAL((int)Team::Sabres, (int)d.featured());
  TEST_ASSERT_TRUE(d.isFeatured(Team::Sabres));
  TEST_ASSERT_FALSE(d.isFeatured(Team::Bills));
  TEST_ASSERT_EQUAL((int)Team::Bills, (int)d.clockTeam());   // the clock team does not advance in live mode
}

void test_live_single_break_rotates_others_no_clock() {
  KeptBoard k;
  uint32_t ms = 1000;
  setLiveHockey(k, Team::Sabres, true, ms);
  setBills(k, GameState::Pre, sun(13));                                    // Next
  setHockey(k, Team::Amerks, GameState::Post, true, sun(15)).usScore = 3;   // Final (not fresh: first seen post)
  PhaseTracker p;
  p.update(k, sat(20), ms);
  Card out[8];
  Team f = Team::Bills;
  int cursor = 0;
  TEST_ASSERT_EQUAL(2, buildLivePlaylist(p, DEF_ORDER, ms, cursor, f, out));
  TEST_ASSERT_EQUAL((int)Team::Sabres, (int)f);
  assertCard(CardKind::Live, Team::Sabres, LIVE_BREAK_F_MS, out[0], "F break");
  assertCard(CardKind::Final, Team::Amerks, LIVE_BREAK_OTHER_MS, out[1], "other 0: final");
  cursor = 1;
  TEST_ASSERT_EQUAL(2, buildLivePlaylist(p, DEF_ORDER, ms, cursor, f, out));
  assertCard(CardKind::Next, Team::Bills, LIVE_BREAK_OTHER_MS, out[1], "other 1: next");
  cursor = 2;
  TEST_ASSERT_EQUAL(2, buildLivePlaylist(p, DEF_ORDER, ms, cursor, f, out));
  assertCard(CardKind::Final, Team::Amerks, LIVE_BREAK_OTHER_MS, out[1], "other wraps");
  TEST_ASSERT_EQUAL(0, cursor);   // written back in range

  // director: F 12 s, other 6 s, the other card advancing one per cycle; never a clock card
  Director d;
  Card c = d.tick(p, DEF_ORDER, sat(20), ms);
  assertCard(CardKind::Live, Team::Sabres, LIVE_BREAK_F_MS, c, "F");
  const CardKind kinds[4] = {CardKind::Final, CardKind::Next, CardKind::Final, CardKind::Next};
  const Team teams[4] = {Team::Amerks, Team::Bills, Team::Amerks, Team::Bills};
  uint32_t t = 1000;
  for (int i = 0; i < 4; i++) {
    c = nextLiveCard(d, p, k, sat(20), ms);
    TEST_ASSERT_EQUAL_UINT32(t += LIVE_BREAK_F_MS, d.cardStartMs());
    assertCard(kinds[i], teams[i], LIVE_BREAK_OTHER_MS, c, "other card");
    TEST_ASSERT_TRUE(d.isFeatured(Team::Sabres));   // F stays featured while another card shows
    TEST_ASSERT_FALSE(d.isFeatured(teams[i]));
    c = nextLiveCard(d, p, k, sat(20), ms);
    TEST_ASSERT_EQUAL_UINT32(t += LIVE_BREAK_OTHER_MS, d.cardStartMs());
    assertCard(CardKind::Live, Team::Sabres, LIVE_BREAK_F_MS, c, "F again");
  }
  TEST_ASSERT_EQUAL((int)Team::Bills, (int)d.clockTeam());

  // Today counts; an AtGame team never does
  setBills(k, GameState::Pre, sat(22));   // game day
  setHockey(k, Team::Amerks, GameState::In, false, 0);
  p.update(k, sat(20), ms);
  cursor = 0;
  TEST_ASSERT_EQUAL(2, buildLivePlaylist(p, DEF_ORDER, ms, cursor, f, out));
  assertCard(CardKind::Today, Team::Bills, LIVE_BREAK_OTHER_MS, out[1], "today");
  cursor = 1;
  TEST_ASSERT_EQUAL(2, buildLivePlaylist(p, DEF_ORDER, ms, cursor, f, out));
  assertCard(CardKind::Today, Team::Bills, LIVE_BREAK_OTHER_MS, out[1], "only today, no atgame");

  // no other card at all: F holds as in play
  setBills(k, GameState::None, 0);
  p.update(k, sat(20), ms);
  TEST_ASSERT_EQUAL(1, buildLivePlaylist(p, DEF_ORDER, ms, cursor, f, out));
  assertCard(CardKind::Live, Team::Sabres, LIVE_HOLD_MS, out[0], "nothing else: hold");
}

void test_live_two_featured_by_order() {
  // SPEC 8.8 7:05 PM: Amerks (away, detail) and Sabres both in play -> Amerks featured 20 s, Sabres peek 8 s.
  KeptBoard k;
  uint32_t ms = 1000;
  setLiveHockey(k, Team::Sabres, false, ms);
  setLiveHockey(k, Team::Amerks, false, ms);
  setBills(k, GameState::Pre, sun(13));
  PhaseTracker p;
  p.update(k, sat(19, 5), ms);
  Card out[8];
  Team f = Team::Bills;
  int cursor = 0;
  TEST_ASSERT_EQUAL(2, buildLivePlaylist(p, DEF_ORDER, ms, cursor, f, out));
  TEST_ASSERT_EQUAL((int)Team::Amerks, (int)f);
  assertCard(CardKind::Live, Team::Amerks, LIVE2_F_MS, out[0], "F");
  assertCard(CardKind::Peek, Team::Sabres, LIVE2_PEEK_MS, out[1], "peek");
  const TeamList sabresFirst = {Team::Sabres, Team::Bills, Team::Amerks};
  TEST_ASSERT_EQUAL(2, buildLivePlaylist(p, sabresFirst, ms, cursor, f, out));
  TEST_ASSERT_EQUAL((int)Team::Sabres, (int)f);
  assertCard(CardKind::Live, Team::Sabres, LIVE2_F_MS, out[0], "order decides F");
  assertCard(CardKind::Peek, Team::Amerks, LIVE2_PEEK_MS, out[1], "order decides peek");

  Director d;
  Card c = d.tick(p, DEF_ORDER, sat(19, 5), ms);
  assertCard(CardKind::Live, Team::Amerks, LIVE2_F_MS, c, "first");
  uint32_t t = 1000;
  for (int i = 0; i < 3; i++) {
    c = nextLiveCard(d, p, k, sat(19, 5), ms);
    TEST_ASSERT_EQUAL_UINT32(t += LIVE2_F_MS, d.cardStartMs());
    assertCard(CardKind::Peek, Team::Sabres, LIVE2_PEEK_MS, c, "peek");
    TEST_ASSERT_TRUE(d.isFeatured(Team::Amerks));    // featured() is F, not the team on screen
    TEST_ASSERT_FALSE(d.isFeatured(Team::Sabres));
    TEST_ASSERT_EQUAL((int)Team::Amerks, (int)d.featured());
    c = nextLiveCard(d, p, k, sat(19, 5), ms);
    TEST_ASSERT_EQUAL_UINT32(t += LIVE2_PEEK_MS, d.cardStartMs());
    assertCard(CardKind::Live, Team::Amerks, LIVE2_F_MS, c, "F again");
  }
}

void test_live_break_handover_and_takeback() {
  // SPEC 8.8 7:45 PM: Amerks intermission, Sabres in play -> Sabres 20 s, Amerks END 1ST 8 s; back at the next
  // boundary after play resumes.
  KeptBoard k;
  uint32_t ms = 1000;
  setLiveHockey(k, Team::Sabres, false, ms);
  setLiveHockey(k, Team::Amerks, false, ms);
  setBills(k, GameState::Pre, sun(13));
  PhaseTracker p;
  p.update(k, sat(19, 45), ms);
  Director d;
  Card c = d.tick(p, DEF_ORDER, sat(19, 45), ms);
  assertCard(CardKind::Live, Team::Amerks, LIVE2_F_MS, c, "amerks F");
  hockeyOf(k.b, Team::Amerks).brk = true;   // intermission starts during the Amerks card
  c = nextLiveCard(d, p, k, sat(19, 45), ms);
  uint32_t t = 1000 + LIVE2_F_MS;   // the Amerks card is not cut: F changes at the boundary
  TEST_ASSERT_EQUAL_UINT32(t, d.cardStartMs());
  assertCard(CardKind::Live, Team::Sabres, LIVE2_F_MS, c, "handover: sabres 20");
  TEST_ASSERT_EQUAL((int)Team::Sabres, (int)d.featured());
  c = nextLiveCard(d, p, k, sat(19, 45), ms);
  TEST_ASSERT_EQUAL_UINT32(t += LIVE2_F_MS, d.cardStartMs());
  assertCard(CardKind::Peek, Team::Amerks, LIVE2_PEEK_MS, c, "amerks peek 8");
  c = nextLiveCard(d, p, k, sat(19, 45), ms);
  TEST_ASSERT_EQUAL_UINT32(t += LIVE2_PEEK_MS, d.cardStartMs());
  assertCard(CardKind::Live, Team::Sabres, LIVE2_F_MS, c, "sabres 20 again");
  hockeyOf(k.b, Team::Amerks).brk = false;   // play resumes during the Sabres card
  c = nextLiveCard(d, p, k, sat(19, 45), ms);
  TEST_ASSERT_EQUAL_UINT32(t += LIVE2_F_MS, d.cardStartMs());
  assertCard(CardKind::Live, Team::Amerks, LIVE2_F_MS, c, "takeback: amerks 20");
  TEST_ASSERT_EQUAL((int)Team::Amerks, (int)d.featured());
  c = nextLiveCard(d, p, k, sat(19, 45), ms);
  TEST_ASSERT_EQUAL_UINT32(t += LIVE2_F_MS, d.cardStartMs());
  assertCard(CardKind::Peek, Team::Sabres, LIVE2_PEEK_MS, c, "sabres peek");

  // takeback when play resumes during the Amerks peek: at the end of the peek, Amerks 20
  hockeyOf(k.b, Team::Amerks).brk = true;
  c = nextLiveCard(d, p, k, sat(19, 45), ms);
  assertCard(CardKind::Live, Team::Sabres, LIVE2_F_MS, c, "handover 2");
  c = nextLiveCard(d, p, k, sat(19, 45), ms);
  assertCard(CardKind::Peek, Team::Amerks, LIVE2_PEEK_MS, c, "amerks peek 2");
  t = d.cardStartMs();
  hockeyOf(k.b, Team::Amerks).brk = false;
  c = nextLiveCard(d, p, k, sat(19, 45), ms);
  TEST_ASSERT_EQUAL_UINT32(t + LIVE2_PEEK_MS, d.cardStartMs());
  assertCard(CardKind::Live, Team::Amerks, LIVE2_F_MS, c, "takeback after the peek");
}

void test_live_three_games_16_10_8() {
  KeptBoard k;
  uint32_t ms = 1000;
  setLiveHockey(k, Team::Sabres, false, ms);
  setLiveHockey(k, Team::Amerks, false, ms);
  setBills(k, GameState::In, 0, "Q2");
  freshOf(k, Team::Bills) = ms;
  PhaseTracker p;
  p.update(k, sat(19, 30), ms);
  Card out[8];
  Team f = Team::Bills;
  int cursor = 0;
  TEST_ASSERT_EQUAL(3, buildLivePlaylist(p, DEF_ORDER, ms, cursor, f, out));
  TEST_ASSERT_EQUAL((int)Team::Amerks, (int)f);
  assertCard(CardKind::Live, Team::Amerks, LIVE3_F_MS, out[0], "F 16");
  assertCard(CardKind::Peek, Team::Bills, LIVE3_SECOND_MS, out[1], "second 10");
  assertCard(CardKind::Peek, Team::Sabres, LIVE3_THIRD_MS, out[2], "third 8");

  Director d;
  Card c = d.tick(p, DEF_ORDER, sat(19, 30), ms);
  assertCard(CardKind::Live, Team::Amerks, LIVE3_F_MS, c, "first");
  uint32_t t = 1000;
  for (int i = 0; i < 2; i++) {
    c = nextLiveCard(d, p, k, sat(19, 30), ms);
    TEST_ASSERT_EQUAL_UINT32(t += LIVE3_F_MS, d.cardStartMs());
    assertCard(CardKind::Peek, Team::Bills, LIVE3_SECOND_MS, c, "bills peek");
    c = nextLiveCard(d, p, k, sat(19, 30), ms);
    TEST_ASSERT_EQUAL_UINT32(t += LIVE3_SECOND_MS, d.cardStartMs());
    assertCard(CardKind::Peek, Team::Sabres, LIVE3_THIRD_MS, c, "sabres peek");
    c = nextLiveCard(d, p, k, sat(19, 30), ms);
    TEST_ASSERT_EQUAL_UINT32(t += LIVE3_THIRD_MS, d.cardStartMs());   // 34 s cycle
    assertCard(CardKind::Live, Team::Amerks, LIVE3_F_MS, c, "F again");
  }

  // Amerks in a break: F = Bills (next in order in play); second and third keep `order`
  hockeyOf(k.b, Team::Amerks).brk = true;
  p.update(k, sat(19, 30), ms);
  TEST_ASSERT_EQUAL(3, buildLivePlaylist(p, DEF_ORDER, ms, cursor, f, out));
  TEST_ASSERT_EQUAL((int)Team::Bills, (int)f);
  assertCard(CardKind::Live, Team::Bills, LIVE3_F_MS, out[0], "F bills");
  assertCard(CardKind::Peek, Team::Amerks, LIVE3_SECOND_MS, out[1], "amerks second");
  assertCard(CardKind::Peek, Team::Sabres, LIVE3_THIRD_MS, out[2], "sabres third");

  // two live + a final in its peek window: the final is last (even when first in order), 8 s
  KeptBoard j;
  setLiveHockey(j, Team::Amerks, false, ms);
  setLiveHockey(j, Team::Sabres, false, ms);
  setBills(j, GameState::In, 0, "Q3");
  freshOf(j, Team::Bills) = ms;
  PhaseTracker q;
  q.update(j, sat(21, 30), ms);
  setHockey(j, Team::Sabres, GameState::Post, true, sun(19)).usScore = 4;
  q.update(j, sat(21, 40), ms + 100);
  TEST_ASSERT_TRUE(q.view(Team::Sabres).peek);
  const TeamList sabresFirst = {Team::Sabres, Team::Bills, Team::Amerks};
  TEST_ASSERT_EQUAL(3, buildLivePlaylist(q, sabresFirst, ms, cursor, f, out));
  TEST_ASSERT_EQUAL((int)Team::Bills, (int)f);
  assertCard(CardKind::Live, Team::Bills, LIVE3_F_MS, out[0], "F bills 16");
  assertCard(CardKind::Peek, Team::Amerks, LIVE3_SECOND_MS, out[1], "amerks peek 10");
  assertCard(CardKind::Final, Team::Sabres, LIVE2_PEEK_MS, out[2], "peek final last, 8");
  // one live + two finals in their peek window: each final 8 s
  setBills(j, GameState::Post, sun(13));
  q.update(j, sat(21, 41), ms + 200);
  TEST_ASSERT_TRUE(q.view(Team::Bills).peek);
  TEST_ASSERT_EQUAL(3, buildLivePlaylist(q, sabresFirst, ms, cursor, f, out));
  TEST_ASSERT_EQUAL((int)Team::Amerks, (int)f);
  assertCard(CardKind::Live, Team::Amerks, LIVE3_F_MS, out[0], "F amerks 16");
  assertCard(CardKind::Final, Team::Sabres, LIVE2_PEEK_MS, out[1], "final 8 (order)");
  assertCard(CardKind::Final, Team::Bills, LIVE2_PEEK_MS, out[2], "final 8");
}

void test_live_stale_counts_as_break_for_featuring() {
  KeptBoard k;
  uint32_t ms = 1000;
  setLiveHockey(k, Team::Amerks, false, 0);   // never fresh -> stale
  setLiveHockey(k, Team::Sabres, false, ms);
  setBills(k, GameState::Pre, sun(13));
  PhaseTracker p;
  p.update(k, sat(19, 30), ms);
  TEST_ASSERT_TRUE(p.view(Team::Amerks).stale);
  Card out[8];
  Team f = Team::Bills;
  int cursor = 0;
  TEST_ASSERT_EQUAL(2, buildLivePlaylist(p, DEF_ORDER, ms, cursor, f, out));
  TEST_ASSERT_EQUAL((int)Team::Sabres, (int)f);
  assertCard(CardKind::Live, Team::Sabres, LIVE2_F_MS, out[0], "in-play sabres featured");
  assertCard(CardKind::Peek, Team::Amerks, LIVE2_PEEK_MS, out[1], "stale amerks peeks");

  // the director: Amerks goes stale after LIVE_STALE_MS without a fresh poll -> handover at the boundary
  KeptBoard j;
  ms = 1000;
  setLiveHockey(j, Team::Amerks, false, ms);
  setLiveHockey(j, Team::Sabres, false, ms);
  setBills(j, GameState::Pre, sun(13));
  PhaseTracker q;
  q.update(j, sat(19, 30), ms);
  Director d;
  Card c = d.tick(q, DEF_ORDER, sat(19, 30), ms);
  assertCard(CardKind::Live, Team::Amerks, LIVE2_F_MS, c, "amerks F while fresh");
  const uint64_t sabresOnly = teamBit(Team::Sabres);
  for (int i = 0; i < 40 && d.featured() == Team::Amerks; i++)
    c = nextLiveCard(d, q, j, sat(19, 30), ms, DEF_ORDER, sabresOnly);
  TEST_ASSERT_TRUE(q.view(Team::Amerks).stale);
  TEST_ASSERT_EQUAL((int)Team::Sabres, (int)d.featured());
  assertCard(CardKind::Live, Team::Sabres, LIVE2_F_MS, c, "sabres F once amerks is stale");
  TEST_ASSERT_TRUE(ms - 1000 >= LIVE_STALE_MS);

  // all live games stale: the first live team in order
  KeptBoard s;
  setLiveHockey(s, Team::Amerks, false, 0);
  setLiveHockey(s, Team::Sabres, false, 0);
  PhaseTracker r;
  r.update(s, sat(19, 30), 5000);
  TEST_ASSERT_EQUAL(2, buildLivePlaylist(r, DEF_ORDER, 5000, cursor, f, out));
  TEST_ASSERT_EQUAL((int)Team::Amerks, (int)f);
  // a single stale game counts as in a break: F break screen and other cards
  setBills(s, GameState::Pre, sun(13));
  setHockey(s, Team::Amerks, GameState::Pre, false, sun(15));
  r.update(s, sat(19, 30), 5000);
  cursor = 0;
  TEST_ASSERT_EQUAL(2, buildLivePlaylist(r, DEF_ORDER, 5000, cursor, f, out));
  assertCard(CardKind::Live, Team::Sabres, LIVE_BREAK_F_MS, out[0], "stale single: break screen");
  assertCard(CardKind::Next, Team::Bills, LIVE_BREAK_OTHER_MS, out[1], "stale single: other card");
}

void test_live_final_takes_peek_slot_3min_then_leaves() {
  // SPEC 8.8 9:40 PM: Sabres win while Amerks is live -> the final takes the peek slot for 3 min, then Amerks alone.
  KeptBoard k;
  uint32_t ms = 1000;
  setLiveHockey(k, Team::Sabres, false, ms);
  setLiveHockey(k, Team::Amerks, false, ms);
  setBills(k, GameState::Pre, sun(13));
  PhaseTracker p;
  p.update(k, sat(21, 40), ms);
  Director d;
  Card c = d.tick(p, DEF_ORDER, sat(21, 40), ms);
  assertCard(CardKind::Live, Team::Amerks, LIVE2_F_MS, c, "amerks F");
  c = nextLiveCard(d, p, k, sat(21, 40), ms);
  assertCard(CardKind::Peek, Team::Sabres, LIVE2_PEEK_MS, c, "sabres peek");
  // the Sabres game ends during its peek: the peek no longer fits and is cut at once
  setHockey(k, Team::Sabres, GameState::Post, true, sun(19)).usScore = 4;
  const uint32_t postMs = ms + 100;
  c = nextLiveCard(d, p, k, sat(21, 40), ms);
  TEST_ASSERT_EQUAL_UINT32(postMs, d.cardStartMs());
  TEST_ASSERT_TRUE(p.view(Team::Sabres).peek);
  assertCard(CardKind::Live, Team::Amerks, LIVE2_F_MS, c, "cut back to F");
  int finals = 0;
  uint32_t t = postMs;
  for (;;) {
    c = nextLiveCard(d, p, k, sat(21, 40), ms);
    if (c.dwellMs == LIVE_HOLD_MS) break;
    TEST_ASSERT_EQUAL_UINT32(t += LIVE2_F_MS, d.cardStartMs());
    assertCard(CardKind::Final, Team::Sabres, LIVE2_PEEK_MS, c, "final in the peek slot, 8 s");
    TEST_ASSERT_TRUE(p.view(Team::Sabres).peek);
    finals++;
    c = nextLiveCard(d, p, k, sat(21, 40), ms);
    TEST_ASSERT_EQUAL_UINT32(t += LIVE2_PEEK_MS, d.cardStartMs());
    assertCard(CardKind::Live, Team::Amerks, LIVE2_F_MS, c, "F 20");
  }
  // 28 s cycles from postMs: finals at +20 s, +48 s, ..., +160 s (6); the F card started at +168 s ends at +188 s,
  // after the peek window (FINAL_PEEK_S): from then on Amerks holds alone (the win's hold waits until nothing is live)
  TEST_ASSERT_EQUAL(6, finals);
  TEST_ASSERT_EQUAL_UINT32(postMs + 188000, d.cardStartMs());
  TEST_ASSERT_FALSE(p.view(Team::Sabres).peek);
  assertCard(CardKind::Live, Team::Amerks, LIVE_HOLD_MS, c, "amerks alone holds");
  for (int i = 0; i < 20; i++) {
    c = nextLiveCard(d, p, k, sat(21, 40), ms);
    assertCard(CardKind::Live, Team::Amerks, LIVE_HOLD_MS, c, "still alone");
  }
  // ... until F is in a break: then the (no longer peek) final is an "other" card
  hockeyOf(k.b, Team::Amerks).brk = true;
  c = nextLiveCard(d, p, k, sat(21, 40), ms);
  assertCard(CardKind::Live, Team::Amerks, LIVE_BREAK_F_MS, c, "F break");
  c = nextLiveCard(d, p, k, sat(21, 40), ms);
  assertCard(CardKind::Final, Team::Sabres, LIVE_BREAK_OTHER_MS, c, "final as other card");
}

void test_live_amerks_home_atgame_never_slotted() {
  // Review Focus 5 / SPEC 8.6, R5: Amerks home (detail:false) with a score, Sabres in play -> Sabres alone holds.
  KeptBoard k;
  uint32_t ms = 1000;
  HockeyState &a = setHockey(k, Team::Amerks, GameState::In, false, 0);
  a.usScore = 2;
  a.oppScore = 1;
  freshOf(k, Team::Amerks) = ms;
  setLiveHockey(k, Team::Sabres, false, ms);
  setBills(k, GameState::Pre, sun(13));
  PhaseTracker p;
  p.update(k, sat(19, 30), ms);
  TEST_ASSERT_EQUAL((int)Phase::AtGame, (int)p.view(Team::Amerks).phase);
  Card out[8];
  Team f = Team::Amerks;
  int cursor = 0;
  TEST_ASSERT_EQUAL(1, buildLivePlaylist(p, DEF_ORDER, ms, cursor, f, out));
  TEST_ASSERT_EQUAL((int)Team::Sabres, (int)f);
  assertCard(CardKind::Live, Team::Sabres, LIVE_HOLD_MS, out[0], "sabres alone");
  Director d;
  Card c = d.tick(p, DEF_ORDER, sat(19, 30), ms);
  for (int i = 0; i < 10; i++) {
    assertCard(CardKind::Live, Team::Sabres, LIVE_HOLD_MS, c, "sabres holds");
    TEST_ASSERT_FALSE(d.isFeatured(Team::Amerks));
    c = nextLiveCard(d, p, k, sat(19, 30), ms);
  }
  // Sabres intermission: other cards exclude the at-game card
  hockeyOf(k.b, Team::Sabres).brk = true;
  for (int i = 0; i < 6; i++) {
    c = nextLiveCard(d, p, k, sat(19, 30), ms);
    TEST_ASSERT_TRUE(c.team != Team::Amerks);
    TEST_ASSERT_TRUE(c.kind != CardKind::AtGame && c.kind != CardKind::Clock);
  }
  // with no live game the at-game card is in the idle rotation (8.2 #3)
  setHockey(k, Team::Sabres, GameState::Pre, true, sun(19));
  p.update(k, sat(19, 30), ms);
  TEST_ASSERT_FALSE(p.anyLive());
  TEST_ASSERT_EQUAL(0, buildLivePlaylist(p, DEF_ORDER, ms, cursor, f, out));
}

void test_live_to_idle_when_last_game_ends() {
  // SPEC 8.8 9:50 PM: the last live game goes final -> that final alone for its hold (a win: 45 min), then the idle
  // rotation.
  KeptBoard k;
  uint32_t ms = 1000;
  setLiveHockey(k, Team::Amerks, false, ms);
  setHockey(k, Team::Sabres, GameState::Post, true, sun(19)).usScore = 4;   // seen post at 21:40: not held
  setBills(k, GameState::Pre, sun(13));
  PhaseTracker p;
  p.update(k, sat(21, 40), ms);
  Director d;
  Card c = d.tick(p, DEF_ORDER, sat(21, 40), ms);
  assertCard(CardKind::Live, Team::Amerks, LIVE_HOLD_MS, c, "amerks alone");
  for (int i = 0; i < 5; i++) c = nextLiveCard(d, p, k, sat(21, 40), ms);
  HockeyState &a = setHockey(k, Team::Amerks, GameState::Post, true, sun(15));
  a.usScore = 3;
  a.oppScore = 2;
  ms += 50;   // mid-card: the live card no longer fits, so the cut is immediate
  p.update(k, sat(21, 50), ms);
  c = d.tick(p, DEF_ORDER, sat(21, 50), ms);
  TEST_ASSERT_EQUAL_UINT32(ms, d.cardStartMs());
  TEST_ASSERT_FALSE(d.liveMode());
  assertCard(CardKind::Final, Team::Amerks, HOLD_WIN_MS, c, "held final alone 45 min");
  uint32_t t = ms;
  c = nextCard(d, p, k, sat(21, 50), ms);
  TEST_ASSERT_EQUAL_UINT32(t += HOLD_WIN_MS, d.cardStartMs());
  assertCard(CardKind::Final, Team::Amerks, IDLE_FINAL_MS, c, "amerks final 10");
  c = nextCard(d, p, k, sat(21, 50), ms);
  TEST_ASSERT_EQUAL_UINT32(t += IDLE_FINAL_MS, d.cardStartMs());
  assertCard(CardKind::Final, Team::Sabres, IDLE_FINAL_MS, c, "sabres final 10");
  c = nextCard(d, p, k, sat(21, 50), ms);
  assertCard(CardKind::Next, Team::Bills, IDLE_NEXT_MS, c, "bills next");
  c = nextCard(d, p, k, sat(21, 50), ms);
  assertCard(CardKind::Clock, Team::Bills, IDLE_CLOCK_MS, c, "clock: slogan not advanced by live mode");
}

// ------------------------------------------------------------------ card renderer (Task 5.6; SPEC 5.2-5.5, 8.3)
static void assertSameFrame(const Frame &want, const Frame &got, const char *msg) {
  TEST_ASSERT_EQUAL_MESSAGE(0, memcmp(want.rgb, got.rgb, sizeof want.rgb), msg);
}

static Card mkCard(CardKind kind, Team t) {
  Card c;
  c.kind = kind;
  c.team = t;
  c.dwellMs = 1000;
  return c;
}

static EventEnd goalEnd(Team t, uint32_t endMs) {
  EventEnd e;
  e.valid = true;
  e.team = t;
  e.anim = AnimId::HockeyGoal;
  e.featured = true;
  e.endMs = endMs;
  return e;
}

// A live Sabres board (SEA, 3-2, 2ND 8:42) updated into a tracker at `ms` with a fresh poll.
struct CardRig {
  KeptBoard k;
  PhaseTracker p;
  AltTracker alt;
  Frame got, want;
  HockeyState &s;
  CardRig() : s(setLiveHockey(k, Team::Sabres, false, 1000)) {
    HockeyState h = hkState(3, 2, "SEA", HK_SEA, "2ND", "8:42");
    h.brk = false;
    s = h;
    s.valid = true;
    s.state = GameState::In;
    s.detail = true;
    p.update(k, sat(19), 1000);
  }
  void draw(CardKind kind, Team t, uint32_t ms) { renderCard(got, mkCard(kind, t), k, p, alt, sat(19), ms); }
};

void test_card_hockey_live_alternates_pp_then_clock() {
  static CardRig r;
  r.s.pp = PpSide::Us;
  snprintf(r.s.ppClock, sizeof r.s.ppClock, "1:32");
  // The tracker is not consulted for the alternation: only the global ms (a held card restarts every second).
  const uint32_t msList[] = {0, 3999, 4000, 5999, 6000, 6001, 10000, 12000 + 3999, 12000 + 4000};
  for (uint32_t ms : msList) {
    r.draw(CardKind::Live, Team::Sabres, ms);
    if (ms % 6000 < HK_ALT_CLOCK_MS) hkLive(r.want, Team::Sabres, r.s, HkLine::Clock, "", 0);
    else hkLive(r.want, Team::Sabres, r.s, HkLine::Alt, "PP 1:32", COLOR_YELLOW);
    char msg[40];
    snprintf(msg, sizeof msg, "ms %u", (unsigned)ms);
    assertSameFrame(r.want, r.got, msg);
  }
  // PK in red; no PP and no scorer: Clock stays on.
  r.s.pp = PpSide::Opp;
  r.draw(CardKind::Live, Team::Sabres, 5000);
  hkLive(r.want, Team::Sabres, r.s, HkLine::Alt, "PK 1:32", COLOR_RED);
  assertSameFrame(r.want, r.got, "pk");
  r.s.pp = PpSide::None;
  r.draw(CardKind::Live, Team::Sabres, 5000);
  hkLive(r.want, Team::Sabres, r.s, HkLine::Clock, "", 0);
  assertSameFrame(r.want, r.got, "no alternate");
}

void test_card_hockey_live_scorer_window_30s() {
  static CardRig r;
  snprintf(r.s.who, sizeof r.s.who, "Thompson");
  TEST_ASSERT_EQUAL_UINT32(30000, HK_SCORER_WINDOW_MS);
  r.alt.update(r.k, goalEnd(Team::Sabres, 10000), 10000);
  TEST_ASSERT_TRUE(r.alt.scorer(Team::Sabres, 39999));
  TEST_ASSERT_FALSE(r.alt.scorer(Team::Sabres, 40000));
  TEST_ASSERT_TRUE(r.alt.scorer(Team::Sabres, 10000));
  TEST_ASSERT_TRUE(r.alt.scorer(Team::Sabres, 10000 + HK_SCORER_WINDOW_MS - 1));
  TEST_ASSERT_FALSE(r.alt.scorer(Team::Sabres, 10000 + HK_SCORER_WINDOW_MS));
  TEST_ASSERT_FALSE(r.alt.scorer(Team::Amerks, 10000));
  TEST_ASSERT_FALSE(r.alt.scorer(Team::Bills, 10000));
  r.draw(CardKind::Live, Team::Sabres, 10000);   // 10000 % 6000 = 4000: the alt half
  hkLive(r.want, Team::Sabres, r.s, HkLine::Alt, "THOMPSON", catalog(Team::Sabres).text);
  assertSameFrame(r.want, r.got, "scorer in the alt half");
  r.draw(CardKind::Live, Team::Sabres, 12000);
  hkLive(r.want, Team::Sabres, r.s, HkLine::Clock, "", 0);
  assertSameFrame(r.want, r.got, "clock half");
  // Window over (30 s after the animation ended): the scorer line is gone.
  r.alt.update(r.k, goalEnd(Team::Sabres, 10000), 40000);
  r.draw(CardKind::Live, Team::Sabres, 40000);   // 40000 % 6000 = 4000: the alt half, nothing applies
  hkLive(r.want, Team::Sabres, r.s, HkLine::Clock, "", 0);
  assertSameFrame(r.want, r.got, "after the window");
  // A power play takes the slot every cycle while the scorer waits; a WIN end does not open the window.
  r.s.pp = PpSide::Us;
  r.alt.update(r.k, goalEnd(Team::Sabres, 200000), 200000);
  r.draw(CardKind::Live, Team::Sabres, 202000 + 6000);   // cycle 34: PP
  hkLive(r.want, Team::Sabres, r.s, HkLine::Alt, "POWER PLAY", COLOR_YELLOW);
  assertSameFrame(r.want, r.got, "pp on an even cycle");
  r.draw(CardKind::Live, Team::Sabres, 202000);   // cycle 33: still the PP
  assertSameFrame(r.want, r.got, "pp on an odd cycle too");
  r.s.pp = PpSide::None;   // PP over, still inside the scorer window: the scorer is back
  r.draw(CardKind::Live, Team::Sabres, 202000);
  hkLive(r.want, Team::Sabres, r.s, HkLine::Alt, "THOMPSON", catalog(Team::Sabres).text);
  assertSameFrame(r.want, r.got, "scorer after the pp");
  EventEnd win = goalEnd(Team::Amerks, 300000);
  win.anim = AnimId::HockeyWin;
  r.alt.update(r.k, win, 300000);
  TEST_ASSERT_FALSE(r.alt.scorer(Team::Amerks, 300000));
}

// PP, a recent scorer and SOG all apply: the PP has the alternate to itself; once it ends the scorer and SOG take turns.
void test_card_hockey_live_rotates_pp_scorer_sog() {
  static CardRig r;
  r.s.pp = PpSide::Us;
  snprintf(r.s.ppClock, sizeof r.s.ppClock, "1:32");
  snprintf(r.s.who, sizeof r.s.who, "Thompson");
  r.s.sogKnown = true;
  r.s.sogUs = 9;
  r.s.sogOpp = 4;
  r.alt.update(r.k, goalEnd(Team::Sabres, 10000), 10000);   // scorer window 10000..40000
  struct Step { uint32_t cycle; const char *text; uint32_t color; };
  const Step steps[] = {{3, "PP 1:32", COLOR_YELLOW}, {4, "PP 1:32", COLOR_YELLOW}, {5, "PP 1:32", COLOR_YELLOW},
                        {6, "PP 1:32", COLOR_YELLOW}};
  for (const Step &st : steps) {
    r.draw(CardKind::Live, Team::Sabres, st.cycle * 6000 + 5000);   // the alt half of the cycle
    hkLive(r.want, Team::Sabres, r.s, HkLine::Alt, st.text, st.color);
    assertSameFrame(r.want, r.got, st.text);
    r.draw(CardKind::Live, Team::Sabres, st.cycle * 6000 + 1000);   // the clock half
    hkLive(r.want, Team::Sabres, r.s, HkLine::Clock, "", 0);
    assertSameFrame(r.want, r.got, "clock half");
  }
  // PP over inside the scorer window: the scorer and SOG alternate.
  r.s.pp = PpSide::None;
  r.draw(CardKind::Live, Team::Sabres, 4 * 6000 + 5000);
  hkLive(r.want, Team::Sabres, r.s, HkLine::Alt, "THOMPSON", catalog(Team::Sabres).text);
  assertSameFrame(r.want, r.got, "scorer+sog even");
  r.draw(CardKind::Live, Team::Sabres, 5 * 6000 + 5000);
  hkLive(r.want, Team::Sabres, r.s, HkLine::Sog, "", 0);
  assertSameFrame(r.want, r.got, "scorer+sog odd");
  // Scorer window over, PP back: PP every cycle, SOG suspended.
  r.s.pp = PpSide::Us;
  r.alt.update(r.k, goalEnd(Team::Sabres, 10000), 80000);
  r.draw(CardKind::Live, Team::Sabres, 100 * 6000 + 5000);
  hkLive(r.want, Team::Sabres, r.s, HkLine::Alt, "PP 1:32", COLOR_YELLOW);
  assertSameFrame(r.want, r.got, "pp+sog even");
  r.draw(CardKind::Live, Team::Sabres, 101 * 6000 + 5000);
  assertSameFrame(r.want, r.got, "pp+sog odd: still the pp");
  // Only SOG: every cycle.
  r.s.pp = PpSide::None;
  r.draw(CardKind::Live, Team::Sabres, 100 * 6000 + 5000);
  hkLive(r.want, Team::Sabres, r.s, HkLine::Sog, "", 0);
  assertSameFrame(r.want, r.got, "sog only");
  TEST_ASSERT_TRUE(anyLit(r.got, 13, 24, 19, 31));   // "9" under our score (x16)
  TEST_ASSERT_TRUE(anyLit(r.got, 45, 24, 51, 31));   // "4" under theirs (x48)
  // Unknown shots: no SOG line (and never SOG 0-0); nothing else applies, so the clock stays on.
  r.s.sogKnown = false;
  r.s.sogUs = r.s.sogOpp = 0;
  r.draw(CardKind::Live, Team::Sabres, 100 * 6000 + 5000);
  hkLive(r.want, Team::Sabres, r.s, HkLine::Clock, "", 0);
  assertSameFrame(r.want, r.got, "unknown shots: clock");
}

// The Amerks live card: the period only on the status line (the HockeyTech clock is stale), and the power play inferred
// from the ppc counts (AltTracker -> AhlPpTracker) through the same PP/PK alternate as the Sabres, with no time.
struct AmerksRig {
  KeptBoard k;
  PhaseTracker p;
  AltTracker alt;
  Frame got, want;
  HockeyState &s;
  AmerksRig() : s(setLiveHockey(k, Team::Amerks, false, 1000)) {
    s = hkState(2, 1, "HFD", HK_HFD, "2ND", "14:07");
    s.ppcKnown = true;
    s.ppcUs = 6;
    s.ppcOpp = 5;
    s.ppcUsGoals = 0;
    s.ppcOppGoals = 1;
    p.update(k, sat(19), 1000);
  }
  void draw(CardKind kind, uint32_t ms) { renderCard(got, mkCard(kind, Team::Amerks), k, p, alt, sat(19), ms); }
};

void test_card_amerks_live_period_only() {
  static AmerksRig r;
  r.draw(CardKind::Live, 1000);   // the clock half
  HockeyState blank = r.s;
  blank.clock[0] = 0;
  TEST_ASSERT_TRUE(anyLit(r.got, 24, 13, 41, 20));              // 2ND between the scores
  TEST_ASSERT_FALSE(anyLit(r.got, 0, 24, 63, 31));              // unknown shots: the bottom row is blank, no 14:07
  hkLive(r.want, Team::Amerks, blank, HkLine::Clock, "", 0);
  assertSameFrame(r.want, r.got, "amerks: same as no clock at all");
  // The Sabres keep their clock.
  hkLive(r.want, Team::Sabres, r.s, HkLine::Clock, "", 0);
  TEST_ASSERT_TRUE(anyLit(r.want, 32, 24, 63, 31));
}

void test_card_amerks_inferred_pp_alternate() {
  static AmerksRig r;
  r.alt.update(r.k, EventEnd(), 1000);   // baseline
  TEST_ASSERT_EQUAL((int)PpSide::None, (int)r.alt.inferredPp(Team::Amerks));
  r.draw(CardKind::Live, 5000);          // alt half, nothing applies (no sog, no scorer): the period line
  hkLive(r.want, Team::Amerks, r.s, HkLine::Clock, "", 0);
  assertSameFrame(r.want, r.got, "no pp yet");
  r.s.ppcUs = 7;                         // they took a penalty
  r.alt.update(r.k, EventEnd(), 21000);
  TEST_ASSERT_EQUAL((int)PpSide::Us, (int)r.alt.inferredPp(Team::Amerks));
  TEST_ASSERT_EQUAL((int)PpSide::None, (int)r.s.pp);   // the kept block is untouched
  HockeyState pp = r.s;
  pp.pp = PpSide::Us;
  r.s.sogKnown = true;                   // SOG waits while the power play holds the slot
  r.s.sogUs = 9;
  r.s.sogOpp = 4;
  pp.sogKnown = true;
  pp.sogUs = 9;
  pp.sogOpp = 4;
  for (uint32_t cycle : {4u, 5u, 6u}) {
    r.draw(CardKind::Live, cycle * 6000 + 5000);
    hkLive(r.want, Team::Amerks, pp, HkLine::Alt, "POWER PLAY", COLOR_YELLOW);
    assertSameFrame(r.want, r.got, "POWER PLAY every cycle");
    r.draw(CardKind::Live, cycle * 6000 + 1000);
    hkLive(r.want, Team::Amerks, pp, HkLine::Clock, "", 0);   // rails + period only
    assertSameFrame(r.want, r.got, "clock half with the rail");
    TEST_ASSERT_TRUE(anyLit(r.got, 0, 11, 1, 22));
  }
  // A PP goal ends it: the row stays on the period + shots screen in both halves (SOG is not an Amerks alternate).
  r.s.ppcUsGoals = 1;
  r.alt.update(r.k, EventEnd(), 41000);
  TEST_ASSERT_EQUAL((int)PpSide::None, (int)r.alt.inferredPp(Team::Amerks));
  for (uint32_t ms : {7u * 6000 + 5000, 7u * 6000 + 1000}) {
    r.draw(CardKind::Live, ms);
    hkLive(r.want, Team::Amerks, r.s, HkLine::Clock, "", 0);
    assertSameFrame(r.want, r.got, "period + shots after the pp");
    TEST_ASSERT_TRUE(anyLit(r.got, 13, 24, 19, 31));   // 9 under our score
    TEST_ASSERT_TRUE(anyLit(r.got, 45, 24, 51, 31));   // 4 under theirs
  }
  // Their opportunity: PEN KILL in red, no time.
  r.s.ppcOpp = 6;
  r.alt.update(r.k, EventEnd(), 61000);
  TEST_ASSERT_EQUAL((int)PpSide::Opp, (int)r.alt.inferredPp(Team::Amerks));
  HockeyState pk = r.s;
  pk.pp = PpSide::Opp;
  r.draw(CardKind::Live, 8 * 6000 + 5000);
  hkLive(r.want, Team::Amerks, pk, HkLine::Alt, "PEN KILL", COLOR_RED);
  assertSameFrame(r.want, r.got, "PEN KILL");
  // Into the break: over (the intermission screens are unchanged).
  r.s.brk = true;
  r.alt.update(r.k, EventEnd(), 81000);
  TEST_ASSERT_EQUAL((int)PpSide::None, (int)r.alt.inferredPp(Team::Amerks));
}

// The Amerks alternate never picks SOG: shots are always on the status row. The scorer takes the row for its 2 s, the
// opponent goal outranks it, and with nothing to show the period + shots screen stays.
void test_card_amerks_alternate_never_sog() {
  static AmerksRig r;
  r.s.sogKnown = true;
  r.s.sogUs = 9;
  r.s.sogOpp = 4;
  snprintf(r.s.who, sizeof r.s.who, "Rosen");
  r.alt.update(r.k, EventEnd(), 1000);
  for (uint32_t cycle = 0; cycle < 6; cycle++) {   // nothing but SOG applies: every cycle, both halves, the same screen
    for (uint32_t off : {1000u, 5000u}) {
      r.draw(CardKind::Live, cycle * 6000 + off);
      hkLive(r.want, Team::Amerks, r.s, HkLine::Clock, "", 0);
      assertSameFrame(r.want, r.got, "period + shots only");
    }
  }
  r.alt.update(r.k, goalEnd(Team::Amerks, 10000), 10000);   // scorer window 10000..40000: scorer takes the alt half
  for (uint32_t cycle = 2; cycle < 6; cycle++) {
    r.draw(CardKind::Live, cycle * 6000 + 5000);
    hkLive(r.want, Team::Amerks, r.s, HkLine::Alt, "ROSEN", catalog(Team::Amerks).text);
    assertSameFrame(r.want, r.got, "scorer every cycle (no SOG to alternate with)");
    r.draw(CardKind::Live, cycle * 6000 + 1000);
    hkLive(r.want, Team::Amerks, r.s, HkLine::Clock, "", 0);
    assertSameFrame(r.want, r.got, "scorer: clock half");
  }
}

void test_card_sabres_ignore_inferred_pp() {
  static CardRig r;
  // A Sabres block never carries ppc; even if it did, the tracker reads only the Amerks block.
  r.s.ppcKnown = true;
  r.s.ppcUs = 1;
  r.alt.update(r.k, EventEnd(), 1000);
  r.s.ppcUs = 2;
  r.alt.update(r.k, EventEnd(), 21000);
  TEST_ASSERT_EQUAL((int)PpSide::None, (int)r.alt.inferredPp(Team::Sabres));
  TEST_ASSERT_EQUAL((int)PpSide::None, (int)r.alt.inferredPp(Team::Bills));
  r.draw(CardKind::Live, Team::Sabres, 5000);
  hkLive(r.want, Team::Sabres, r.s, HkLine::Clock, "", 0);
  assertSameFrame(r.want, r.got, "sabres: no inferred pp");
  TEST_ASSERT_TRUE(anyLit(r.got, 32, 24, 63, 31));   // and the clock stays
  // The relay's pp still drives the Sabres alternate, with its time.
  r.s.pp = PpSide::Us;
  snprintf(r.s.ppClock, sizeof r.s.ppClock, "1:32");
  r.draw(CardKind::Live, Team::Sabres, 5000);
  hkLive(r.want, Team::Sabres, r.s, HkLine::Alt, "PP 1:32", COLOR_YELLOW);
  assertSameFrame(r.want, r.got, "sabres relay pp");
}

void test_card_hockey_opp_goal_line_5s_featured_only() {
  static CardRig r;
  r.alt.update(r.k, EventEnd(), 5000);   // first observation: nothing
  TEST_ASSERT_FALSE(r.alt.oppGoal(Team::Sabres, 5000));
  r.s.oppScore = 3;
  r.alt.update(r.k, EventEnd(), 6000);
  TEST_ASSERT_TRUE(r.alt.oppGoal(Team::Sabres, 6000));
  TEST_ASSERT_TRUE(r.alt.oppGoal(Team::Sabres, 6000 + HK_OPP_GOAL_MS - 1));
  TEST_ASSERT_FALSE(r.alt.oppGoal(Team::Sabres, 6000 + HK_OPP_GOAL_MS));
  TEST_ASSERT_FALSE(r.alt.oppGoal(Team::Amerks, 6000));
  // Featured card: "SEA GOAL" GRAY replaces the status line in both halves.
  for (uint32_t ms : {6000u, 10500u}) {
    r.draw(CardKind::Live, Team::Sabres, ms);
    hkLive(r.want, Team::Sabres, r.s, HkLine::Alt, "SEA GOAL", COLOR_GRAY);
    assertSameFrame(r.want, r.got, "opp goal line");
  }
  // A peek never shows it.
  r.draw(CardKind::Peek, Team::Sabres, 6000);
  hkLive(r.want, Team::Sabres, r.s, HkLine::Clock, "", 0);
  assertSameFrame(r.want, r.got, "peek is still the clock");
  // Our own score rising, a new opponent, and a shootout never count; later updates keep the expiry.
  r.s.usScore = 4;
  r.alt.update(r.k, EventEnd(), 20000);
  TEST_ASSERT_FALSE(r.alt.oppGoal(Team::Sabres, 20000));
  snprintf(r.s.oppAbbr, sizeof r.s.oppAbbr, "BOS");
  r.s.oppScore = 9;
  r.alt.update(r.k, EventEnd(), 21000);
  TEST_ASSERT_FALSE(r.alt.oppGoal(Team::Sabres, 21000));
  snprintf(r.s.per, sizeof r.s.per, "SO");
  r.s.so = true;
  r.s.oppScore = 10;
  r.alt.update(r.k, EventEnd(), 22000);
  TEST_ASSERT_FALSE(r.alt.oppGoal(Team::Sabres, 22000));
}

void test_alt_tracker_first_observation_never_opp_goal() {
  static CardRig r;
  r.s.oppScore = 4;
  r.alt.update(r.k, EventEnd(), 1000);
  TEST_ASSERT_FALSE(r.alt.oppGoal(Team::Sabres, 1000));
  r.alt.update(r.k, EventEnd(), 2000);   // same score again
  TEST_ASSERT_FALSE(r.alt.oppGoal(Team::Sabres, 2000));
  // The game leaves "in", then a new game starts with a higher opponent score: a first observation again.
  r.s.state = GameState::Post;
  r.alt.update(r.k, EventEnd(), 3000);
  r.s.state = GameState::In;
  r.s.oppScore = 6;
  r.alt.update(r.k, EventEnd(), 4000);
  TEST_ASSERT_FALSE(r.alt.oppGoal(Team::Sabres, 4000));
  r.s.oppScore = 7;
  r.alt.update(r.k, EventEnd(), 5000);
  TEST_ASSERT_TRUE(r.alt.oppGoal(Team::Sabres, 5000));
}

void test_card_hockey_peek_is_still_clock() {
  static CardRig r;
  r.s.pp = PpSide::Opp;
  snprintf(r.s.ppClock, sizeof r.s.ppClock, "0:48");
  snprintf(r.s.who, sizeof r.s.who, "Thompson");
  r.alt.update(r.k, goalEnd(Team::Sabres, 1000), 1000);
  for (uint32_t ms : {0u, 4000u, 5999u}) {
    r.draw(CardKind::Peek, Team::Sabres, ms);
    hkLive(r.want, Team::Sabres, r.s, HkLine::Clock, "", 0);   // the rail is drawn by hkLive itself
    assertSameFrame(r.want, r.got, "peek");
  }
  // In a break the peek is End.
  r.s.brk = true;
  r.p.update(r.k, sat(19), 1000);
  r.draw(CardKind::Peek, Team::Sabres, 4500);
  hkLive(r.want, Team::Sabres, r.s, HkLine::End, "", 0);
  assertSameFrame(r.want, r.got, "peek in a break");
}

// Fills the period summary and the game shots the way the mockups show them: 2ND PERIOD goals 1-0, shots 12-8; game 2-1, 25-19.
static void setSummary(HockeyState &s) {
  snprintf(s.sumPer, sizeof s.sumPer, "2ND");
  s.sumGoalsKnown = true;
  s.sumGoalsUs = 1;
  s.sumGoalsOpp = 0;
  s.sumSogKnown = true;
  s.sumSogUs = 12;
  s.sumSogOpp = 8;
  s.usScore = 2;
  s.oppScore = 1;
  s.sogKnown = true;
  s.sogUs = 25;
  s.sogOpp = 19;
}

void test_card_hockey_break_summary_cycle() {
  static CardRig r;
  snprintf(r.s.clock, sizeof r.s.clock, "14:20");
  r.s.brk = true;
  setSummary(r.s);
  r.p.update(r.k, sat(19), 1000);
  TEST_ASSERT_EQUAL_UINT32(2000, HK_INT_END_MS);
  TEST_ASSERT_EQUAL_UINT32(2000, HK_INT_CLOCK_MS);
  TEST_ASSERT_EQUAL_UINT32(4000, HK_INT_SUM_MS);
  // 12 s cycle (the whole break slot, LIVE_BREAK_F_MS): END 0-1999, INT + clock 2000-3999, period frame 4000-7999,
  // game frame 8000-11999.
  TEST_ASSERT_EQUAL_UINT32(LIVE_BREAK_F_MS, HK_INT_END_MS + HK_INT_CLOCK_MS + 2 * HK_INT_SUM_MS);
  const uint32_t msList[] = {0, 1999, 2000, 3999, 4000, 7999, 8000, 11999, 12000, 12000 + 4000, 12000 + 8000};
  for (uint32_t ms : msList) {
    r.draw(CardKind::Live, Team::Sabres, ms);
    const uint32_t ph = ms % 12000;
    if (ph < 2000) hkLive(r.want, Team::Sabres, r.s, HkLine::End, "", 0);
    else if (ph < 4000) hkLive(r.want, Team::Sabres, r.s, HkLine::IntClock, "", 0);
    else hkPeriodSummary(r.want, Team::Sabres, r.s, ph >= 8000);
    assertSameFrame(r.want, r.got, "break summary cycle");
  }
  // The two summary frames are the mockups.
  r.draw(CardKind::Live, Team::Sabres, 4000);
  assertFrameEquals(EXPECTED_hk_sum_period, r.got, "card period frame");
  r.draw(CardKind::Live, Team::Sabres, 8000);
  assertFrameEquals(EXPECTED_hk_sum_game, r.got, "card game frame");
}

void test_card_hockey_break_summary_frames_drop_out() {
  static CardRig r;
  snprintf(r.s.clock, sizeof r.s.clock, "14:20");
  r.s.brk = true;
  r.p.update(r.k, sat(19), 1000);
  // No summary and no sog: END 2 s + INT 2 s only (4 s cycle).
  for (uint32_t ms : {0u, 1999u, 2000u, 3999u, 4000u, 5999u, 6000u, 9999u}) {
    r.draw(CardKind::Live, Team::Sabres, ms);
    hkLive(r.want, Team::Sabres, r.s, ms % 4000 < HK_INT_END_MS ? HkLine::End : HkLine::IntClock, "", 0);
    assertSameFrame(r.want, r.got, "no data");
  }
  // No perSum, game shots known: END, INT, then the game frame only (8 s cycle).
  r.s.sogKnown = true;
  r.s.sogUs = 25;
  r.s.sogOpp = 19;
  for (uint32_t ms : {0u, 1999u, 2000u, 3999u, 4000u, 7999u, 8000u, 12000u}) {
    r.draw(CardKind::Live, Team::Sabres, ms);
    const uint32_t ph = ms % 8000;
    if (ph < 2000) hkLive(r.want, Team::Sabres, r.s, HkLine::End, "", 0);
    else if (ph < 4000) hkLive(r.want, Team::Sabres, r.s, HkLine::IntClock, "", 0);
    else hkPeriodSummary(r.want, Team::Sabres, r.s, true);
    assertSameFrame(r.want, r.got, "game frame only");
  }
  // Period summary with goals only (the Sabres: the landing has no per-period shots) and no game shots: both frames,
  // each collapsed to its GOALS column.
  r.s.sogKnown = false;
  snprintf(r.s.sumPer, sizeof r.s.sumPer, "1ST");
  r.s.sumGoalsKnown = true;
  r.s.sumGoalsUs = 2;
  r.s.sumGoalsOpp = 1;
  for (uint32_t ms : {4000u, 7999u, 8000u, 11999u, 12000u + 4000u}) {
    r.draw(CardKind::Live, Team::Sabres, ms);
    hkPeriodSummary(r.want, Team::Sabres, r.s, ms % 12000 >= 8000);
    assertSameFrame(r.want, r.got, "goals only frames");
  }
  // A period summary that has neither goals nor shots is no summary: back to END / INT only.
  r.s.sumGoalsKnown = false;
  for (uint32_t ms : {0u, 2000u, 4000u, 4001u, 6000u}) {
    r.draw(CardKind::Live, Team::Sabres, ms);
    hkLive(r.want, Team::Sabres, r.s, ms % 4000 < HK_INT_END_MS ? HkLine::End : HkLine::IntClock, "", 0);
    assertSameFrame(r.want, r.got, "empty summary");
  }
}

void test_card_hockey_break_end_then_int_clock() {
  static CardRig r;
  snprintf(r.s.clock, sizeof r.s.clock, "14:20");
  r.s.brk = true;
  r.p.update(r.k, sat(19), 1000);
  const uint32_t msList[] = {0, 1999, 2000, 3999, 4000, 5999, 6000};
  for (uint32_t ms : msList) {
    r.draw(CardKind::Live, Team::Sabres, ms);
    hkLive(r.want, Team::Sabres, r.s, ms % 4000 < HK_INT_END_MS ? HkLine::End : HkLine::IntClock, "", 0);
    assertSameFrame(r.want, r.got, "break");
  }
  TEST_ASSERT_EQUAL_UINT32(2000, HK_INT_END_MS);
  TEST_ASSERT_EQUAL_UINT32(2000, HK_INT_CLOCK_MS);
  // No intermission clock: IntClock falls back to End.
  r.s.clock[0] = 0;
  r.draw(CardKind::Live, Team::Sabres, 2500);
  hkLive(r.want, Team::Sabres, r.s, HkLine::End, "", 0);
  assertSameFrame(r.want, r.got, "no clock");
}

// The intermission cycle runs from the card's slot start, not the global clock: entering the slot at any time opens at END.
void test_card_hockey_break_opens_at_end_from_slot_start() {
  static CardRig r;
  snprintf(r.s.clock, sizeof r.s.clock, "14:20");
  r.s.brk = true;
  setSummary(r.s);
  r.p.update(r.k, sat(19), 1000);
  const Card live = mkCard(CardKind::Live, Team::Sabres);
  const uint32_t starts[] = {0, 4000, 5555, 8000, 11999, 123457, 0xFFFFF000u};
  for (uint32_t start : starts) {
    // Global ms alone would have put several of these mid-table; from the slot start it is END, INT, P, G.
    const uint32_t offs[] = {0, 1999, 2000, 3999, 4000, 7999, 8000, 11999, 12000};
    for (uint32_t off : offs) {
      renderCard(r.got, live, r.k, r.p, r.alt, sat(19), start + off, start);
      const uint32_t ph = off % 12000;
      if (ph < 2000) hkLive(r.want, Team::Sabres, r.s, HkLine::End, "", 0);
      else if (ph < 4000) hkLive(r.want, Team::Sabres, r.s, HkLine::IntClock, "", 0);
      else hkPeriodSummary(r.want, Team::Sabres, r.s, ph >= 8000);
      char msg[48];
      snprintf(msg, sizeof msg, "slot %u +%u", (unsigned)start, (unsigned)off);
      assertSameFrame(r.want, r.got, msg);
    }
  }
}

void test_slot_clock() {
  SlotClock sc;
  const Card live = mkCard(CardKind::Live, Team::Sabres);
  const Card peek = mkCard(CardKind::Peek, Team::Amerks);
  sc.update(live, true, 5000);
  TEST_ASSERT_EQUAL_UINT32(5000, sc.startMs());
  // The director restarting the same held card every second keeps the slot.
  for (uint32_t ms = 6000; ms < 30000; ms += 1000) sc.update(live, true, ms);
  TEST_ASSERT_EQUAL_UINT32(5000, sc.startMs());
  // Another card, then back: a new slot each time the card comes on screen.
  sc.update(peek, false, 30000);
  TEST_ASSERT_EQUAL_UINT32(30000, sc.startMs());
  sc.update(live, true, 38000);
  TEST_ASSERT_EQUAL_UINT32(38000, sc.startMs());
  // An animation (no card drawn) in between: a new slot after it.
  sc.update(Card(), false, 40000);
  sc.update(live, true, 46000);
  TEST_ASSERT_EQUAL_UINT32(46000, sc.startMs());
  // The held card goes out of / into its break: a new slot, so the next intermission opens at END.
  sc.update(live, false, 50000);
  TEST_ASSERT_EQUAL_UINT32(50000, sc.startMs());
  sc.update(live, false, 900000);
  TEST_ASSERT_EQUAL_UINT32(50000, sc.startMs());
  sc.update(live, true, 901234);
  TEST_ASSERT_EQUAL_UINT32(901234, sc.startMs());
  // Same team, other kind is another card.
  sc.update(mkCard(CardKind::Final, Team::Sabres), true, 902000);
  TEST_ASSERT_EQUAL_UINT32(902000, sc.startMs());
  // A clock that went backwards (synthetic evening ms) starts a new slot.
  sc.update(live, true, 903000);
  sc.update(live, true, 100);
  TEST_ASSERT_EQUAL_UINT32(100, sc.startMs());
  // millis() wrapping keeps the slot.
  sc.update(live, true, 0xFFFFFF00u);
  sc.update(live, true, 0xFFFFFFF0u);
  sc.update(live, true, 0x100u);
  TEST_ASSERT_EQUAL_UINT32(0xFFFFFF00u, sc.startMs());
}

void test_card_hockey_stale_hides_clock() {
  static CardRig r;
  r.s.pp = PpSide::Us;
  snprintf(r.s.ppClock, sizeof r.s.ppClock, "1:32");
  r.p.update(r.k, sat(19), 1000 + LIVE_STALE_MS + 1);
  TEST_ASSERT_TRUE(r.p.view(Team::Sabres).stale);
  HockeyState blank = r.s;
  blank.clock[0] = 0;
  for (uint32_t ms : {0u, 4500u}) {   // stale: Clock only, never the PP alternate
    r.draw(CardKind::Live, Team::Sabres, ms);
    hkLive(r.want, Team::Sabres, blank, HkLine::Clock, "", 0);
    assertSameFrame(r.want, r.got, "stale live");
  }
  r.draw(CardKind::Peek, Team::Sabres, 0);
  hkLive(r.want, Team::Sabres, blank, HkLine::Clock, "", 0);
  assertSameFrame(r.want, r.got, "stale peek");
  Frame live;
  hkLive(live, Team::Sabres, r.s, HkLine::Clock, "", 0);
  TEST_ASSERT_TRUE(memcmp(live.rgb, r.got.rgb, sizeof live.rgb) != 0);
  // The shootout group has no clock: unchanged by staleness.
  snprintf(r.s.per, sizeof r.s.per, "SO");
  r.s.so = true;
  r.s.soUs = 1;
  r.s.soOpp = 2;
  r.draw(CardKind::Live, Team::Sabres, 4500);
  hkLive(r.want, Team::Sabres, r.s, HkLine::Clock, "", 0);
  assertSameFrame(r.want, r.got, "shootout");
}

void test_card_hockey_final_status_record_cycle() {
  static CardRig r;
  r.s = hkFinalState(4, 3, "SEA", HK_SEA, "15-9-3", "OT");
  r.p.update(r.k, sat(23), 2000);
  const uint32_t msList[] = {0, 3999, 4000, 6999, 7000, 10999, 11000};
  for (uint32_t ms : msList) {
    r.draw(CardKind::Final, Team::Sabres, ms);
    hkFinal(r.want, Team::Sabres, r.s, ms % 7000 < HK_FINAL_STATUS_MS ? HkFinalLine::Status : HkFinalLine::Record);
    assertSameFrame(r.want, r.got, "final");
  }
  TEST_ASSERT_EQUAL_UINT32(4000, HK_FINAL_STATUS_MS);
  TEST_ASSERT_EQUAL_UINT32(3000, HK_FINAL_RECORD_MS);
}

// Post-game hold with final shots (SPEC 8.5): the final card 4 s, then the GAME table 4 s, from the slot start; the final
// card's line takes turns per cycle. Unknown shots: the final card only, never a GOALS-only table.
void test_card_hockey_final_hold_alternates_game_table() {
  static CardRig r;   // the game was live at the rig's update, so the change to post is seen
  HockeyState fin = hkFinalState(4, 3, "SEA", HK_SEA, "15-9-3", "OT");
  fin.valid = true;
  fin.detail = true;
  fin.endTs = sat(19);
  fin.sogKnown = true;
  fin.sogUs = 37;
  fin.sogOpp = 22;
  r.s = fin;
  r.p.update(r.k, sat(19) + 60, 2000);
  TEST_ASSERT_TRUE(r.p.view(Team::Sabres).held);
  TEST_ASSERT_EQUAL_UINT32(4000, HK_HOLD_FINAL_MS);
  TEST_ASSERT_EQUAL_UINT32(4000, HK_HOLD_SUM_MS);
  const Card card = mkCard(CardKind::Final, Team::Sabres);
  for (uint32_t start : {0u, 2000u, 5555u, 0xFFFFF000u}) {
    const uint32_t offs[] = {0, 3999, 4000, 7999, 8000, 11999, 12000, 15999, 16000};
    for (uint32_t off : offs) {
      renderCard(r.got, card, r.k, r.p, r.alt, sat(19) + 60, start + off, start);
      const uint32_t cyc = off / 8000;
      if (off % 8000 >= 4000) hkPeriodSummary(r.want, Team::Sabres, r.s, true);
      else hkFinal(r.want, Team::Sabres, r.s, cyc % 2 == 0 ? HkFinalLine::Status : HkFinalLine::Record);
      char msg[48];
      snprintf(msg, sizeof msg, "hold %u +%u", (unsigned)start, (unsigned)off);
      assertSameFrame(r.want, r.got, msg);
    }
  }
  // The table is GAME with the final score and the game shots, both columns.
  HkSumTable d;
  TEST_ASSERT_TRUE(hkSumTable(r.s, true, d));
  TEST_ASSERT_EQUAL_STRING("GAME", d.scope);
  TEST_ASSERT_EQUAL(4, d.goalsUs);
  TEST_ASSERT_EQUAL(3, d.goalsOpp);
  TEST_ASSERT_TRUE(d.sogKnown);
  TEST_ASSERT_EQUAL(37, d.sogUs);
  TEST_ASSERT_EQUAL(22, d.sogOpp);
  // Unknown shots: the plain final card (status / record 4 s / 3 s on the global ms) at every moment, even with a
  // leftover period summary that would make a GOALS-only table.
  r.s.sogKnown = false;
  snprintf(r.s.sumPer, sizeof r.s.sumPer, "3RD");
  r.s.sumGoalsKnown = true;
  r.p.update(r.k, sat(19) + 61, 3000);
  TEST_ASSERT_TRUE(r.p.view(Team::Sabres).held);
  for (uint32_t ms : {0u, 3999u, 4000u, 5000u, 7999u, 8000u, 13000u}) {
    renderCard(r.got, card, r.k, r.p, r.alt, sat(19) + 61, ms, 0);
    hkFinal(r.want, Team::Sabres, r.s, ms % 7000 < HK_FINAL_STATUS_MS ? HkFinalLine::Status : HkFinalLine::Record);
    assertSameFrame(r.want, r.got, "unknown sog: final only");
  }
  // After the hold the final is a normal rotation card: no table even with shots.
  r.s.sogKnown = true;
  r.p.update(r.k, sat(19) + FINAL_HOLD_WIN_S + 1, 4000);
  TEST_ASSERT_FALSE(r.p.view(Team::Sabres).held);
  for (uint32_t ms : {4000u, 5000u, 7999u}) {
    renderCard(r.got, card, r.k, r.p, r.alt, sat(19) + FINAL_HOLD_WIN_S + 1, ms, 0);
    hkFinal(r.want, Team::Sabres, r.s, ms % 7000 < HK_FINAL_STATUS_MS ? HkFinalLine::Status : HkFinalLine::Record);
    assertSameFrame(r.want, r.got, "after the hold: final only");
  }
}

void test_card_hockey_next_amerks_three_steps() {
  static CardRig r;
  hockeyOf(r.k.b, Team::Amerks) = hkNextState("HFD", HK_HFD, false, 6 * 86400 + 5000, "FRI 12/11", "7:00 PM");
  const HockeyState &a = hockeyOf(r.k.b, Team::Amerks);
  const HkNextLine steps[3] = {HkNextLine::Day, HkNextLine::Time, HkNextLine::HomeAway};
  for (int i = 0; i < 7; i++) {
    const uint32_t ms = i * NEXT_LINE_MS + 17;
    renderCard(r.got, mkCard(CardKind::Next, Team::Amerks), r.k, r.p, r.alt, HK_NOW, ms);
    hkNext(r.want, Team::Amerks, a, HK_NOW, steps[i % 3]);
    assertSameFrame(r.want, r.got, "amerks next");
  }
  // The Sabres have no HOME/AWAY step: two steps.
  hockeyOf(r.k.b, Team::Sabres) = hkNextState("MTL", HK_MTL, true, 2 * 86400, "TUE 12/8", "7:30 PM");
  const HockeyState &sb = hockeyOf(r.k.b, Team::Sabres);
  for (int i = 0; i < 5; i++) {
    renderCard(r.got, mkCard(CardKind::Next, Team::Sabres), r.k, r.p, r.alt, HK_NOW, i * NEXT_LINE_MS);
    hkNext(r.want, Team::Sabres, sb, HK_NOW, i % 2 ? HkNextLine::Time : HkNextLine::Day);
    assertSameFrame(r.want, r.got, "sabres next");
  }
}

void test_card_hockey_today_gameday_step() {
  static CardRig r;
  hockeyOf(r.k.b, Team::Sabres) = hkNextState("MTL", HK_MTL, true, 5 * 3600, "TUE 12/8", "7:30 PM");
  hockeyOf(r.k.b, Team::Amerks) = hkNextState("HFD", HK_HFD, false, 3 * 3600, "TUE 12/8", "7:00 PM");
  const HockeyState &sb = hockeyOf(r.k.b, Team::Sabres);
  const HockeyState &am = hockeyOf(r.k.b, Team::Amerks);
  for (int i = 0; i < 4; i++) {
    renderCard(r.got, mkCard(CardKind::Today, Team::Sabres), r.k, r.p, r.alt, HK_NOW, i * NEXT_LINE_MS);
    hkNext(r.want, Team::Sabres, sb, HK_NOW, i % 2 ? HkNextLine::Time : HkNextLine::GameDay);
    assertSameFrame(r.want, r.got, "sabres today");
  }
  const HkNextLine steps[3] = {HkNextLine::GameDay, HkNextLine::Time, HkNextLine::HomeAway};
  for (int i = 0; i < 6; i++) {
    renderCard(r.got, mkCard(CardKind::Today, Team::Amerks), r.k, r.p, r.alt, HK_NOW, i * NEXT_LINE_MS + 5);
    hkNext(r.want, Team::Amerks, am, HK_NOW, steps[i % 3]);
    assertSameFrame(r.want, r.got, "amerks today");
  }
  // AtGame.
  hockeyOf(r.k.b, Team::Amerks) = hkState(0, 0, "HFD", HK_HFD, "", "");
  hockeyOf(r.k.b, Team::Amerks).detail = false;
  renderCard(r.got, mkCard(CardKind::AtGame, Team::Amerks), r.k, r.p, r.alt, HK_NOW, 123);
  hkAtGame(r.want, Team::Amerks, hockeyOf(r.k.b, Team::Amerks));
  assertSameFrame(r.want, r.got, "at game");
}

void test_card_bills_peek_no_down_line_rails_on() {
  static CardRig r;
  setBills(r.k, GameState::In, 0);
  BILLS(r.k.b) = redzoneState();
  r.k.freshMs[0] = 1000;
  r.p.update(r.k, sat(19), 1000);
  const BillsState &s = BILLS(r.k.b);
  for (uint32_t ms : {0u, 700u, 3000u, 4500u, 5900u}) {
    r.draw(CardKind::Peek, Team::Bills, ms);
    screenLive(r.want, s, false);
    assertSameFrame(r.want, r.got, "bills peek");
  }
  // Rails are on (the red-zone rails are lit at x0/x63).
  TEST_ASSERT_TRUE(r.got.get(0, 15) != 0);
  // Break: halftime. Stale: screenLiveStale.
  strcpy(BILLS(r.k.b).q, "HALF");
  r.p.update(r.k, sat(19), 1000);
  r.draw(CardKind::Peek, Team::Bills, 0);
  screenHalftime(r.want, BILLS(r.k.b));
  assertSameFrame(r.want, r.got, "halftime peek");
  strcpy(BILLS(r.k.b).q, "Q3");
  r.p.update(r.k, sat(19), 1000 + LIVE_STALE_MS + 1);
  r.draw(CardKind::Peek, Team::Bills, 0);
  screenLiveStale(r.want, BILLS(r.k.b));
  assertSameFrame(r.want, r.got, "stale peek");
}

void test_card_bills_live_matches_choose_screen() {
  static CardRig r;
  const BillsState states[2] = {mockState(), redzoneState()};
  for (const BillsState &st : states) {
    setBills(r.k, GameState::In, 0);
    BILLS(r.k.b) = st;
    r.k.freshMs[0] = 1000;
    r.p.update(r.k, sat(19), 1000);
    for (uint32_t ms = 0; ms < 13000; ms += 350) {
      SelectInput in;
      in.now = sat(19);
      in.phaseMs = ms;
      in.downPhase = ms % (LIVE_CLOCK_MS + LIVE_DOWN_MS) >= LIVE_CLOCK_MS;
      renderScreen(r.want, chooseScreen(st, in), st, in);
      r.draw(CardKind::Live, Team::Bills, ms);
      assertSameFrame(r.want, r.got, "bills live");
    }
  }
  // Stale and halftime follow the selector too.
  BILLS(r.k.b) = mockState();
  strcpy(BILLS(r.k.b).q, "HALF");
  r.p.update(r.k, sat(19), 1000);
  r.draw(CardKind::Live, Team::Bills, 0);
  screenHalftime(r.want, BILLS(r.k.b));
  assertSameFrame(r.want, r.got, "halftime");
  strcpy(BILLS(r.k.b).q, "Q3");
  r.p.update(r.k, sat(19), 1000 + LIVE_STALE_MS + 1);
  r.draw(CardKind::Live, Team::Bills, 0);
  screenLiveStale(r.want, BILLS(r.k.b));
  assertSameFrame(r.want, r.got, "stale");
}

void test_card_bills_final_today_next() {
  static CardRig r;
  BillsState s = mockState();
  s.state = GameState::Post;
  BILLS(r.k.b) = s;
  r.draw(CardKind::Final, Team::Bills, 0);
  screenFinal(r.want, s);
  assertSameFrame(r.want, r.got, "final");

  s = idleMock();
  BILLS(r.k.b) = s;
  const int64_t now = s.nextKickoff - 3 * 3600 - 17;
  renderCard(r.got, mkCard(CardKind::Today, Team::Bills), r.k, r.p, r.alt, now, 0);
  screenGameDay(r.want, s, 3 * 3600 + 17);
  assertSameFrame(r.want, r.got, "today");
  renderCard(r.got, mkCard(CardKind::Today, Team::Bills), r.k, r.p, r.alt, now, NEXT_LINE_MS);
  screenGameDay(r.want, s, 3 * 3600 + 17, GameDayLine::HomeAway);
  assertSameFrame(r.want, r.got, "today (home/away step)");

  const int64_t rem = 4 * 86400 + 5 * 3600 + 6 * 60 + 7;
  for (uint32_t ms : {0u, 3000u, 6000u, 9100u}) {
    renderCard(r.got, mkCard(CardKind::Next, Team::Bills), r.k, r.p, r.alt, s.nextKickoff - rem, ms);
    screenNextGame(r.want, s, 4, 5, 6, 7, nextLineAt(s, ms));
    assertSameFrame(r.want, r.got, "next");
  }
  renderCard(r.got, mkCard(CardKind::Next, Team::Bills), r.k, r.p, r.alt, 0, 3000);
  screenNextGameStatic(r.want, s);
  assertSameFrame(r.want, r.got, "next, no clock");
}

// The bottom line of the Bills cards steps from the start of the card's slot, not on the global clock.
void test_card_bills_next_steps_from_slot_start() {
  static CardRig r;
  BillsState s = idleMock();
  const int64_t now = s.nextKickoff - (4 * 86400 + 5 * 3600 + 6 * 60 + 7);
  const uint32_t starts[] = {0, 5000, 17000, 29000, 0xFFFFFFFFu - 4000u};   // the last one wraps inside the card
  const NextLine playoff[4] = {NextLine::Round, NextLine::Day, NextLine::Time, NextLine::Tv};
  const NextLine regular[4] = {NextLine::Day, NextLine::Time, NextLine::Tv, NextLine::Day};
  const char *const rounds[] = {"", "DIVISIONAL"};
  for (const char *round : rounds) {
    strcpy(s.nextRound, round);
    BILLS(r.k.b) = s;
    for (uint32_t start : starts)
      for (int i = 0; i < 4; i++) {   // 0 / 3 / 6 / 9 s into the 12 s card
        const uint32_t ms = start + i * NEXT_LINE_MS;
        renderCard(r.got, mkCard(CardKind::Next, Team::Bills), r.k, r.p, r.alt, now, ms, start);
        screenNextGame(r.want, s, 4, 5, 6, 7, round[0] ? playoff[i] : regular[i]);
        assertSameFrame(r.want, r.got, "next from slot start");
      }
  }
}

// The game-day card too, including the long pre-game focus: one card for 30 min, its slot never restarting.
void test_card_bills_today_steps_from_slot_start() {
  static CardRig r;
  BillsState s = idleMock();
  const int64_t rem = 20 * 60, now = s.nextKickoff - rem;
  const Card today = mkCard(CardKind::Today, Team::Bills);
  const char *const rounds[] = {"", "DIVISIONAL", "SUPER BOWL"};
  const uint32_t starts[] = {0, 4000, 0xFFFFFFFFu - 4000u};
  for (const char *round : rounds) {
    strcpy(s.nextRound, round);
    BILLS(r.k.b) = s;
    for (uint32_t start : starts) {
      SlotClock slot;
      slot.update(today, false, start);
      for (uint32_t el : {0u, 3000u, 6000u, 9000u, 12000u, 15000u, 1200000u, 1203000u, 1799999u}) {
        slot.update(today, false, start + el);   // the director starts the same card again every 15 s
        TEST_ASSERT_EQUAL_UINT32(start, slot.startMs());
        renderCard(r.got, today, r.k, r.p, r.alt, now, start + el, slot.startMs());
        screenGameDay(r.want, s, rem, (el / NEXT_LINE_MS) % 2 ? GameDayLine::HomeAway : GameDayLine::GameDay);
        assertSameFrame(r.want, r.got, "today from slot start");
      }
      // Another card and back: the round (or GAME DAY) opens again.
      slot.update(mkCard(CardKind::Clock, Team::Bills), false, start + 100000);
      slot.update(today, false, start + 110000);
      renderCard(r.got, today, r.k, r.p, r.alt, now, start + 110000, slot.startMs());
      screenGameDay(r.want, s, rem);
      assertSameFrame(r.want, r.got, "today opens on its first step");
    }
  }
}

void test_card_clock_slogans_three_teams() {
  static CardRig r;
  Frame prev[3];
  const Team teams[3] = {Team::Bills, Team::Sabres, Team::Amerks};
  const int64_t now = localToEpoch(2026, 12, 12, 19, 5, 0);
  for (int i = 0; i < 3; i++) {
    renderCard(r.got, mkCard(CardKind::Clock, teams[i]), r.k, r.p, r.alt, now, 777);
    hkClockCard(r.want, teams[i], 19, 5);
    assertSameFrame(r.want, r.got, "clock");
    prev[i] = r.got;
  }
  Frame off;
  screenOffseason(off, 19, 5);
  assertSameFrame(off, prev[0], "bills clock is the off-season screen");
  TEST_ASSERT_TRUE(memcmp(prev[0].rgb, prev[1].rgb, sizeof off.rgb) != 0);
  TEST_ASSERT_TRUE(memcmp(prev[1].rgb, prev[2].rgb, sizeof off.rgb) != 0);
}

void test_scorer_line_rule_shared() {
  char a[24], b[24];
  uint32_t color = 0;
  HockeyState s = hkGoalTailState(Team::Sabres);
  TEST_ASSERT_TRUE(hkScorerLine(Team::Sabres, s, a, sizeof a, color));
  TEST_ASSERT_EQUAL_STRING("THOMPSON", a);
  TEST_ASSERT_EQUAL_UINT32(catalog(Team::Sabres).text, color);
  TEST_ASSERT_TRUE(hkScorerText(s.who, b, sizeof b));
  TEST_ASSERT_EQUAL_STRING(b, a);
  // Hyphen fallback and the no-fit / empty cases match hkScorerText.
  snprintf(s.who, sizeof s.who, "Smith-Pelly-Bo");
  TEST_ASSERT_EQUAL((int)hkScorerText(s.who, b, sizeof b), (int)hkScorerLine(Team::Amerks, s, a, sizeof a, color));
  TEST_ASSERT_EQUAL_STRING(b, a);
  TEST_ASSERT_EQUAL_UINT32(catalog(Team::Amerks).text, color);
  s.who[0] = 0;
  TEST_ASSERT_FALSE(hkScorerLine(Team::Sabres, s, a, sizeof a, color));
  // The animation tail draws exactly that line (and the clock line when it is false).
  static Frame tail, direct;
  s = hkGoalTailState(Team::Sabres);
  renderHockeyAnimTail(tail, AnimId::HockeyGoal, Team::Sabres, s);
  hkLive(direct, Team::Sabres, s, HkLine::Alt, "THOMPSON", catalog(Team::Sabres).text);
  assertSameFrame(direct, tail, "tail");
  // The alternate uses it too: the Alt half of a live card equals the tail frame.
  static CardRig r;
  r.s = s;
  r.alt.update(r.k, goalEnd(Team::Sabres, 100), 100);
  r.draw(CardKind::Live, Team::Sabres, 4000);
  assertSameFrame(tail, r.got, "alternate");
}

// ---------------------------------------------------------------- Task 5.8: scripted overlap evening (SPEC 8.8)
// One visible segment of the evening: an animation, or the card on screen (what drawNormal draws).
struct EveSeg {
  int scene;
  uint32_t startEl;    // elapsed ms in the scene when it appeared
  uint32_t lenMs;      // how long it stayed (to the next segment or the scene end)
  AnimId anim;         // != None: an animation
  bool animFeatured;
  Team animTeam;
  Card card;           // anim == None: the card (or the R6 hold peek)
};

// Mirrors drawNormal's loop on synthetic time (ruling P2): tracker, director, queue (as a mock), restart at F after
// an unfeatured animation, alt tracker. Records the visible segments.
struct EveningRig {
  KeptBoard k;
  PhaseTracker p;
  Director d;
  EventQueue q;   // no store: mocks never persist anyway
  AltTracker alt;
  UnfeaturedRestart gate;
  EveSeg segs[96];
  int n = 0;
  int animStarts = 0;
  uint8_t brightness = 0;   // brightnessForEpoch at the last tick

  void tick(int scene, uint32_t el) {
    const uint32_t ms = eveningMs(scene, el);
    const int64_t now = eveningEpoch(scene, el);
    eveningBoard(scene, k);
    eveningStamp(k, ms, now);
    p.update(k, now, ms);
    const Card card = d.tick(p, k.b.list(), now, ms);
    uint64_t mask = 0;
    for (int i = 0; i < 3; i++)
      if (d.isFeatured(THREE.t[i])) mask |= teamBit(THREE.t[i]);
    const bool wasActive = q.active();
    const AnimId wasAnim = q.currentAnim();
    q.onBoard(k, mask, ms, true);
    q.update(mask, ms);
    if (q.active() && (!wasActive || q.currentAnim() != wasAnim)) animStarts++;
    const EventEnd &end = q.lastEnd();
    Team holdTeam = Team::Bills;
    const bool holding = q.holdActive(ms, holdTeam);
    if (gate.update(end, q.active(), holding, q.queuedCount())) d.restartAtFeatured();
    alt.update(k, end, ms);
    brightness = brightnessForEpoch(now, p.liveEarly(now));

    EveSeg s = {scene, el, 0, AnimId::None, false, Team::None, Card()};
    if (q.active()) {
      s.anim = q.currentAnim();
      s.animFeatured = (mask >> (int)q.currentTeam()) & 1;
      s.animTeam = q.currentTeam();
    } else if (holding) {
      s.card.kind = CardKind::Peek;
      s.card.team = holdTeam;
    } else {
      s.card = card;
    }
    EveSeg *last = n ? &segs[n - 1] : nullptr;
    const bool same = last && last->scene == scene && last->anim == s.anim &&
                      (s.anim != AnimId::None || (sameCard(last->card, s.card) && last->card.dwellMs == s.card.dwellMs));
    if (same) {
      last->lenMs = el + 100 - last->startEl;
      return;
    }
    TEST_ASSERT_TRUE_MESSAGE(n < 96, "too many segments");
    s.lenMs = 100;
    segs[n++] = s;
  }
  // Plays scenes [from, to) in 100 ms steps (like the panel, each scene from elapsed 0 to its length).
  void play(int from, int to) {
    for (int i = from; i < to; i++)
      for (uint32_t el = 0; el < eveningScene(i).ms; el += 100) tick(i, el);
  }
  int first(int scene) const {
    for (int i = 0; i < n; i++)
      if (segs[i].scene == scene) return i;
    return -1;
  }
};

// len 0 = not checked. tol: the card right after an animation may run one tick long (restartAtFeatured takes
// effect at the next tick, as in drawNormal).
static void assertSeg(const EveSeg &s, CardKind kind, Team team, uint32_t dwell, uint32_t len, const char *msg,
                      uint32_t tol = 0) {
  char m[96];
  snprintf(m, sizeof m, "%s: scene %s at %ums", msg, eveningScene(s.scene).name, (unsigned)s.startEl);
  TEST_ASSERT_EQUAL_MESSAGE((int)AnimId::None, (int)s.anim, m);
  TEST_ASSERT_EQUAL_MESSAGE((int)kind, (int)s.card.kind, m);
  if (kind != CardKind::Clock) TEST_ASSERT_EQUAL_MESSAGE((int)team, (int)s.card.team, m);
  TEST_ASSERT_EQUAL_UINT32_MESSAGE(dwell, s.card.dwellMs, m);
  if (len) {
    TEST_ASSERT_TRUE_MESSAGE(s.lenMs >= len, m);
    TEST_ASSERT_UINT32_WITHIN_MESSAGE(tol, len, s.lenMs, m);
  }
}

static void assertAnimSeg(const EveSeg &s, AnimId anim, Team team, bool featured, uint32_t len, const char *msg) {
  char m[96];
  snprintf(m, sizeof m, "%s: scene %s at %ums", msg, eveningScene(s.scene).name, (unsigned)s.startEl);
  TEST_ASSERT_EQUAL_MESSAGE((int)anim, (int)s.anim, m);
  TEST_ASSERT_EQUAL_MESSAGE((int)team, (int)s.animTeam, m);
  TEST_ASSERT_EQUAL_MESSAGE((int)featured, (int)s.animFeatured, m);
  // The queue ends an animation on the first tick at or past its total: within one 100 ms tick.
  TEST_ASSERT_UINT32_WITHIN_MESSAGE(100, len, s.lenMs, m);
}

void test_evening_scene_table_and_synthetic_time() {
  static const char *names[] = {"2pm", "635pm", "7pm", "705pm", "720pm", "745pm", "940pm", "950pm", "953pm", "10pm"};
  static const int hm[][2] = {{14, 0}, {18, 35}, {19, 0}, {19, 5}, {19, 20}, {19, 45}, {21, 40}, {21, 50}, {21, 53}, {22, 0}};
  static const uint32_t len[] = {50, 30, 15, 30, 25, 30, 35, 20, 45, 15};
  TEST_ASSERT_EQUAL(10, eveningSceneCount());
  for (int i = 0; i < 10; i++) {
    const EveningScene &s = eveningScene(i);
    TEST_ASSERT_EQUAL_STRING(names[i], s.name);
    TEST_ASSERT_EQUAL_INT64(localToEpoch(2026, 12, 12, hm[i][0], hm[i][1], 0), s.clock);
    TEST_ASSERT_EQUAL_UINT32(len[i] * 1000, s.ms);
  }
  // Ruling P2: synthetic ms = (scene clock - first clock) * 1000 + elapsed; epoch = scene clock + elapsed s.
  TEST_ASSERT_EQUAL_UINT32(0, eveningMs(0, 0));
  TEST_ASSERT_EQUAL_UINT32(8u * 3600 * 1000 + 1500, eveningMs(9, 1500));
  TEST_ASSERT_EQUAL_INT64(localToEpoch(2026, 12, 12, 21, 53, 2), eveningEpoch(8, 2900));
  // Synthetic ms only moves forward across scene boundaries (n keeps the model running).
  for (int i = 1; i < 10; i++) TEST_ASSERT_TRUE(eveningMs(i, 0) > eveningMs(i - 1, eveningScene(i - 1).ms));
  // Boards: event ids only where the table says; every valid block fresh at the stamp.
  static KeptBoard k;
  for (int i = 0; i < 10; i++) {
    eveningBoard(i, k);
    eveningStamp(k, 12345, 777);
    TEST_ASSERT_EQUAL_INT64(777, k.b.ts);
    for (int t = 0; t < 3; t++) TEST_ASSERT_EQUAL_UINT32(12345, k.freshMs[t]);
    TEST_ASSERT_TRUE(BILLS(k.b).valid && SABRES(k.b).valid && AMERKS(k.b).valid);
    TEST_ASSERT_EQUAL_STRING("", AMERKS(k.b).eventId);
    TEST_ASSERT_EQUAL_STRING("", BILLS(k.b).eventId);
    if (i < 4) TEST_ASSERT_EQUAL_STRING("", SABRES(k.b).eventId);
    else if (i < 6) TEST_ASSERT_EQUAL_STRING("GOAL", SABRES(k.b).eventType);
    else TEST_ASSERT_EQUAL_STRING("WIN", SABRES(k.b).eventType);
  }
  eveningStamp(k, 0, 1);
  TEST_ASSERT_EQUAL_UINT32(1, k.freshMs[1]);   // 0 means never fresh
}

// SPEC 10: the 8.8 evening with injected time. Card kind, team and dwell for each scene's first cycle, the event
// animations and their tails.
void test_evening_8_8_card_sequence() {
  static EveningRig r;
  r = EveningRig();
  r.play(0, eveningSceneCount());
  int i;
  // 2pm: Sabres Today 15, Amerks Today 15, Bills Next 12, Clock 10.
  i = r.first(0);
  assertSeg(r.segs[i], CardKind::Today, Team::Sabres, IDLE_TODAY_MS, IDLE_TODAY_MS, "2pm sabres");
  assertSeg(r.segs[i + 1], CardKind::Today, Team::Amerks, IDLE_TODAY_MS, IDLE_TODAY_MS, "2pm amerks");
  assertSeg(r.segs[i + 2], CardKind::Next, Team::Bills, IDLE_NEXT_MS, IDLE_NEXT_MS, "2pm bills");
  assertSeg(r.segs[i + 3], CardKind::Clock, Team::Bills, IDLE_CLOCK_MS, 0, "2pm clock");
  // 6:35: pre-game focus, only the two game-day cards.
  i = r.first(1);
  assertSeg(r.segs[i], CardKind::Today, Team::Sabres, IDLE_TODAY_MS, IDLE_TODAY_MS, "635 sabres");
  assertSeg(r.segs[i + 1], CardKind::Today, Team::Amerks, IDLE_TODAY_MS, IDLE_TODAY_MS, "635 amerks");
  TEST_ASSERT_EQUAL(i + 2, r.first(2));
  // 7:00: Sabres live, alone, held for the whole scene.
  i = r.first(2);
  assertSeg(r.segs[i], CardKind::Live, Team::Sabres, LIVE_HOLD_MS, 15000, "7pm held");
  TEST_ASSERT_EQUAL(i + 1, r.first(3));
  // 7:05: Amerks featured 20, Sabres peek 8.
  i = r.first(3);
  assertSeg(r.segs[i], CardKind::Live, Team::Amerks, LIVE2_F_MS, LIVE2_F_MS, "705 amerks");
  assertSeg(r.segs[i + 1], CardKind::Peek, Team::Sabres, LIVE2_PEEK_MS, LIVE2_PEEK_MS, "705 sabres peek");
  assertSeg(r.segs[i + 2], CardKind::Live, Team::Amerks, LIVE2_F_MS, 0, "705 amerks again");
  // 7:20: SABRES GOAL (Sabres not featured: 5 s tail), then the Amerks card.
  i = r.first(4);
  assertAnimSeg(r.segs[i], AnimId::HockeyGoal, Team::Sabres, false, animTotalMs(*animFor(AnimId::HockeyGoal, Team::Sabres), HK_GOAL_TAIL_UNFEATURED_MS),
                "720 goal");
  assertSeg(r.segs[i + 1], CardKind::Live, Team::Amerks, LIVE2_F_MS, 0, "720 back to amerks");
  TEST_ASSERT_EQUAL(i + 2, r.first(5));
  // 7:45: Amerks intermission, Sabres in play: Sabres 20, Amerks peek (END 1ST) 8.
  i = r.first(5);
  assertSeg(r.segs[i], CardKind::Live, Team::Sabres, LIVE2_F_MS, LIVE2_F_MS, "745 sabres");
  assertSeg(r.segs[i + 1], CardKind::Peek, Team::Amerks, LIVE2_PEEK_MS, LIVE2_PEEK_MS, "745 amerks peek");
  TEST_ASSERT_TRUE(AMERKS(r.k.b).valid);
  // 9:40: SABRES WIN (full animation, final tail), then Amerks 20, Sabres final 8 in the peek slot.
  i = r.first(6);
  assertAnimSeg(r.segs[i], AnimId::HockeyWin, Team::Sabres, false, animTotalMs(*animFor(AnimId::HockeyWin, Team::Sabres)), "940 win");
  assertSeg(r.segs[i + 1], CardKind::Live, Team::Amerks, LIVE2_F_MS, LIVE2_F_MS, "940 amerks", 100);
  assertSeg(r.segs[i + 2], CardKind::Final, Team::Sabres, LIVE2_PEEK_MS, 0, "940 sabres final peek");
  // 9:50: Amerks final alone: a loss holds 20 min (no endTs in the scenes: from the change seen at 9:50), so it is
  // still held at 9:53 and 10:00 (the card started at 9:50 runs on: one segment per scene). The Sabres' 9:40 win is
  // held too (45 min) but the newest held final goes first.
  i = r.first(7);
  assertSeg(r.segs[i], CardKind::Final, Team::Amerks, HOLD_LOSS_MS, 20000, "950 amerks held");
  TEST_ASSERT_EQUAL(i + 1, r.first(8));
  TEST_ASSERT_TRUE(r.p.view(Team::Sabres).held);
  i = r.first(8);
  assertSeg(r.segs[i], CardKind::Final, Team::Amerks, HOLD_LOSS_MS, 45000, "953 amerks still held");
  TEST_ASSERT_EQUAL(i + 1, r.first(9));
  // 10:00: still the Amerks hold (to 10:10), at night brightness.
  i = r.first(9);
  assertSeg(r.segs[i], CardKind::Final, Team::Amerks, HOLD_LOSS_MS, 15000, "10pm amerks still held");
  TEST_ASSERT_EQUAL(i + 1, r.n);
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_NIGHT, r.brightness);
  // Carried-forward ids dedupe: exactly the two animations played all evening.
  TEST_ASSERT_EQUAL(2, r.animStarts);
  // Day brightness before 22:00 (9:53 PM, nothing live).
  static EveningRig r2;
  r2 = EveningRig();
  r2.tick(8, 0);
  TEST_ASSERT_EQUAL_UINT8(BRIGHTNESS_DAY, r2.brightness);
}

// Serial `p` restarts a scene from a clean model primed with the earlier scenes (eveningPrime): their events are
// already handled and the trackers saw their transitions, so the scene plays as it does in the full evening.
void test_evening_prime_for_scene_step() {
  static EveningRig r;
  r = EveningRig();
  eveningPrime(6, r.p, r.q, r.alt, r.k);   // 9:40: the goal id is handled, the WIN is new
  r.play(6, 7);
  assertAnimSeg(r.segs[0], AnimId::HockeyWin, Team::Sabres, false, animTotalMs(*animFor(AnimId::HockeyWin, Team::Sabres)), "p 940 win");
  assertSeg(r.segs[1], CardKind::Live, Team::Amerks, LIVE2_F_MS, LIVE2_F_MS, "p 940 amerks", 100);
  assertSeg(r.segs[2], CardKind::Final, Team::Sabres, LIVE2_PEEK_MS, 0, "p 940 sabres final");
  TEST_ASSERT_EQUAL(1, r.animStarts);
  r = EveningRig();
  eveningPrime(7, r.p, r.q, r.alt, r.k);   // 9:50: the WIN is handled; the Amerks go post here, so their final is held
  r.play(7, 9);
  assertSeg(r.segs[0], CardKind::Final, Team::Amerks, HOLD_LOSS_MS, 20000, "p 950 held");
  assertSeg(r.segs[1], CardKind::Final, Team::Amerks, HOLD_LOSS_MS, 45000, "p 953 still held");
  TEST_ASSERT_EQUAL(0, r.animStarts);
}

// I1: drawNormal runs the tracker and director only once a board exists (no tick on an empty board, which would
// start the 60 s clock-only card). The guarantee relied on: a fresh director's first tick on a live board is the
// Live card, and on an idle board the first real card (Next), never the clock-only card.
void test_director_first_tick_on_first_board() {
  KeptBoard k;
  setLiveHockey(k, Team::Amerks, false, 5000);
  setBills(k, GameState::Pre, sun(13));
  PhaseTracker p;
  p.update(k, sat(19, 30), 5000);
  Director d;
  Card c = d.tick(p, DEF_ORDER, sat(19, 30), 5000);
  TEST_ASSERT_EQUAL((int)CardKind::Live, (int)c.kind);
  TEST_ASSERT_EQUAL((int)Team::Amerks, (int)c.team);
  TEST_ASSERT_TRUE(d.liveMode());

  KeptBoard idle;
  setBills(idle, GameState::Pre, sun(13));
  setHockey(idle, Team::Sabres, GameState::Pre, true, sun(19));
  PhaseTracker q;
  q.update(idle, sat(20), 5000);
  Director e;
  c = e.tick(q, DEF_ORDER, sat(20), 5000);
  TEST_ASSERT_TRUE(c.kind != CardKind::Clock);
  TEST_ASSERT_TRUE(c.dwellMs != CLOCK_ONLY_MS);
}

// R6 -> 8.4: a Bills FG while the Amerks are featured plays baked, the Bills Peek holds EVENT_HOLD_UNFEATURED_MS,
// then the playlist restarts at F (Live Amerks). Mirrors drawNormal's order: tracker, director, queue, restart gate.
void test_unfeatured_hold_then_restart_at_featured() {
  static KeptBoard k;
  k = KeptBoard();
  BILLS(k.b) = mockState();   // Bills in play, no event yet
  setLiveHockey(k, Team::Amerks, false, 1000);
  PhaseTracker p;
  Director d;
  EventQueue q(nullptr);
  q.begin(THREE);
  UnfeaturedRestart gate;
  const int64_t now = sat(19, 30);
  uint32_t ms = 1000;
  uint32_t fgStart = 0, fgEnd = 0, holdEnd = 0, restartAt = 0;
  Card c;
  for (; ms < 60000; ms += 100) {
    if (ms == 3000) {   // the FG lands 2 s into the Amerks F card (its 20 s run far from over)
      BILLS(k.b) = evState("F1", "FG");
      fgStart = ms;
    }
    freshOf(k, Team::Bills) = freshOf(k, Team::Amerks) = ms;
    p.update(k, now, ms);
    c = d.tick(p, DEF_ORDER, now, ms);
    uint64_t mask = 0;
    for (int i = 0; i < 3; i++)
      if (d.isFeatured(THREE.t[i])) mask |= teamBit(THREE.t[i]);
    q.onBoard(k, mask, ms, false);
    q.update(mask, ms);
    Team holdTeam = Team::Amerks;
    const bool holding = q.holdActive(ms, holdTeam);
    if (fgStart && !fgEnd && !q.active()) fgEnd = ms;
    if (fgEnd && !holdEnd && !holding) holdEnd = ms;
    if (holding) TEST_ASSERT_EQUAL((int)Team::Bills, (int)holdTeam);
    if (ms < 3000) assertCard(CardKind::Live, Team::Amerks, LIVE2_F_MS, c, "amerks F before the FG");
    if (gate.update(q.lastEnd(), q.active(), holding, q.queuedCount())) {
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, restartAt, "one restart");
      restartAt = ms;
      d.restartAtFeatured();
    }
    if (restartAt && ms == restartAt + 100) break;
  }
  TEST_ASSERT_TRUE_MESSAGE(fgStart && fgEnd, "the FG played");
  const uint32_t total = playMs(AnimId::FieldGoal);   // two baked passes, no tail stretch (100 ms ticks)
  TEST_ASSERT_TRUE(fgEnd - fgStart >= total && fgEnd - fgStart < total + 100);
  TEST_ASSERT_TRUE(q.lastEnd().valid);
  TEST_ASSERT_FALSE(q.lastEnd().featured);
  TEST_ASSERT_EQUAL((int)Team::Bills, (int)q.lastEnd().team);
  const uint32_t endMs = q.lastEnd().endMs;   // the Bills Peek hold: EVENT_HOLD_UNFEATURED_MS from the FG's end
  TEST_ASSERT_TRUE(holdEnd >= endMs + EVENT_HOLD_UNFEATURED_MS && holdEnd < endMs + EVENT_HOLD_UNFEATURED_MS + 100);
  TEST_ASSERT_EQUAL_UINT32(holdEnd, restartAt);                          // restart as soon as the hold ends
  TEST_ASSERT_TRUE(restartAt < 1000 + LIVE2_F_MS);   // before the F card's natural end: the restart is visible
  assertCard(CardKind::Live, Team::Amerks, LIVE2_F_MS, c, "restart at F");
  TEST_ASSERT_EQUAL_UINT32(restartAt + 100, d.cardStartMs());   // a new F card started on the tick after
  TEST_ASSERT_FALSE(gate.pending());
}

static void test_wifi_watch_up_is_none() {
  WifiWatch w;
  TEST_ASSERT_EQUAL(WifiAction::None, wifiWatchStep(w, true, true, 1000));
  TEST_ASSERT_EQUAL_UINT32(0, w.downSince);
}

static void test_wifi_watch_retry_cadence_and_restart() {
  WifiWatch w;
  const uint32_t t0 = 100000;
  TEST_ASSERT_EQUAL(WifiAction::None, wifiWatchStep(w, false, true, t0));    // first down
  TEST_ASSERT_EQUAL(WifiAction::None, wifiWatchStep(w, false, true, t0 + 29000));
  TEST_ASSERT_EQUAL(WifiAction::Retry, wifiWatchStep(w, false, true, t0 + 30000));
  TEST_ASSERT_EQUAL(WifiAction::None, wifiWatchStep(w, false, true, t0 + 59000));
  TEST_ASSERT_EQUAL(WifiAction::Retry, wifiWatchStep(w, false, true, t0 + 60000));
  TEST_ASSERT_EQUAL(WifiAction::Restart, wifiWatchStep(w, false, true, t0 + 15UL * 60 * 1000));
}

static void test_wifi_watch_up_resets_timers() {
  WifiWatch w;
  wifiWatchStep(w, false, true, 1000);
  TEST_ASSERT_EQUAL(WifiAction::Retry, wifiWatchStep(w, false, true, 31000));
  TEST_ASSERT_EQUAL(WifiAction::None, wifiWatchStep(w, true, true, 40000));
  TEST_ASSERT_EQUAL(WifiAction::None, wifiWatchStep(w, false, true, 50000));    // new outage starts here
  TEST_ASSERT_EQUAL(WifiAction::None, wifiWatchStep(w, false, true, 79000));
  TEST_ASSERT_EQUAL(WifiAction::Retry, wifiWatchStep(w, false, true, 80000));
}

static void test_wifi_watch_not_allowed_never_retries() {
  WifiWatch w;
  for (uint32_t t = 0; t <= 20UL * 60 * 1000; t += 10000)
    TEST_ASSERT_EQUAL(WifiAction::None, wifiWatchStep(w, false, false, t));
  TEST_ASSERT_EQUAL_UINT32(0, w.downSince);
}

static void test_wifi_watch_millis_wrap() {
  WifiWatch w;
  const uint32_t t0 = 0xFFFFFFFFu - 10000;   // outage starts 10 s before the wrap
  TEST_ASSERT_EQUAL(WifiAction::None, wifiWatchStep(w, false, true, t0));
  TEST_ASSERT_EQUAL(WifiAction::None, wifiWatchStep(w, false, true, t0 + 29000));       // wrapped
  TEST_ASSERT_EQUAL(WifiAction::Retry, wifiWatchStep(w, false, true, t0 + 30000));
  TEST_ASSERT_EQUAL(WifiAction::Restart, wifiWatchStep(w, false, true, t0 + WIFI_RESTART_AFTER_MS));
}

// ---------------------------------------------------------------- post-game hold and WIN replays (SPEC 8.4, 8.5)
// Rob 2026-12-06: loss / tie holds 20 min after the end, win 45 min with replays at +15 / +30 (relay ids).

void test_final_hold_constants() {
  TEST_ASSERT_EQUAL_INT64(20 * 60, FINAL_HOLD_LOSS_S);
  TEST_ASSERT_EQUAL_INT64(45 * 60, FINAL_HOLD_WIN_S);
  TEST_ASSERT_EQUAL_INT64(15 * 60, WIN_REPLAY_EVERY_S);   // relay final.ts uses the same three values
  TEST_ASSERT_EQUAL_INT64(FINAL_HOLD_WIN_S, finalHoldS(true));
  TEST_ASSERT_EQUAL_INT64(FINAL_HOLD_LOSS_S, finalHoldS(false));
}

void test_final_window_from_endts_boundaries() {
  const int64_t end = sat(22);
  // loss: held through end + 20 min - 1 s, over at + 20 min
  TEST_ASSERT_EQUAL_UINT32(HOLD_LOSS_MS, finalWindowLeftMs(end, end, 0, 0, FINAL_HOLD_LOSS_S));
  TEST_ASSERT_EQUAL_UINT32(1000, finalWindowLeftMs(end, end + FINAL_HOLD_LOSS_S - 1, 0, 0, FINAL_HOLD_LOSS_S));
  TEST_ASSERT_EQUAL_UINT32(0, finalWindowLeftMs(end, end + FINAL_HOLD_LOSS_S, 0, 0, FINAL_HOLD_LOSS_S));
  // win: + 45 min
  TEST_ASSERT_EQUAL_UINT32(HOLD_WIN_MS - 600000, finalWindowLeftMs(end, end + 600, 0, 0, FINAL_HOLD_WIN_S));
  TEST_ASSERT_EQUAL_UINT32(1000, finalWindowLeftMs(end, end + FINAL_HOLD_WIN_S - 1, 0, 0, FINAL_HOLD_WIN_S));
  TEST_ASSERT_EQUAL_UINT32(0, finalWindowLeftMs(end, end + FINAL_HOLD_WIN_S, 0, 0, FINAL_HOLD_WIN_S));
  // endTs ahead of the device clock counts as now: never more than the window
  TEST_ASSERT_EQUAL_UINT32(HOLD_LOSS_MS, finalWindowLeftMs(end + 300, end, 0, 0, FINAL_HOLD_LOSS_S));
  // endTs wins over a seen change (millis basis)
  TEST_ASSERT_EQUAL_UINT32(0, finalWindowLeftMs(end, end + 3600, 5000, 5000, FINAL_HOLD_LOSS_S));
}

void test_final_window_fallback_without_endts_or_clock() {
  // no endTs: from the seen change (millis), 20 / 45 min
  TEST_ASSERT_EQUAL_UINT32(HOLD_LOSS_MS, finalWindowLeftMs(0, sat(22), 5000, 5000, FINAL_HOLD_LOSS_S));
  TEST_ASSERT_EQUAL_UINT32(1, finalWindowLeftMs(0, sat(22), 5000, 5000 + HOLD_LOSS_MS - 1, FINAL_HOLD_LOSS_S));
  TEST_ASSERT_EQUAL_UINT32(0, finalWindowLeftMs(0, sat(22), 5000, 5000 + HOLD_LOSS_MS, FINAL_HOLD_LOSS_S));
  TEST_ASSERT_EQUAL_UINT32(0, finalWindowLeftMs(0, sat(22), 5000, 5000 + HOLD_WIN_MS, FINAL_HOLD_WIN_S));
  TEST_ASSERT_EQUAL_UINT32(1, finalWindowLeftMs(0, sat(22), 5000, 5000 + HOLD_WIN_MS - 1, FINAL_HOLD_WIN_S));
  // millis wrap-around
  TEST_ASSERT_EQUAL_UINT32(HOLD_LOSS_MS - 2000, finalWindowLeftMs(0, 0, 0xFFFFFC18u, 1000, FINAL_HOLD_LOSS_S));
  // endTs but no clock yet: the millis fallback
  TEST_ASSERT_EQUAL_UINT32(HOLD_LOSS_MS, finalWindowLeftMs(sat(22), 0, 5000, 5000, FINAL_HOLD_LOSS_S));
  // neither: not held (a final already up at boot without endTs)
  TEST_ASSERT_EQUAL_UINT32(0, finalWindowLeftMs(0, sat(22), 0, 5000, FINAL_HOLD_LOSS_S));
}

void test_final_win_replay_id_and_live_board() {
  TEST_ASSERT_TRUE(isWinReplayId("2026020481-final-r1"));
  TEST_ASSERT_TRUE(isWinReplayId("401873082-final-r2"));
  TEST_ASSERT_FALSE(isWinReplayId("2026020481-final"));
  TEST_ASSERT_FALSE(isWinReplayId("2026020481-final-r"));
  TEST_ASSERT_FALSE(isWinReplayId("2026020481-final-rx"));
  TEST_ASSERT_FALSE(isWinReplayId("2026020481-512"));
  TEST_ASSERT_FALSE(isWinReplayId(""));
  TEST_ASSERT_FALSE(isWinReplayId(nullptr));
  KeptBoard k;
  TEST_ASSERT_FALSE(boardHasLiveGame(k));
  setHockey(k, Team::Amerks, GameState::In, false, 0);   // ATGAME is not live
  TEST_ASSERT_FALSE(boardHasLiveGame(k));
  setHockey(k, Team::Sabres, GameState::In, true, 0);
  TEST_ASSERT_TRUE(boardHasLiveGame(k));
  KeptBoard b;
  setBills(b, GameState::In, 0, "Q2");
  TEST_ASSERT_TRUE(boardHasLiveGame(b));
}

void test_parse_end_ts() {
  BoardState b = parseLit(
      R"({"bills":{"state":"post","endTs":1796614800},"sabres":{"state":"post","endTs":1796610000},"roc":{"state":"post"}})");
  TEST_ASSERT_EQUAL_INT64(1796614800, BILLS(b).endTs);
  TEST_ASSERT_EQUAL_INT64(1796610000, SABRES(b).endTs);
  TEST_ASSERT_EQUAL_INT64(0, AMERKS(b).endTs);   // missing (older relay)
  BoardState c = parseLit(R"({"bills":{"state":"post","endTs":"x"},"sabres":{"state":"post","endTs":-5}})");
  TEST_ASSERT_EQUAL_INT64(0, BILLS(c).endTs);
  TEST_ASSERT_EQUAL_INT64(0, SABRES(c).endTs);
}

// A Sabres final ending at `end` (relay endTs), won or lost.
static HockeyState &setSabresFinal(KeptBoard &k, bool win, int64_t end) {
  HockeyState &h = setHockey(k, Team::Sabres, GameState::Post, true, sun(19));
  h.usScore = win ? 4 : 1;
  h.oppScore = win ? 1 : 3;
  h.endTs = end;
  return h;
}

void test_phase_hold_from_endts_loss_and_win() {
  const int64_t end = sat(22);
  for (int w = 0; w < 2; w++) {
    const bool win = w == 1;
    const int64_t holdS = win ? FINAL_HOLD_WIN_S : FINAL_HOLD_LOSS_S;
    KeptBoard k;
    setSabresFinal(k, win, end);
    PhaseTracker p;   // boots with the final already up: endTs still holds it (no seen change needed)
    p.update(k, end + 60, 1000);
    TEST_ASSERT_EQUAL((int)Phase::Final, (int)p.view(Team::Sabres).phase);
    TEST_ASSERT_TRUE(p.view(Team::Sabres).held);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)(holdS - 60) * 1000, p.view(Team::Sabres).holdLeftMs);
    TEST_ASSERT_TRUE(p.view(Team::Sabres).peek);   // inside FINAL_PEEK_S
    p.update(k, end + FINAL_PEEK_S, 2000);
    TEST_ASSERT_FALSE(p.view(Team::Sabres).peek);
    TEST_ASSERT_TRUE(p.view(Team::Sabres).held);
    p.update(k, end + holdS - 1, 3000);
    TEST_ASSERT_TRUE(p.view(Team::Sabres).held);
    TEST_ASSERT_EQUAL_UINT32(1000, p.view(Team::Sabres).holdLeftMs);
    p.update(k, end + holdS, 4000);
    TEST_ASSERT_FALSE(p.view(Team::Sabres).held);
    TEST_ASSERT_EQUAL_UINT32(0, p.view(Team::Sabres).holdLeftMs);
    TEST_ASSERT_EQUAL((int)Phase::Final, (int)p.view(Team::Sabres).phase);   // still a final card until 06:00
  }
  // a tie holds like a loss
  KeptBoard t;
  HockeyState &h = setSabresFinal(t, false, end);
  h.usScore = h.oppScore = 2;
  PhaseTracker q;
  q.update(t, end + FINAL_HOLD_LOSS_S, 1000);
  TEST_ASSERT_FALSE(q.view(Team::Sabres).held);
  // Bills: the same rule from its own endTs
  KeptBoard b;
  setBills(b, GameState::Post, sun(13) + 7 * 86400, "FINAL");
  BILLS(b.b).bufScore = 24;
  BILLS(b.b).oppScore = 10;
  BILLS(b.b).endTs = end;
  PhaseTracker r;
  r.update(b, end + FINAL_HOLD_LOSS_S, 1000);
  TEST_ASSERT_TRUE(r.view(Team::Bills).held);   // a win: 45 min
  r.update(b, end + FINAL_HOLD_WIN_S, 2000);
  TEST_ASSERT_FALSE(r.view(Team::Bills).held);
}

// After the hold the final is a normal 10 s rotation card until 06:00 (SPEC 8.2 #1, 8.5).
void test_idle_after_hold_final_card_until_0600() {
  const int64_t end = sat(21, 40);
  KeptBoard k;
  setSabresFinal(k, false, end);
  setBills(k, GameState::Pre, sun(13));
  PhaseTracker p;
  Card out[8];
  p.update(k, end + 60, 1000);
  TEST_ASSERT_EQUAL(1, buildIdlePlaylist(p, end + 60, Team::Bills, out));
  assertCard(CardKind::Final, Team::Sabres, HOLD_LOSS_MS - 60000, out[0], "held");
  p.update(k, end + FINAL_HOLD_LOSS_S, 2000);
  TEST_ASSERT_EQUAL(3, buildIdlePlaylist(p, end + FINAL_HOLD_LOSS_S, Team::Bills, out));
  assertCard(CardKind::Final, Team::Sabres, IDLE_FINAL_MS, out[0], "final 10 s");
  assertCard(CardKind::Next, Team::Bills, IDLE_NEXT_MS, out[1], "bills next");
  p.update(k, sun(5, 59), 3000);
  TEST_ASSERT_EQUAL((int)Phase::Final, (int)p.view(Team::Sabres).phase);
  p.update(k, sun(6), 4000);
  TEST_ASSERT_TRUE(p.view(Team::Sabres).phase != Phase::Final);   // the 06:00 cutoff, as before
}

// Live wins over a hold; when nothing is live again the hold resumes for the time it has left (SPEC 8.5).
void test_director_live_preempts_hold_then_resumes() {
  const int64_t end = sat(21, 40);
  KeptBoard k;
  setSabresFinal(k, false, end);
  setBills(k, GameState::Pre, sun(13));
  PhaseTracker p;
  Director d;
  uint32_t ms = 1000;
  p.update(k, end + 60, ms);
  Card c = d.tick(p, DEF_ORDER, end + 60, ms);
  assertCard(CardKind::Final, Team::Sabres, HOLD_LOSS_MS - 60000, c, "hold");
  // 5 min in, the Bills kick off: the hold is cut at once (not at the end of its 19 min dwell)
  setBills(k, GameState::In, 0, "Q1");
  ms += 240000;
  freshOf(k, Team::Bills) = ms;
  p.update(k, end + 300, ms);
  c = d.tick(p, DEF_ORDER, end + 300, ms);
  TEST_ASSERT_TRUE(d.liveMode());
  TEST_ASSERT_EQUAL_UINT32(ms, d.cardStartMs());
  assertCard(CardKind::Live, Team::Bills, LIVE_HOLD_MS, c, "live wins");
  // the held final does not take a peek slot (its 3 min peek window is over) and never holds while live
  TEST_ASSERT_TRUE(p.view(Team::Sabres).held);
  TEST_ASSERT_FALSE(p.view(Team::Sabres).peek);
  // 10 min in, the Bills game is no longer live (e.g. the relay's "in" was early): the hold resumes for 10 min
  setBills(k, GameState::Pre, sun(13));
  ms += 300000;
  p.update(k, end + 600, ms);
  c = d.tick(p, DEF_ORDER, end + 600, ms);
  TEST_ASSERT_FALSE(d.liveMode());
  assertCard(CardKind::Final, Team::Sabres, HOLD_LOSS_MS - 600000, c, "hold resumes for what is left");
  // past the window: the normal rotation
  c = nextCard(d, p, k, end + FINAL_HOLD_LOSS_S, ms);
  assertCard(CardKind::Final, Team::Sabres, IDLE_FINAL_MS, c, "final 10 s after the hold");
}

// A final arriving while another game is live: today's peek slot (8.3), not a hold.
void test_live_final_with_endts_takes_peek_slot_not_hold() {
  const int64_t end = sat(21, 40);
  KeptBoard k;
  uint32_t ms = 1000;
  setLiveHockey(k, Team::Amerks, false, ms);
  setSabresFinal(k, true, end);
  setBills(k, GameState::Pre, sun(13));
  PhaseTracker p;
  p.update(k, end + 10, ms);
  TEST_ASSERT_TRUE(p.view(Team::Sabres).held);
  TEST_ASSERT_TRUE(p.view(Team::Sabres).peek);
  Card out[8];
  int cursor = 0;
  Team f = Team::Bills;
  TEST_ASSERT_EQUAL(2, buildLivePlaylist(p, DEF_ORDER, ms, cursor, f, out));
  assertCard(CardKind::Live, Team::Amerks, LIVE2_F_MS, out[0], "F amerks");
  assertCard(CardKind::Final, Team::Sabres, LIVE2_PEEK_MS, out[1], "final in the peek slot");
  p.update(k, end + FINAL_PEEK_S, ms);
  TEST_ASSERT_EQUAL(1, buildLivePlaylist(p, DEF_ORDER, ms, cursor, f, out));   // Amerks alone, in play
}

// A WIN replay while any game is live is recorded, not played; with nothing live it plays (SPEC 8.4).
void test_queue_win_replay_recorded_while_live() {
  FakeStore st;
  EventQueue q(&st);
  q.begin(THREE);
  BillsState pre = mockState();
  pre.state = GameState::Pre;
  HockeyState fin = hkEv("2026020481-final", "WIN");
  fin.state = GameState::Post;
  HockeyState none;
  TEST_ASSERT_EQUAL(EventDecision::Ignored, q.onBoard(board3(pre, hkNoEv(), none), M_SABRES, 0, false));   // primes
  // the first WIN plays even with a live game (as before: 8.3 WIN animation, then the peek slot)
  BillsState live = mockState();   // Bills "in"
  TEST_ASSERT_EQUAL(EventDecision::Started, q.onBoard(board3(live, fin, none), M_BILLS, 1000, false));
  TEST_ASSERT_EQUAL(AnimId::HockeyWin, q.currentAnim());
  TEST_ASSERT_TRUE(q.currentTeam() == Team::Sabres);
  q.stop();
  // +15 min, the Bills still live: r1 is recorded (persisted), never played
  HockeyState r1 = fin;
  snprintf(r1.eventId, sizeof r1.eventId, "%s", "2026020481-final-r1");
  TEST_ASSERT_EQUAL(EventDecision::Recorded, q.onBoard(board3(live, r1, none), M_BILLS, 2000, false));
  TEST_ASSERT_FALSE(q.active());
  TEST_ASSERT_EQUAL_STRING("2026020481-final-r1", st.id[Team::Sabres]);
  // the Bills game ends: r1 does not come back (already recorded)
  TEST_ASSERT_EQUAL(EventDecision::Ignored, q.onBoard(board3(pre, r1, none), M_SABRES, 3000, false));
  // +30 min, nothing live: r2 plays, once
  HockeyState r2 = fin;
  snprintf(r2.eventId, sizeof r2.eventId, "%s", "2026020481-final-r2");
  TEST_ASSERT_EQUAL(EventDecision::Started, q.onBoard(board3(pre, r2, none), M_SABRES, 4000, false));
  TEST_ASSERT_EQUAL(AnimId::HockeyWin, q.currentAnim());
  TEST_ASSERT_TRUE(q.currentTeam() == Team::Sabres);
  q.stop();
  TEST_ASSERT_EQUAL(EventDecision::Ignored, q.onBoard(board3(pre, r2, none), M_SABRES, 5000, false));
  // an Amerks home game in progress (ATGAME) is not live: a replay plays
  HockeyState atGame = hkNoEv("ht");
  atGame.detail = false;
  HockeyState r3 = fin;
  snprintf(r3.eventId, sizeof r3.eventId, "%s", "2026020490-final-r1");
  TEST_ASSERT_EQUAL(EventDecision::Started, q.onBoard(board3(pre, r3, atGame), M_SABRES, 6000, false));
}

// ------------------------------------------------------------------ panel self-heal scheduling
static void test_panel_reinit_interval() {
  TEST_ASSERT_EQUAL_UINT32(5UL * 60 * 1000, PANEL_REINIT_MS);   // default: every 5 minutes
  const uint32_t boot = 12000;
  TEST_ASSERT_FALSE(panelReinitDue(boot, boot, false, false));
  TEST_ASSERT_FALSE(panelReinitDue(boot + PANEL_REINIT_MS - 1, boot, false, false));
  TEST_ASSERT_TRUE(panelReinitDue(boot + PANEL_REINIT_MS, boot, false, false));
  TEST_ASSERT_TRUE(panelReinitDue(boot + 3 * PANEL_REINIT_MS, boot, false, false));   // late loop: still runs
  // after the caller records the re-init, the next one is a full interval later
  const uint32_t last = boot + PANEL_REINIT_MS;
  TEST_ASSERT_FALSE(panelReinitDue(last + 1, last, false, false));
  TEST_ASSERT_TRUE(panelReinitDue(last + PANEL_REINIT_MS, last, false, false));
  // custom interval; 0 = off
  TEST_ASSERT_TRUE(panelReinitDue(1000, 0, false, false, 1000));
  TEST_ASSERT_FALSE(panelReinitDue(999, 0, false, false, 1000));
  TEST_ASSERT_FALSE(panelReinitDue(0xFFFFFFFFu, 0, false, false, 0));
}

static void test_panel_reinit_defers_during_animation() {
  const uint32_t last = 1000, due = last + PANEL_REINIT_MS;
  TEST_ASSERT_FALSE(panelReinitDue(due, last, true, false));             // touchdown playing: not now
  TEST_ASSERT_FALSE(panelReinitDue(due + 15000, last, true, false));     // still playing
  TEST_ASSERT_TRUE(panelReinitDue(due + 15020, last, false, false));     // first loop after it ends: runs at once
  TEST_ASSERT_FALSE(panelReinitDue(last + 1000, last, false, false));    // not due: an ending animation alone does nothing
  // simulated loop: a 20 s celebration that starts just before the re-init is due
  uint32_t lastReinit = last;
  int reinits = 0;
  uint32_t ranAt = 0;
  const uint32_t animStart = due - 2000, animEnd = due + 18000;
  for (uint32_t t = last; t <= due + 60000; t += 20) {
    const bool animating = t >= animStart && t < animEnd;
    if (panelReinitDue(t, lastReinit, animating, false)) {
      TEST_ASSERT_FALSE(animating);
      lastReinit = t;
      ranAt = t;
      reinits++;
    }
  }
  TEST_ASSERT_EQUAL(1, reinits);
  TEST_ASSERT_EQUAL_UINT32(animEnd, ranAt);
}

static void test_panel_reinit_never_during_ota() {
  const uint32_t last = 0, due = PANEL_REINIT_MS;
  TEST_ASSERT_FALSE(panelReinitDue(due, last, false, true));
  TEST_ASSERT_FALSE(panelReinitDue(due + 10UL * 60 * 1000, last, false, true));   // long download: still never
  TEST_ASSERT_FALSE(panelReinitDue(due, last, true, true));                        // both blocks
  TEST_ASSERT_TRUE(panelReinitDue(due + 10UL * 60 * 1000, last, false, false));    // failed download ended: runs
  // animation ends while OTA is still busy: still waits for OTA
  TEST_ASSERT_FALSE(panelReinitDue(due + 1, last, false, true));
}

static void test_panel_reinit_millis_wrap() {
  const uint32_t last = 0xFFFFFFFFu - 60000;   // millis() wraps 60 s after the last re-init
  TEST_ASSERT_FALSE(panelReinitDue(last + 120000, last, false, false));
  TEST_ASSERT_TRUE(panelReinitDue(last + PANEL_REINIT_MS, last, false, false));
  TEST_ASSERT_FALSE(panelReinitDue(last + PANEL_REINIT_MS, last, true, false));
}

static void test_panel_health_restart() {
  const uint32_t boot = 5000;
  const uint32_t never = boot - PANEL_HEALTH_MIN_GAP_MS;   // main.cpp starts the gap as already elapsed
  TEST_ASSERT_EQUAL(2, PANEL_HEALTH_FAILS);
  TEST_ASSERT_FALSE(panelHealthRestartDue(boot, never, 0, false));   // healthy
  TEST_ASSERT_FALSE(panelHealthRestartDue(boot, never, 1, false));   // one bad read: could be a glitch, wait
  TEST_ASSERT_TRUE(panelHealthRestartDue(boot, never, 2, false));    // two in a row: restart at once
  TEST_ASSERT_TRUE(panelHealthRestartDue(boot, never, 9, false));
  TEST_ASSERT_FALSE(panelHealthRestartDue(boot, never, 2, true));    // never during OTA
  // rate limit: a check that keeps failing right after a restart (false alarm, or a fault a restart cannot fix)
  // restarts at most once per PANEL_HEALTH_MIN_GAP_MS
  const uint32_t restarted = boot;
  TEST_ASSERT_FALSE(panelHealthRestartDue(restarted + 2000, restarted, 2, false));
  TEST_ASSERT_FALSE(panelHealthRestartDue(restarted + PANEL_HEALTH_MIN_GAP_MS - 1, restarted, 60, false));
  TEST_ASSERT_TRUE(panelHealthRestartDue(restarted + PANEL_HEALTH_MIN_GAP_MS, restarted, 60, false));
  // millis() wrap
  const uint32_t late = 0xFFFFFFFFu - 1000;
  TEST_ASSERT_FALSE(panelHealthRestartDue(late + 30000, late, 2, false));
  TEST_ASSERT_TRUE(panelHealthRestartDue(late + PANEL_HEALTH_MIN_GAP_MS, late, 2, false));
  // simulated loop: 1 s checks, the panel breaks at t=10 s and a restart fixes it
  uint32_t lastHealth = 0 - PANEL_HEALTH_MIN_GAP_MS;
  int bad = 0, restarts = 0;
  bool broken = false;
  uint32_t fixedAt = 0;
  for (uint32_t t = 0; t <= 30000; t += PANEL_HEALTH_CHECK_MS) {
    if (t == 10000) broken = true;
    bad = broken ? bad + 1 : 0;
    if (panelHealthRestartDue(t, lastHealth, bad, false)) {
      restarts++;
      lastHealth = t;
      bad = 0;
      broken = false;
      fixedAt = t;
    }
  }
  TEST_ASSERT_EQUAL(1, restarts);
  TEST_ASSERT_EQUAL_UINT32(11000, fixedAt);   // dark for about 1-2 s
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_live);
  RUN_TEST(test_live_down);
  RUN_TEST(test_halftime);
  RUN_TEST(test_final_win);
  RUN_TEST(test_final_loss);
  RUN_TEST(test_wifi_setup);
  RUN_TEST(test_no_wifi);
  RUN_TEST(test_address_screen);
  RUN_TEST(test_boot_button_lengths);
  RUN_TEST(test_boot_button_hold_fires_at_5000);
  RUN_TEST(test_boot_button_bounce);
  RUN_TEST(test_address_timer_press);
  RUN_TEST(test_address_timer_first_join);
  RUN_TEST(test_address_timer_waits_for_celebration);
  RUN_TEST(test_render_every_relay_case);
  RUN_TEST(test_next_game);
  RUN_TEST(test_next_game_one_day_label);
  RUN_TEST(test_gameday);
  RUN_TEST(test_offseason);
  RUN_TEST(test_offseason_clock_formats);
  RUN_TEST(test_choose_screen);
  RUN_TEST(test_eastern_time);
  RUN_TEST(test_choose_idle);
  RUN_TEST(test_choose_post_and_clock_sources);
  RUN_TEST(test_countdown_ticks_from_board_clock);
  RUN_TEST(test_next_line_rotation);
  RUN_TEST(test_next_round_line_steps);
  RUN_TEST(test_next_round_absent_or_too_wide_has_no_step);
  RUN_TEST(test_next_round_screens);
  RUN_TEST(test_next_round_not_on_live_final_or_static);
  RUN_TEST(test_parse_next_round);
  RUN_TEST(test_text_widths);
  RUN_TEST(test_dim_color);
  RUN_TEST(test_parse_live);
  RUN_TEST(test_parse_variants);
  RUN_TEST(test_parse_missing_fields);
  RUN_TEST(test_parse_rejects_bad_bodies);
  RUN_TEST(test_parse_extras);
  RUN_TEST(test_quarter_text);
  RUN_TEST(test_down_line_text);
  RUN_TEST(test_anim_decoder_matches_gifs);
  RUN_TEST(test_anim_decoder_rejects_corrupt_data);
  RUN_TEST(test_dynamic_tail_matches_gif_last_frames);
  RUN_TEST(test_redzone_frames_match_gif);
  RUN_TEST(test_redzone_alternation_timing);
  RUN_TEST(test_brk_frames_match_mockups);
  RUN_TEST(test_brk_alternation_and_priority);
  RUN_TEST(test_brk_parse);
  RUN_TEST(test_brk_labels);
  RUN_TEST(test_pat_mapping_and_ids);
  RUN_TEST(test_anim_repeats);
  RUN_TEST(test_fg_plays_twice_no_tail);
  RUN_TEST(test_non_scoring_anims_play_once);
  RUN_TEST(test_queue_td_first_chain_plays_each_twice);
  RUN_TEST(test_queue_pat_after_seen_td);
  RUN_TEST(test_queue_pat_without_td_plays_td_first);
  RUN_TEST(test_queue_pat_replaces_waiting_td);
  RUN_TEST(test_event_kind_to_animation);
  RUN_TEST(test_event_kind_from_relay_cases);
  RUN_TEST(test_event_new_id_plays_once);
  RUN_TEST(test_event_persisted_id_survives_reboot);
  RUN_TEST(test_event_mock_plays_but_never_persists);
  RUN_TEST(test_event_queue_latest_wins);
  RUN_TEST(test_event_playback_timeline);
  RUN_TEST(test_queue_boot_priming_never_plays_first_block);
  RUN_TEST(test_queue_priming_per_team_when_block_appears_later);
  RUN_TEST(test_queue_source_flip_records_without_playing);
  RUN_TEST(test_queue_missing_src_keeps_last_source);
  RUN_TEST(test_queue_detail_false_never_plays);
  RUN_TEST(test_queue_long_id_40_bytes_plays_once);
  RUN_TEST(test_queue_fifo_across_teams_newer_replaces_same_team);
  RUN_TEST(test_queue_tail_decided_at_start_from_featured_mask);
  RUN_TEST(test_queue_unfeatured_fg_sets_hold);
  RUN_TEST(test_queue_win_tail_never_overridden);
  RUN_TEST(test_queue_mock_plays_not_persisted_not_primed);
  RUN_TEST(test_queue_nvs_keys_per_team);
  RUN_TEST(test_demo_steps_match_mockups);
  RUN_TEST(test_demo_covers_everything_and_renders);
  RUN_TEST(test_updating_screen);
  RUN_TEST(test_semver_parse);
  RUN_TEST(test_semver_precedence);
  RUN_TEST(test_semver_is_newer);
  RUN_TEST(test_manifest_validation);
  RUN_TEST(test_ota_decide);
  RUN_TEST(test_ota_decide_relay_gone);
  RUN_TEST(test_ota_relay_silence);
  RUN_TEST(test_ota_schedule);
  RUN_TEST(test_ota_schedule_fires_once_per_night);
  RUN_TEST(test_ota_nightly_retry_until_0430);
  RUN_TEST(test_ota_attempt_counter);
  RUN_TEST(test_manifest_now_flag);
  RUN_TEST(test_ota_decide_now);
  RUN_TEST(test_ota_now_cannot_loop);
  RUN_TEST(test_ota_now_check_interval);
  RUN_TEST(test_poll_backoff_cap_when_pending_verify);
  RUN_TEST(test_rollback_gate);
  RUN_TEST(test_safe_mode_screen);
  RUN_TEST(test_safe_mode_screen_priority);
  RUN_TEST(test_live_stale_blanks_clock);
  RUN_TEST(test_event_skip_marks_handled_without_playing);
  RUN_TEST(test_light_color_header_bars);
  RUN_TEST(test_brightness_constants);
  RUN_TEST(test_brightness_day_night_boundaries);
  RUN_TEST(test_brightness_live_game_exception);
  RUN_TEST(test_brightness_never_above_cap);
  RUN_TEST(test_brightness_fader);
  RUN_TEST(test_brightness_live_early_keeps_day_at_night);
  RUN_TEST(test_brightness_late_start_dims_after_22);
  RUN_TEST(test_ota_summary_any_team_in);
  RUN_TEST(test_ota_summary_earliest_future_start);
  RUN_TEST(test_mock_session_restores_tracker_and_director);
  RUN_TEST(test_crash_reason_classes);
  RUN_TEST(test_crash_power_on_starts_clean);
  RUN_TEST(test_crash_three_in_ten_minutes_enters_safe_mode);
  RUN_TEST(test_crash_spread_out_does_not_enter_safe_mode);
  RUN_TEST(test_crash_software_resets_do_not_count);
  RUN_TEST(test_crash_power_cycle_and_reset_button_clear);
  RUN_TEST(test_crash_new_firmware_and_corruption_start_over);
  RUN_TEST(test_crash_safe_mode_ends_after_30_min_without_crash);
  RUN_TEST(test_crash_crash_in_safe_mode_restarts_the_30_minutes);
  RUN_TEST(test_crash_keeps_only_the_newest_crashes);
  RUN_TEST(test_block_guard);
  RUN_TEST(test_soak_stats);
  RUN_TEST(test_board_live_fixture_parses);
  RUN_TEST(test_board_mock_td_live_parses);
  RUN_TEST(test_board_uses_top_level_poll_and_ts);
  RUN_TEST(test_board_without_bills_is_failure);
  RUN_TEST(test_every_relay_case_as_board);
  RUN_TEST(test_hockey_pre_fixture);
  RUN_TEST(test_hockey_live_fixture);
  RUN_TEST(test_hockey_int_fixture);
  RUN_TEST(test_hockey_final_w_fixture);
  RUN_TEST(test_hockey_final_so_fixture);
  RUN_TEST(test_hockey_pp_and_so_shapes);
  RUN_TEST(test_hockey_bad_block_isolated);
  RUN_TEST(test_hockey_sog_parse);
  RUN_TEST(test_hockey_opp_bg_parse_default);
  RUN_TEST(test_hockey_wrong_types_and_long_strings);
  RUN_TEST(test_hockey_team_style_values);
  RUN_TEST(test_hk_live_sabres);
  RUN_TEST(test_hk_live_amerks);
  RUN_TEST(test_hk_live_amerks_worst);
  RUN_TEST(test_hk_live_amerks_2digit);
  RUN_TEST(test_hk_live_amerks_unknown_shots);
  RUN_TEST(test_hk_pp_us_clock);
  RUN_TEST(test_hk_pp_us_alt);
  RUN_TEST(test_hk_pk_alt);
  RUN_TEST(test_hk_pp_amerks_alt);
  RUN_TEST(test_hk_pp_noclock);
  RUN_TEST(test_hk_sog);
  RUN_TEST(test_hk_sog_text_unknown);
  RUN_TEST(test_hk_sum_table);
  RUN_TEST(test_hk_sum_table_missing_data);
  RUN_TEST(test_hk_sum_frames);
  RUN_TEST(test_hk_sum_collapse);
  RUN_TEST(test_hockey_persum_parse);
  RUN_TEST(test_hk_alt_pick);
  RUN_TEST(test_hk_int_end);
  RUN_TEST(test_hk_int_clock);
  RUN_TEST(test_hk_shootout);
  RUN_TEST(test_hk_ot);
  RUN_TEST(test_hk_scorer);
  RUN_TEST(test_hk_scorer_long);
  RUN_TEST(test_hk_opp_goal);
  RUN_TEST(test_hk_scorer_fit_rule);
  RUN_TEST(test_hk_opp_bg_default);
  RUN_TEST(test_hk_odd_period_strings);
  RUN_TEST(test_hk_pp_text_variants);
  RUN_TEST(test_hk_final_a);
  RUN_TEST(test_hk_final_w);
  RUN_TEST(test_hk_final_l);
  RUN_TEST(test_hk_final_otl);
  RUN_TEST(test_hk_next_sabres);
  RUN_TEST(test_hk_next_sabres_worst);
  RUN_TEST(test_hk_next_amerks_away);
  RUN_TEST(test_hk_next_amerks_home);
  RUN_TEST(test_hk_gameday_sabres);
  RUN_TEST(test_roc_at_game);
  RUN_TEST(test_roc_away_nofeed);
  RUN_TEST(test_clock_sabres);
  RUN_TEST(test_clock_amerks);
  RUN_TEST(test_clock_bills_matches_offseason);
  RUN_TEST(test_hk_final_line_fit_rule);
  RUN_TEST(test_hk_next_edges);
  RUN_TEST(test_board_url_shape);
  RUN_TEST(test_mock_query_parser);
  RUN_TEST(test_test_screen_timeout);
  RUN_TEST(test_hk_anims_match_gifs);
  RUN_TEST(test_hk_anim_tails_follow_state);
  RUN_TEST(test_anim_for_hockey);
  RUN_TEST(test_hk_anim_tail_override_timeline);
  RUN_TEST(test_demo_covers_every_hockey_screen);
  RUN_TEST(test_demo_find_step_and_teams);
  RUN_TEST(test_render_anim_tail_ignores_hockey_tails);
  RUN_TEST(test_render_anim_pos_hockey_vs_bills);
  RUN_TEST(test_board_order_parsed_and_defaulted);
  RUN_TEST(test_board_all_equals_parse_board_for_every_fixture);
  RUN_TEST(test_merge_empty_block_keeps_live_sabres);
  RUN_TEST(test_merge_empty_block_accepted_after_6h);
  RUN_TEST(test_merge_non_empty_block_resets_empty_run);
  RUN_TEST(test_merge_empty_block_accepted_when_kept_is_over);
  RUN_TEST(test_merge_stale_block_only_fills_empty_slot);
  RUN_TEST(test_merge_missing_block_leaves_team);
  RUN_TEST(test_merge_one_bad_block_others_fresh);
  RUN_TEST(test_merge_fresh_block_replaces_and_marks_fresh);
  RUN_TEST(test_block_empty_definitions);
  RUN_TEST(test_phase_next_today_boundary_0800);
  RUN_TEST(test_phase_horizon_21_days_is_none);
  RUN_TEST(test_phase_hockey_detail_false_is_atgame);
  RUN_TEST(test_phase_live_break_and_bills_half);
  RUN_TEST(test_phase_final_until_0600_then_next);
  RUN_TEST(test_phase_final_cutoff_from_endts_after_reboot);
  RUN_TEST(test_phase_hold_fallback_only_after_seen_transition);
  RUN_TEST(test_phase_hold_fallback_tie_expires_after_20_min);
  RUN_TEST(test_phase_stale_after_3_min_without_fresh_block);
  RUN_TEST(test_phase_web_final_without_scores_skips_final);
  RUN_TEST(test_phase_no_clock_next_or_none);
  RUN_TEST(test_phase_live_early_rules);
  RUN_TEST(test_phase_hold_left_ms_fallback_win);
  RUN_TEST(test_idle_quiet_day_cycle_46s);
  RUN_TEST(test_idle_order_finals_today_atgame_next_clock);
  RUN_TEST(test_idle_pregame_focus_30min);
  RUN_TEST(test_idle_held_final_holds_alone_win_45min);
  RUN_TEST(test_idle_clock_only_60s_slogan_advances);
  RUN_TEST(test_idle_card_cut_when_phase_changes);
  RUN_TEST(test_idle_no_clock_shows_next_and_clock_cards);
  RUN_TEST(test_director_restart_and_mode_change_at_boundary);
  RUN_TEST(test_live_single_in_play_holds);
  RUN_TEST(test_live_single_break_rotates_others_no_clock);
  RUN_TEST(test_live_two_featured_by_order);
  RUN_TEST(test_live_break_handover_and_takeback);
  RUN_TEST(test_live_three_games_16_10_8);
  RUN_TEST(test_live_stale_counts_as_break_for_featuring);
  RUN_TEST(test_live_final_takes_peek_slot_3min_then_leaves);
  RUN_TEST(test_live_amerks_home_atgame_never_slotted);
  RUN_TEST(test_live_to_idle_when_last_game_ends);
  RUN_TEST(test_card_hockey_live_alternates_pp_then_clock);
  RUN_TEST(test_card_hockey_live_scorer_window_30s);
  RUN_TEST(test_card_hockey_live_rotates_pp_scorer_sog);
  RUN_TEST(test_card_amerks_live_period_only);
  RUN_TEST(test_card_amerks_inferred_pp_alternate);
  RUN_TEST(test_card_amerks_alternate_never_sog);
  RUN_TEST(test_card_sabres_ignore_inferred_pp);
  RUN_TEST(test_card_hockey_opp_goal_line_5s_featured_only);
  RUN_TEST(test_card_hockey_peek_is_still_clock);
  RUN_TEST(test_card_hockey_break_end_then_int_clock);
  RUN_TEST(test_card_hockey_break_summary_cycle);
  RUN_TEST(test_card_hockey_break_summary_frames_drop_out);
  RUN_TEST(test_card_hockey_break_opens_at_end_from_slot_start);
  RUN_TEST(test_slot_clock);
  RUN_TEST(test_card_hockey_stale_hides_clock);
  RUN_TEST(test_card_hockey_final_status_record_cycle);
  RUN_TEST(test_card_hockey_final_hold_alternates_game_table);
  RUN_TEST(test_card_hockey_next_amerks_three_steps);
  RUN_TEST(test_card_hockey_today_gameday_step);
  RUN_TEST(test_card_bills_peek_no_down_line_rails_on);
  RUN_TEST(test_card_bills_live_matches_choose_screen);
  RUN_TEST(test_card_bills_final_today_next);
  RUN_TEST(test_card_bills_next_steps_from_slot_start);
  RUN_TEST(test_card_bills_today_steps_from_slot_start);
  RUN_TEST(test_card_clock_slogans_three_teams);
  RUN_TEST(test_alt_tracker_first_observation_never_opp_goal);
  RUN_TEST(test_scorer_line_rule_shared);
  RUN_TEST(test_evening_scene_table_and_synthetic_time);
  RUN_TEST(test_evening_8_8_card_sequence);
  RUN_TEST(test_evening_prime_for_scene_step);
  RUN_TEST(test_final_hold_constants);
  RUN_TEST(test_final_window_from_endts_boundaries);
  RUN_TEST(test_final_window_fallback_without_endts_or_clock);
  RUN_TEST(test_final_win_replay_id_and_live_board);
  RUN_TEST(test_parse_end_ts);
  RUN_TEST(test_phase_hold_from_endts_loss_and_win);
  RUN_TEST(test_idle_after_hold_final_card_until_0600);
  RUN_TEST(test_director_live_preempts_hold_then_resumes);
  RUN_TEST(test_live_final_with_endts_takes_peek_slot_not_hold);
  RUN_TEST(test_queue_win_replay_recorded_while_live);
  RUN_TEST(test_phase_live_early_skips_stale);
  RUN_TEST(test_director_first_tick_on_first_board);
  RUN_TEST(test_unfeatured_hold_then_restart_at_featured);
  RUN_TEST(test_wifi_watch_up_is_none);
  RUN_TEST(test_wifi_watch_retry_cadence_and_restart);
  RUN_TEST(test_wifi_watch_up_resets_timers);
  RUN_TEST(test_wifi_watch_not_allowed_never_retries);
  RUN_TEST(test_wifi_watch_millis_wrap);
  RUN_TEST(test_parse_next_abbr_bg);
  RUN_TEST(test_next_card_uses_next_opponent);
  RUN_TEST(test_next_card_same_opponent_keeps_scoreboard_color);
  RUN_TEST(test_next_card_falls_back_to_opp_without_next_abbr);
  RUN_TEST(test_next_header_centered_vs);
  RUN_TEST(test_panel_reinit_interval);
  RUN_TEST(test_panel_reinit_defers_during_animation);
  RUN_TEST(test_panel_reinit_never_during_ota);
  RUN_TEST(test_panel_reinit_millis_wrap);
  RUN_TEST(test_panel_health_restart);
  runRingLogTests();
  runWebCmdTests();
  runAhlPpTests();
  runLocaltimeTests();
  runSettingsTests();
  runSettingsApiTests();
  runCatalogTests();
  runBrightnessHoldTests();
  runTeamTests();
  runTeamSettingsTests();
  runUpgradeTests();
  runLongUptimeTests();
  runWeatherTests();
  runSkyTests();
  runAlertTests();
  runSoundTests();
  return UNITY_END();
}
