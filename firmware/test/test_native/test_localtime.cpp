// Host tests: the selectable US time zone (model/localtime.*), localizeBoard, and the rules that follow the zone
// (registered from test_main.cpp). Every test puts the zone back to Eastern.
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include "../gen/board_cases.h"
#include "../gen/relay_cases.h"
#include "config.h"
#include "model/board_merge.h"
#include "model/evening.h"
#include "model/localtime.h"
#include "model/ota_policy.h"
#include "model/phase.h"
#include "render/screens.h"
#include "test_boards.h"

namespace {

// Sets a zone for one test; Eastern again when it goes out of scope. (A failing Unity assert skips destructors, so
// each test also starts by naming the zone it needs.)
struct Zone {
  explicit Zone(const char *id) { setBoardZone(zoneIndex(id)); }
  ~Zone() { setBoardZone(0); }
};

const char *const EASTERN = "America/New_York";
const char *const PACIFIC = "America/Los_Angeles";

void assertLocal(int64_t epoch, int y, int mo, int d, int h, int mi, int s, bool dst, const char *what) {
  const LocalTime t = toLocal(epoch);
  char want[64], got[64];
  snprintf(want, sizeof want, "%04d-%02d-%02d %02d:%02d:%02d dst=%d", y, mo, d, h, mi, s, (int)dst);
  snprintf(got, sizeof got, "%04d-%02d-%02d %02d:%02d:%02d dst=%d", t.year, t.month, t.day, t.hour, t.minute, t.second,
           (int)t.dst);
  TEST_ASSERT_EQUAL_STRING_MESSAGE(want, got, what);
}

int64_t local(int y, int mo, int d, int h, int mi = 0, int s = 0) { return localToEpoch(y, mo, d, h, mi, s); }

constexpr int64_t JAN_15_NOON_UTC = 1768478400;   // 2026-01-15T12:00Z
constexpr int64_t JUL_15_NOON_UTC = 1784116800;   // 2026-07-15T12:00Z
constexpr int64_t DEC_7_0100_UTC = 1796605200;    // 2026-12-07T01:00Z

}  // namespace

static void test_zone_table() {
  static const char *ids[] = {"America/New_York",    "America/Chicago",   "America/Denver",  "America/Phoenix",
                              "America/Los_Angeles", "America/Anchorage", "Pacific/Honolulu"};
  size_t n = 0;
  const ZoneInfo *z = zones(n);
  TEST_ASSERT_EQUAL_UINT(7, n);
  for (size_t i = 0; i < n; i++) {
    TEST_ASSERT_EQUAL_STRING(ids[i], z[i].id);
    TEST_ASSERT_EQUAL(i, zoneIndex(ids[i]));
    TEST_ASSERT_TRUE(z[i].label[0] != 0 && z[i].posix[0] != 0);
  }
  TEST_ASSERT_EQUAL_STRING("EST5EDT,M3.2.0,M11.1.0", z[0].posix);
  TEST_ASSERT_EQUAL(-1, zoneIndex("Europe/London"));
  TEST_ASSERT_EQUAL(-1, zoneIndex("america/new_york"));
  TEST_ASSERT_EQUAL(-1, zoneIndex(""));
  TEST_ASSERT_EQUAL(-1, zoneIndex(nullptr));
}

static void test_zone_set_ignores_out_of_range() {
  Zone z(PACIFIC);
  setBoardZone(-1);
  TEST_ASSERT_EQUAL_STRING(PACIFIC, boardZone().id);
  setBoardZone(7);
  TEST_ASSERT_EQUAL_STRING(PACIFIC, boardZone().id);
  setBoardZone(256);   // must not wrap to 0 in the 8-bit index
  TEST_ASSERT_EQUAL_STRING(PACIFIC, boardZone().id);
  setBoardZone(0);
  TEST_ASSERT_EQUAL_STRING(EASTERN, boardZone().id);
}

static void test_zone_all_at_noon_utc() {
  static const struct { const char *id; int janHour, julHour; bool julDst; } rows[] = {
      {"America/New_York", 7, 8, true},     {"America/Chicago", 6, 7, true},   {"America/Denver", 5, 6, true},
      {"America/Phoenix", 5, 5, false},     {"America/Los_Angeles", 4, 5, true},
      {"America/Anchorage", 3, 4, true},    {"Pacific/Honolulu", 2, 2, false}};
  for (const auto &r : rows) {
    Zone z(r.id);
    assertLocal(JAN_15_NOON_UTC, 2026, 1, 15, r.janHour, 0, 0, false, r.id);
    assertLocal(JUL_15_NOON_UTC, 2026, 7, 15, r.julHour, 0, 0, r.julDst, r.id);
    TEST_ASSERT_EQUAL(4, toLocal(JAN_15_NOON_UTC).wday);   // a Thursday
    TEST_ASSERT_EQUAL(3, toLocal(JUL_15_NOON_UTC).wday);   // a Wednesday
  }
}

static void test_zone_dst_edges() {
  {
    Zone z(EASTERN);
    assertLocal(1772953199, 2026, 3, 8, 1, 59, 59, false, "Eastern, spring, before");
    assertLocal(1772953200, 2026, 3, 8, 3, 0, 0, true, "Eastern, spring, after");
    assertLocal(1793512799, 2026, 11, 1, 1, 59, 59, true, "Eastern, fall, before");
    assertLocal(1793512800, 2026, 11, 1, 1, 0, 0, false, "Eastern, fall, after");
  }
  {
    Zone z(PACIFIC);
    assertLocal(1772963999, 2026, 3, 8, 1, 59, 59, false, "Pacific, spring, before");
    assertLocal(1772964000, 2026, 3, 8, 3, 0, 0, true, "Pacific, spring, after");
    assertLocal(1793523599, 2026, 11, 1, 1, 59, 59, true, "Pacific, fall, before");
    assertLocal(1793523600, 2026, 11, 1, 1, 0, 0, false, "Pacific, fall, after");
  }
}

static void test_zone_phoenix_honolulu_never_shift() {
  static const struct { const char *id; int64_t off; } rows[] = {{"America/Phoenix", -7 * 3600},
                                                                 {"Pacific/Honolulu", -10 * 3600}};
  for (const auto &r : rows) {
    Zone z(r.id);
    for (int64_t e = 1767225600; e < 1767225600 + 365 * 86400LL; e += 3600) {
      const LocalTime t = toLocal(e);
      const int64_t sod = ((e + r.off) % 86400 + 86400) % 86400;
      if (t.dst || t.hour != sod / 3600) TEST_FAIL_MESSAGE(r.id);
    }
  }
}

static void test_zone_round_trip_2026() {
  size_t n = 0;
  const ZoneInfo *zs = zones(n);
  for (size_t i = 0; i < n; i++) {
    Zone z(zs[i].id);
    int repeated = 0;
    for (int64_t e = 1767225600; e < 1767225600 + 365 * 86400LL; e += 3600) {
      const LocalTime t = toLocal(e);
      const int64_t back = localToEpoch(t.year, t.month, t.day, t.hour, t.minute, t.second);
      if (back == e) continue;
      // Only the second pass through 01:00-01:59 on the fall-back day may differ: it reads as the first pass.
      TEST_ASSERT_TRUE_MESSAGE(t.month == 11 && t.day == 1 && t.hour == 1 && !t.dst, zs[i].id);
      TEST_ASSERT_EQUAL_INT64(e - 3600, back);
      repeated++;
    }
    TEST_ASSERT_EQUAL_MESSAGE(zs[i].dst ? 1 : 0, repeated, zs[i].id);
  }
}

static void test_zone_format_day_time() {
  char d[12], t[10];
  {
    Zone z(EASTERN);
    formatDay(DEC_7_0100_UTC, d, sizeof d);
    formatTime12(DEC_7_0100_UTC, t, sizeof t);
    TEST_ASSERT_EQUAL_STRING("SUN 12/6", d);
    TEST_ASSERT_EQUAL_STRING("8:00 PM", t);
    formatTime12(local(2026, 12, 6, 0, 5), t, sizeof t);
    TEST_ASSERT_EQUAL_STRING("12:05 AM", t);
    formatTime12(local(2026, 12, 6, 12, 0), t, sizeof t);
    TEST_ASSERT_EQUAL_STRING("12:00 PM", t);
  }
  Zone z(PACIFIC);
  formatDay(DEC_7_0100_UTC, d, sizeof d);
  formatTime12(DEC_7_0100_UTC, t, sizeof t);
  TEST_ASSERT_EQUAL_STRING("SUN 12/6", d);
  TEST_ASSERT_EQUAL_STRING("5:00 PM", t);
}

// ------------------------------------------------------------------ localizeBoard
static BoardState boardWithNext(int64_t epoch, const char *day, const char *time) {
  BoardState b;
  BILLS(b).valid = SABRES(b).valid = AMERKS(b).valid = true;
  BILLS(b).nextKickoff = SABRES(b).nextStart = AMERKS(b).nextStart = epoch;
  SABRES(b).hasNext = AMERKS(b).hasNext = true;
  snprintf(BILLS(b).nextDay, sizeof BILLS(b).nextDay, "%s", day);
  snprintf(BILLS(b).nextTime, sizeof BILLS(b).nextTime, "%s", time);
  for (HockeyState *h : {&SABRES(b), &AMERKS(b)}) {
    snprintf(h->nextDay, sizeof h->nextDay, "%s", day);
    snprintf(h->nextTime, sizeof h->nextTime, "%s", time);
  }
  return b;
}

static void assertNext(const BoardState &b, const char *day, const char *time) {
  TEST_ASSERT_EQUAL_STRING(day, BILLS(b).nextDay);
  TEST_ASSERT_EQUAL_STRING(time, BILLS(b).nextTime);
  for (const HockeyState *h : {&SABRES(b), &AMERKS(b)}) {
    TEST_ASSERT_EQUAL_STRING(day, h->nextDay);
    TEST_ASSERT_EQUAL_STRING(time, h->nextTime);
  }
}

static void test_localize_board_rewrites_all_blocks() {
  Zone z(PACIFIC);
  BoardState b = boardWithNext(DEC_7_0100_UTC, "SUN 12/6", "8:00 PM");
  localizeBoard(b);
  assertNext(b, "SUN 12/6", "5:00 PM");
  localizeBoard(b);   // doing it twice changes nothing
  assertNext(b, "SUN 12/6", "5:00 PM");
  // The day moves too: 1:00 AM Eastern is the evening before in Pacific.
  b = boardWithNext(1796623200, "MON 12/7", "1:00 AM");
  localizeBoard(b);
  assertNext(b, "SUN 12/6", "10:00 PM");
}

static void test_localize_board_keeps_placeholders() {
  Zone z(PACIFIC);
  for (const char *time : {"TBD", "", "8:00", "20:00 PM", "8:60 PM", "0:30 AM", "8:00PM", "8:00 PMX", "NOON"}) {
    BoardState b = boardWithNext(DEC_7_0100_UTC, "SUN 12/6X", time);
    localizeBoard(b);
    assertNext(b, "SUN 12/6X", time);
  }
  BoardState b = boardWithNext(0, "SUN 12/6X", "8:00 PM");   // no start time known
  localizeBoard(b);
  assertNext(b, "SUN 12/6X", "8:00 PM");
}

// The relay's /v2 reply for a game whose time is not set (relay/test/v2.test.ts): the board must not make "12:00 AM" of it.
static void test_v2_next_time_tbd_is_shown_as_sent() {
  const char *json = "{\"v\":2,\"ts\":1799168400,\"poll\":900,\"teams\":[{\"id\":\"nfl.buf\",\"league\":\"nfl\",\"gid\":\"\",\"start\":0,"
                     "\"state\":\"none\",\"us\":{\"score\":0,\"to\":0,\"rec\":\"14-2\"},\"opp\":{\"abbr\":\"NYJ\",\"score\":0,\"to\":0},"
                     "\"next\":{\"gid\":\"espn:401873181\",\"start\":1799557200,\"home\":true,\"abbr\":\"NYJ\",\"bg\":\"969696\","
                     "\"opp\":\"VS JETS\",\"tv\":\"\",\"day\":\"SUN 1/10\",\"time\":\"TBD\"},\"poll\":3600}]}";
  for (const char *tz : {EASTERN, PACIFIC}) {
    Zone z(tz);
    BoardState b;
    TEST_ASSERT_TRUE(parseBoardV2(json, strlen(json), b));
    localizeBoard(b);
    TEST_ASSERT_EQUAL_STRING("SUN 1/10", BILLS(b).nextDay);
    TEST_ASSERT_EQUAL_STRING("TBD", BILLS(b).nextTime);
    TEST_ASSERT_EQUAL_INT64(1799557200, BILLS(b).nextKickoff);
  }
}

static void assertUnchanged(const BoardState &a, const BoardState &b, const char *name) {
  TEST_ASSERT_EQUAL_STRING_MESSAGE(BILLS(a).nextDay, BILLS(b).nextDay, name);
  TEST_ASSERT_EQUAL_STRING_MESSAGE(BILLS(a).nextTime, BILLS(b).nextTime, name);
  TEST_ASSERT_EQUAL_STRING_MESSAGE(SABRES(a).nextDay, SABRES(b).nextDay, name);
  TEST_ASSERT_EQUAL_STRING_MESSAGE(SABRES(a).nextTime, SABRES(b).nextTime, name);
  TEST_ASSERT_EQUAL_STRING_MESSAGE(AMERKS(a).nextDay, AMERKS(b).nextDay, name);
  TEST_ASSERT_EQUAL_STRING_MESSAGE(AMERKS(a).nextTime, AMERKS(b).nextTime, name);
}

// In Eastern the board's own text is exactly the relay's, on every fixture (and on the scripted evening).
static void test_localize_board_eastern_is_identity() {
  Zone z(EASTERN);
  int rewritten = 0;
  for (int i = 0; i < BOARD_CASE_COUNT; i++) {
    BoardState a;
    TEST_ASSERT_TRUE_MESSAGE(parseBoardAll(BOARD_CASES[i].json, strlen(BOARD_CASES[i].json), a), BOARD_CASES[i].name);
    BoardState b = a;
    localizeBoard(b);
    assertUnchanged(a, b, BOARD_CASES[i].name);
    rewritten += (BILLS(a).nextKickoff != 0) + SABRES(a).hasNext + AMERKS(a).hasNext;
  }
  for (int i = 0; i < RELAY_CASE_COUNT; i++) {
    BoardState a;
    if (!parseBills(RELAY_CASES[i].json, strlen(RELAY_CASES[i].json), BILLS(a))) continue;
    BoardState b = a;
    localizeBoard(b);
    assertUnchanged(a, b, RELAY_CASES[i].name);
    rewritten += BILLS(a).nextKickoff != 0;
  }
  for (int i = 0; i < eveningSceneCount(); i++) {
    static KeptBoard k;
    eveningBoard(i, k);
    BoardState b = k.b;
    localizeBoard(b);
    assertUnchanged(k.b, b, eveningScene(i).name);
  }
  TEST_ASSERT_TRUE(rewritten > 20);   // the fixtures really have games to rewrite
}

// ------------------------------------------------------------------ rules that follow the zone
static Phase sabresPhase(int64_t start, int64_t now) {
  static KeptBoard k;
  k = KeptBoard();
  SABRES(k.b).valid = true;
  SABRES(k.b).state = GameState::Pre;
  SABRES(k.b).detail = true;
  SABRES(k.b).hasNext = true;
  SABRES(k.b).nextStart = start;
  freshOf(k, Team::Sabres) = 1;
  PhaseTracker p;
  p.update(k, now, 1000);
  return p.view(Team::Sabres).phase;
}

static void test_zone_game_day_starts_0800_local() {
  Zone z(PACIFIC);
  const int64_t start = local(2026, 12, 6, 19, 0);   // 7 PM Pacific = 10 PM Eastern
  TEST_ASSERT_EQUAL(Phase::Next, sabresPhase(start, local(2026, 12, 6, 7, 59, 59)));
  TEST_ASSERT_EQUAL(Phase::Today, sabresPhase(start, local(2026, 12, 6, 8, 0, 0)));
  // 10 PM Pacific is already tomorrow in Eastern: the date is the board's own
  const int64_t late = local(2026, 12, 6, 22, 0);
  TEST_ASSERT_EQUAL(Phase::Today, sabresPhase(late, local(2026, 12, 6, 8, 0, 0)));

  BillsState s;
  s.valid = true;
  s.state = GameState::Pre;
  s.nextKickoff = start;
  SelectInput in;
  in.now = local(2026, 12, 6, 7, 59, 59);
  TEST_ASSERT_NOT_EQUAL(ScreenKind::GameDay, chooseScreen(s, in));
  in.now = local(2026, 12, 6, 8, 0, 0);
  TEST_ASSERT_EQUAL(ScreenKind::GameDay, chooseScreen(s, in));
}

// Review focus 3: one board, one instant, the zone changed under it: day, time and GAME DAY agree at once.
static void test_zone_change_while_card_is_up() {
  Zone restore(EASTERN);
  const int64_t start = DEC_7_0100_UTC;                       // SUN 12/6 8:00 PM ET / 5:00 PM PT
  const int64_t now = local(2026, 12, 6, 9, 30);              // 9:30 AM Eastern = 6:30 AM Pacific
  BoardState relay = boardWithNext(start, "SUN 12/6", "8:00 PM");
  BoardState b = relay;
  localizeBoard(b);
  assertNext(b, "SUN 12/6", "8:00 PM");
  TEST_ASSERT_EQUAL(Phase::Today, sabresPhase(start, now));
  setBoardZone(zoneIndex(PACIFIC));
  b = relay;   // the loop takes a new copy of the relay's board every pass
  localizeBoard(b);
  assertNext(b, "SUN 12/6", "5:00 PM");
  TEST_ASSERT_EQUAL(Phase::Next, sabresPhase(start, now));     // not 08:00 there yet
}

static void test_zone_final_clears_0600_local() {
  Zone z(PACIFIC);
  const int64_t ended = local(2026, 12, 6, 22, 15);
  TEST_ASSERT_TRUE(finalShownAt(ended, local(2026, 12, 7, 5, 59, 59)));
  TEST_ASSERT_FALSE(finalShownAt(ended, local(2026, 12, 7, 6, 0, 0)));
}

static void test_zone_ota_window_0300_local() {
  Zone z(PACIFIC);
  TEST_ASSERT_FALSE(otaCheckDue(local(2026, 12, 4, 2, 59, 59), 0, 0));
  TEST_ASSERT_TRUE(otaCheckDue(local(2026, 12, 4, 3, 0, 0), 0, 0));
  TEST_ASSERT_FALSE(otaCheckDue(local(2026, 12, 4, 4, 30, 0), 0, 0));
  TEST_ASSERT_EQUAL(20261204, otaNightKey(local(2026, 12, 4, 23, 30)));   // already the 5th in Eastern
}

// 21:30 rule (SPEC 8.7): 7 PM Pacific is 10 PM Eastern, but not a late start on a Pacific board.
static void test_zone_late_start_rule_local() {
  Zone z(PACIFIC);
  static KeptBoard k;
  for (const bool late : {false, true}) {
    k = KeptBoard();
    SABRES(k.b).valid = true;
    SABRES(k.b).state = GameState::Pre;
    SABRES(k.b).detail = true;
    SABRES(k.b).hasNext = true;
    const int64_t start = late ? local(2026, 12, 6, 21, 30) : local(2026, 12, 6, 19, 0);
    SABRES(k.b).nextStart = start;
    PhaseTracker p;
    freshOf(k, Team::Sabres) = 1;
    p.update(k, start - 60, 1000);
    SABRES(k.b).state = GameState::In;
    p.update(k, start + 60, 2000);
    TEST_ASSERT_EQUAL(!late, p.liveEarly(start + 60));
  }
}

void runLocaltimeTests() {
  RUN_TEST(test_zone_table);
  RUN_TEST(test_zone_set_ignores_out_of_range);
  RUN_TEST(test_zone_all_at_noon_utc);
  RUN_TEST(test_zone_dst_edges);
  RUN_TEST(test_zone_phoenix_honolulu_never_shift);
  RUN_TEST(test_zone_round_trip_2026);
  RUN_TEST(test_zone_format_day_time);
  RUN_TEST(test_localize_board_rewrites_all_blocks);
  RUN_TEST(test_localize_board_keeps_placeholders);
  RUN_TEST(test_v2_next_time_tbd_is_shown_as_sent);
  RUN_TEST(test_localize_board_eastern_is_identity);
  RUN_TEST(test_zone_game_day_starts_0800_local);
  RUN_TEST(test_zone_change_while_card_is_up);
  RUN_TEST(test_zone_final_clears_0600_local);
  RUN_TEST(test_zone_ota_window_0300_local);
  RUN_TEST(test_zone_late_start_rule_local);
  setBoardZone(0);   // whatever failed above, the other suites run in Eastern
}
