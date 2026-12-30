// Host tests: "Use this now" (BrightnessHold) and what is in use and why (brightnessNow), model/brightness.*.
// Registered from test_main.cpp. Every test puts the zone back to Eastern.
#include <unity.h>

#include "model/brightness.h"
#include "model/localtime.h"
#include "model/settings.h"

namespace {

int64_t at(int y, int mo, int d, int h, int mi = 0, int s = 0) { return localToEpoch(y, mo, d, h, mi, s); }
int64_t dec(int d, int h, int mi = 0, int s = 0) { return at(2026, 12, d, h, mi, s); }

// Schedule and hold on the same (real) clock, as on the board outside the scripted evening and mocks.
BrightnessNow use(const Settings &s, const BrightnessHold &h, int64_t t, bool live = false) {
  return brightnessNow(s, t, live, &h, t);
}

void assertUse(const BrightnessNow &u, bool night, BrightnessWhy why, int64_t until, const char *what) {
  TEST_ASSERT_EQUAL_MESSAGE(night, u.night, what);
  TEST_ASSERT_EQUAL_MESSAGE((int)why, (int)u.why, what);
  TEST_ASSERT_EQUAL_INT64_MESSAGE(until, u.until, what);
}

// A hold set at `set` lasts up to the second before `end` and is gone at `end`.
void assertHeld(const Settings &s, HoldMode mode, int64_t set, int64_t end, const char *what) {
  BrightnessHold h;
  TEST_ASSERT_TRUE_MESSAGE(h.start(mode, set), what);
  TEST_ASSERT_EQUAL_MESSAGE((int)mode, (int)h.mode(s, set), what);
  TEST_ASSERT_EQUAL_INT64_MESSAGE(end, h.until(s, set), what);
  TEST_ASSERT_EQUAL_MESSAGE((int)mode, (int)h.mode(s, end - 1), what);
  TEST_ASSERT_EQUAL_MESSAGE((int)HoldMode::None, (int)h.mode(s, end), what);
  TEST_ASSERT_EQUAL_INT64_MESSAGE(0, h.until(s, end), what);
}

}  // namespace

static void test_hold_night_lasts_to_the_morning_through_a_game() {
  setBoardZone(0);
  const Settings s;
  BrightnessHold h;
  TEST_ASSERT_TRUE(h.start(HoldMode::Night, dec(6, 21, 36)));
  const int64_t end = dec(7, 7);
  for (const int64_t t : {dec(6, 21, 36), dec(6, 22, 0), dec(6, 22, 30), dec(7, 0, 30), dec(7, 6, 59, 59)})
    for (const bool live : {false, true}) assertUse(use(s, h, t, live), true, BrightnessWhy::Hold, end, "held");
  TEST_ASSERT_EQUAL_UINT8(33, use(s, h, dec(6, 23, 0), true).pct);
  assertUse(use(s, h, end), false, BrightnessWhy::Schedule, 0, "07:00");
  TEST_ASSERT_EQUAL_UINT8(90, use(s, h, end).pct);
  // It does not come back that evening.
  assertUse(use(s, h, dec(7, 22, 30)), true, BrightnessWhy::Schedule, 0, "next night");
}

static void test_hold_day_lasts_to_the_next_night_start() {
  setBoardZone(0);
  const Settings s;
  assertHeld(s, HoldMode::Day, dec(6, 23, 0), dec(7, 22, 0), "23:00");
  assertHeld(s, HoldMode::Day, dec(7, 3, 0), dec(7, 22, 0), "03:00");
  assertHeld(s, HoldMode::Day, dec(7, 12, 0), dec(7, 22, 0), "noon");
  BrightnessHold h;
  h.start(HoldMode::Day, dec(6, 23, 0));
  assertUse(use(s, h, dec(7, 3, 0)), false, BrightnessWhy::Hold, dec(7, 22, 0), "in the night");
}

static void test_hold_set_on_a_boundary_minute() {
  setBoardZone(0);
  const Settings s;
  assertHeld(s, HoldMode::Night, dec(7, 6, 59, 59), dec(7, 7), "a second before day");
  assertHeld(s, HoldMode::Night, dec(7, 7), dec(8, 7), "at day start");
  assertHeld(s, HoldMode::Night, dec(7, 7, 0, 30), dec(8, 7), "in the day start minute");
  assertHeld(s, HoldMode::Day, dec(7, 21, 59, 59), dec(7, 22), "a second before night");
  assertHeld(s, HoldMode::Day, dec(7, 22), dec(8, 22), "at night start");
  assertHeld(s, HoldMode::Night, dec(7, 22), dec(8, 7), "night at night start");
}

static void test_hold_follows_a_changed_start_time() {
  setBoardZone(0);
  Settings s;
  BrightnessHold h;
  h.start(HoldMode::Night, dec(6, 21, 36));
  s.dayStartMin = 5 * 60;
  TEST_ASSERT_EQUAL_INT64(dec(7, 5), h.until(s, dec(6, 21, 40)));
  s.dayStartMin = 9 * 60 + 15;
  TEST_ASSERT_EQUAL_INT64(dec(7, 9, 15), h.until(s, dec(6, 21, 40)));
  s.dayStartMin = 22 * 60 + 30;
  TEST_ASSERT_EQUAL_INT64(dec(6, 22, 30), h.until(s, dec(6, 21, 40)));
  // Moved to a time that has passed since the hold was set: it is over, and stays over.
  TEST_ASSERT_EQUAL((int)HoldMode::None, (int)h.mode(s, dec(6, 23, 0)));
  s.dayStartMin = 7 * 60;
  TEST_ASSERT_EQUAL((int)HoldMode::None, (int)h.mode(s, dec(6, 23, 0)));

  h.start(HoldMode::Day, dec(8, 12, 0));
  s.nightStartMin = 23 * 60;
  TEST_ASSERT_EQUAL_INT64(dec(8, 23), h.until(s, dec(8, 12, 0)));
  s.dayStartMin = 6 * 60;   // the other start time does not move a day hold
  TEST_ASSERT_EQUAL_INT64(dec(8, 23), h.until(s, dec(8, 12, 0)));
}

static void test_hold_follows_a_changed_zone() {
  setBoardZone(0);
  const Settings s;
  BrightnessHold h;
  h.start(HoldMode::Night, dec(6, 21, 36));
  TEST_ASSERT_EQUAL_INT64(dec(7, 7), h.until(s, dec(6, 21, 40)));
  const int64_t eastern = dec(7, 7);
  setBoardZone(zoneIndex("America/Los_Angeles"));
  TEST_ASSERT_EQUAL_INT64(eastern + 3 * 3600, h.until(s, dec(6, 18, 40)));
  setBoardZone(0);
  TEST_ASSERT_EQUAL_INT64(eastern, h.until(s, dec(6, 21, 40)));
}

static void test_hold_across_spring_forward() {
  setBoardZone(0);
  Settings s;
  const int64_t set = at(2027, 3, 13, 21, 36), end = 1805022000;   // 2027-03-14 11:00Z = 07:00 EDT
  TEST_ASSERT_EQUAL_INT64(8 * 3600 + 24 * 60, end - set);
  assertHeld(s, HoldMode::Night, set, end, "night over the jump");
  assertHeld(s, HoldMode::Day, at(2027, 3, 13, 23, 0), at(2027, 3, 14, 22, 0), "day over the jump");
  TEST_ASSERT_EQUAL_INT64(22 * 3600, at(2027, 3, 14, 22, 0) - at(2027, 3, 13, 23, 0));
  // 02:30 does not happen that night: the hold ends when the schedule turns, at the jump (07:00Z).
  s.dayStartMin = 2 * 60 + 30;
  const int64_t jump = 1805007600;
  TEST_ASSERT_EQUAL_UINT8(pctToLevel(s.nightPct), brightnessForEpoch(s, jump - 1, false));
  TEST_ASSERT_EQUAL_UINT8(pctToLevel(s.dayPct), brightnessForEpoch(s, jump, false));
  assertHeld(s, HoldMode::Night, at(2027, 3, 14, 1, 0), jump, "skipped time");
}

static void test_hold_across_fall_back() {
  setBoardZone(0);
  Settings s;
  const int64_t set = at(2026, 10, 31, 21, 36), end = 1793534400;   // 2026-11-01 12:00Z = 07:00 EST
  TEST_ASSERT_EQUAL_INT64(10 * 3600 + 24 * 60, end - set);
  assertHeld(s, HoldMode::Night, set, end, "night over the change");
  assertHeld(s, HoldMode::Day, at(2026, 10, 31, 23, 0), at(2026, 11, 1, 22, 0), "day over the change");
  // 01:30 happens twice: 05:30Z and 06:30Z. The hold ends at the first one still ahead of it.
  s.dayStartMin = 90;
  const int64_t first = 1793511000, second = first + 3600;
  assertHeld(s, HoldMode::Night, first - 1800, first, "before the first 01:30");
  assertHeld(s, HoldMode::Night, first + 900, second, "between the two");
}

static void test_hold_in_arizona() {
  setBoardZone(zoneIndex("America/Phoenix"));
  const Settings s;
  const int64_t set = at(2027, 3, 13, 21, 36), end = 1805032800;   // 2027-03-14 14:00Z = 07:00 MST
  TEST_ASSERT_EQUAL_INT64(9 * 3600 + 24 * 60, end - set);
  assertHeld(s, HoldMode::Night, set, end, "no daylight time");
  setBoardZone(0);
}

static void test_hold_with_equal_start_times() {
  setBoardZone(0);
  Settings s;
  s.dayStartMin = s.nightStartMin = 8 * 60;
  assertHeld(s, HoldMode::Night, dec(6, 9, 0), dec(7, 8), "night");
  assertHeld(s, HoldMode::Day, dec(6, 9, 0), dec(7, 8), "day");
  BrightnessHold h;
  h.start(HoldMode::Night, dec(6, 9, 0));
  assertUse(use(s, h, dec(6, 23, 0)), true, BrightnessWhy::Hold, dec(7, 8), "held");
  assertUse(use(s, h, dec(7, 8, 0)), false, BrightnessWhy::Schedule, 0, "day always");
}

static void test_hold_needs_the_clock() {
  setBoardZone(0);
  const Settings s;
  BrightnessHold h;
  TEST_ASSERT_FALSE(h.start(HoldMode::Night, 0));
  TEST_ASSERT_EQUAL((int)HoldMode::None, (int)h.mode(s, dec(6, 12, 0)));
  h.start(HoldMode::Night, dec(6, 12, 0));
  TEST_ASSERT_FALSE(h.start(HoldMode::Day, 0));   // refused: the hold in place stays
  TEST_ASSERT_EQUAL((int)HoldMode::Night, (int)h.mode(s, dec(6, 12, 1)));
  TEST_ASSERT_EQUAL((int)HoldMode::None, (int)h.mode(s, 0));   // unknown now: not used, not dropped
  TEST_ASSERT_EQUAL((int)HoldMode::Night, (int)h.mode(s, dec(6, 12, 1)));
  TEST_ASSERT_TRUE(h.start(HoldMode::None, 0));   // going back to the schedule needs no clock
  TEST_ASSERT_EQUAL((int)HoldMode::None, (int)h.mode(s, dec(6, 12, 1)));
}

static void test_hold_cancel_and_replace() {
  setBoardZone(0);
  const Settings s;
  BrightnessHold h;
  h.start(HoldMode::Night, dec(6, 12, 0));
  h.cancel();
  assertUse(use(s, h, dec(6, 12, 1)), false, BrightnessWhy::Schedule, 0, "cancelled");
  h.start(HoldMode::Night, dec(6, 12, 0));
  h.start(HoldMode::Day, dec(6, 12, 5));
  assertUse(use(s, h, dec(6, 12, 6)), false, BrightnessWhy::Hold, dec(6, 22), "replaced");
}

// The slider preview comes first in main.cpp; the hold is still there when it is over.
static void test_hold_survives_a_preview() {
  setBoardZone(0);
  const Settings s;
  BrightnessHold h;
  BrightnessPreview p;
  uint8_t level = 0;
  h.start(HoldMode::Night, dec(6, 21, 36));
  p.set(70, 1000);
  TEST_ASSERT_TRUE(p.active(2000, level));
  TEST_ASSERT_EQUAL_UINT8(63, level);
  TEST_ASSERT_FALSE(p.active(6000, level));
  const BrightnessNow u = use(s, h, dec(6, 21, 37));
  assertUse(u, true, BrightnessWhy::Hold, dec(7, 7), "after the preview");
  TEST_ASSERT_EQUAL_UINT8(30, pctToLevel(u.pct));
}

static void test_hold_uses_the_saved_percentage_of_the_moment() {
  setBoardZone(0);
  Settings s;
  BrightnessHold h;
  h.start(HoldMode::Night, dec(6, 21, 36));
  TEST_ASSERT_EQUAL_UINT8(33, use(s, h, dec(6, 21, 37)).pct);
  s.nightPct = 14;
  TEST_ASSERT_EQUAL_UINT8(14, use(s, h, dec(6, 21, 38)).pct);
  s.dayPct = 55;
  h.start(HoldMode::Day, dec(6, 21, 39));
  TEST_ASSERT_EQUAL_UINT8(55, use(s, h, dec(6, 21, 40)).pct);
}

static void test_every_why() {
  setBoardZone(0);
  Settings s;
  BrightnessHold h;
  assertUse(use(s, h, dec(6, 12, 0)), false, BrightnessWhy::Schedule, 0, "day");
  assertUse(use(s, h, dec(6, 12, 0), true), false, BrightnessWhy::Schedule, 0, "day with a game: the schedule");
  assertUse(use(s, h, dec(6, 23, 0)), true, BrightnessWhy::Schedule, 0, "night");
  assertUse(use(s, h, dec(6, 23, 0), true), false, BrightnessWhy::Game, 0, "kept bright by a game");
  TEST_ASSERT_EQUAL_UINT8(90, use(s, h, dec(6, 23, 0), true).pct);
  s.stayBright = false;
  assertUse(use(s, h, dec(6, 23, 0), true), true, BrightnessWhy::Schedule, 0, "stay bright off");
  s.stayBright = true;
  assertUse(use(s, h, 0, true), false, BrightnessWhy::Schedule, 0, "no clock");
  h.start(HoldMode::Night, dec(6, 12, 0));
  assertUse(use(s, h, dec(6, 12, 1)), true, BrightnessWhy::Hold, dec(7, 7), "hold");
  // Safe mode passes no hold.
  assertUse(brightnessNow(s, dec(6, 12, 1), false, nullptr, dec(6, 12, 1)), false, BrightnessWhy::Schedule, 0, "safe mode");
  TEST_ASSERT_EQUAL_STRING("schedule", brightnessWhyName(BrightnessWhy::Schedule));
  TEST_ASSERT_EQUAL_STRING("game", brightnessWhyName(BrightnessWhy::Game));
  TEST_ASSERT_EQUAL_STRING("hold", brightnessWhyName(BrightnessWhy::Hold));
  TEST_ASSERT_EQUAL_STRING("manual", brightnessWhyName(BrightnessWhy::Manual));
}

// What is in use gives the same panel level as the schedule rule, minute by minute.
static void test_in_use_matches_the_schedule_without_a_hold() {
  setBoardZone(0);
  Settings s;
  for (const bool stay : {true, false}) {
    s.stayBright = stay;
    for (int m = 0; m < 1440; m++)
      for (const bool live : {false, true}) {
        const int64_t t = dec(6, m / 60, m % 60);
        const BrightnessNow u = brightnessNow(s, t, live, nullptr, t);
        TEST_ASSERT_EQUAL_UINT8(brightnessForEpoch(s, t, live), pctToLevel(u.pct));
      }
  }
}

// The scripted evening and mocks run the schedule on their own time; the hold stays on the real clock.
static void test_hold_ignores_scene_time() {
  setBoardZone(0);
  const Settings s;
  const int64_t real = dec(6, 12, 0);
  BrightnessHold h;
  h.start(HoldMode::Night, real);
  for (const int64_t scene : {at(2026, 12, 12, 14, 0), at(2027, 6, 1, 23, 0), at(2020, 1, 1, 7, 0), (int64_t)0}) {
    assertUse(brightnessNow(s, scene, false, &h, real + 60), true, BrightnessWhy::Hold, dec(7, 7), "scene time");
    assertUse(brightnessNow(s, scene, true, &h, real + 60), true, BrightnessWhy::Hold, dec(7, 7), "scene game");
  }
  // Ended by the real clock: the scene's schedule takes over.
  assertUse(brightnessNow(s, dec(6, 23, 0), false, &h, dec(7, 7)), true, BrightnessWhy::Schedule, 0, "after");
}

// A tapped "Use this now" shows its level at once, not when the other slider's 5 s preview is over.
static void test_preview_cancel() {
  BrightnessPreview p;
  uint8_t level = 77;
  p.set(90, 1000);
  TEST_ASSERT_TRUE(p.active(1100, level));
  p.cancel();
  level = 77;
  TEST_ASSERT_FALSE(p.active(1200, level));
  TEST_ASSERT_EQUAL_UINT8(77, level);
  p.set(40, 1300);
  TEST_ASSERT_TRUE(p.active(1400, level));
}

void runBrightnessHoldTests() {
  RUN_TEST(test_hold_night_lasts_to_the_morning_through_a_game);
  RUN_TEST(test_hold_day_lasts_to_the_next_night_start);
  RUN_TEST(test_hold_set_on_a_boundary_minute);
  RUN_TEST(test_hold_follows_a_changed_start_time);
  RUN_TEST(test_hold_follows_a_changed_zone);
  RUN_TEST(test_hold_across_spring_forward);
  RUN_TEST(test_hold_across_fall_back);
  RUN_TEST(test_hold_in_arizona);
  RUN_TEST(test_hold_with_equal_start_times);
  RUN_TEST(test_hold_needs_the_clock);
  RUN_TEST(test_hold_cancel_and_replace);
  RUN_TEST(test_hold_survives_a_preview);
  RUN_TEST(test_preview_cancel);
  RUN_TEST(test_hold_uses_the_saved_percentage_of_the_moment);
  RUN_TEST(test_every_why);
  RUN_TEST(test_in_use_matches_the_schedule_without_a_hold);
  RUN_TEST(test_hold_ignores_scene_time);
}
