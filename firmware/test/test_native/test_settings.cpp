// Host tests: the settings document (model/settings.*) and the brightness schedule built on it (model/brightness.*).
// Registered from test_main.cpp.
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <string>

#include "config.h"
#include "model/brightness.h"
#include "model/localtime.h"
#include "model/settings.h"

static const char DEFAULT_DOC[] =
    "{\"v\":1,\"brightness\":{\"day\":90,\"night\":33,\"dayStart\":\"07:00\",\"nightStart\":\"22:00\",\"stayBright\":true},"
    "\"clock\":{\"tz\":\"America/New_York\"},\"system\":{\"name\":\"sports-board\"},\"page\":{\"theme\":\"black-orange\"},"
    "\"weather\":{\"show\":true},\"sky\":{\"show\":true},\"alerts\":{\"show\":true},"
    "\"sound\":{\"on\":false,\"vol\":40,\"quietStart\":\"22:00\",\"quietEnd\":\"08:00\",\"own\":true},\"place\":{\"zip\":\"\",\"name\":\"\",\"lat\":0,\"lon\":0},"
    "\"teams\":{\"list\":[]}}";

static bool load(SettingsDoc &d, const char *j) { return d.load(j, strlen(j)); }
static bool patch(SettingsDoc &d, const char *j, SettingsError &e) { return d.patch(j, strlen(j), e); }
static std::string text(const SettingsDoc &d) {
  static char buf[SETTINGS_JSON_MAX + 1];
  const size_t n = d.toJson(buf, sizeof buf);
  return std::string(buf, n);
}

static void assertDefaults(const Settings &s, const char *what) {
  TEST_ASSERT_EQUAL_UINT8_MESSAGE(90, s.dayPct, what);
  TEST_ASSERT_EQUAL_UINT8_MESSAGE(33, s.nightPct, what);
  TEST_ASSERT_EQUAL_UINT16_MESSAGE(420, s.dayStartMin, what);
  TEST_ASSERT_EQUAL_UINT16_MESSAGE(1320, s.nightStartMin, what);
  TEST_ASSERT_TRUE_MESSAGE(s.stayBright, what);
  TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, s.zone, what);
  TEST_ASSERT_EQUAL_STRING_MESSAGE("sports-board", s.name, what);
  TEST_ASSERT_EQUAL_STRING_MESSAGE("black-orange", s.theme, what);
}

static LocalTime at(int minute) {
  LocalTime t = {2026, 12, 6, minute / 60, minute % 60, 0, 0, false};
  return t;
}

// ------------------------------------------------------------------ brightness
static void test_pct_to_level() {
  TEST_ASSERT_EQUAL_UINT8(81, pctToLevel(90));
  TEST_ASSERT_EQUAL_UINT8(30, pctToLevel(33));
  TEST_ASSERT_EQUAL_UINT8(90, pctToLevel(100));
  TEST_ASSERT_EQUAL_UINT8(9, pctToLevel(10));
  TEST_ASSERT_EQUAL_UINT8(9, pctToLevel(0));
  TEST_ASSERT_EQUAL_UINT8(9, pctToLevel(-50));
  TEST_ASSERT_EQUAL_UINT8(90, pctToLevel(200));
  for (int p = 0; p <= 255; p++) TEST_ASSERT_TRUE(pctToLevel(p) <= BRIGHTNESS_CAP);
}

// The rule before the settings existed: night 22:00-07:00 at 30, day 81, a live game that started early keeps day.
static void test_schedule_defaults_equal_old_rule() {
  const Settings s;
  for (int m = 0; m < 1440; m++)
    for (const bool live : {false, true}) {
      const bool night = m >= 22 * 60 || m < 7 * 60;
      const uint8_t want = live || !night ? 81 : 30;
      if (brightnessFor(s, at(m), live) != want) {
        char msg[60];
        snprintf(msg, sizeof msg, "%02d:%02d live=%d", m / 60, m % 60, (int)live);
        TEST_FAIL_MESSAGE(msg);
      }
    }
}

// Counts the day minutes and checks both edges, for a day that runs from ds up to ns (wrapping midnight).
static void assertSchedule(int ds, int ns, int dayMinutes) {
  Settings s;
  s.dayStartMin = (uint16_t)ds;
  s.nightStartMin = (uint16_t)ns;
  const uint8_t day = pctToLevel(s.dayPct), night = pctToLevel(s.nightPct);
  int n = 0;
  for (int m = 0; m < 1440; m++) {
    const uint8_t b = brightnessFor(s, at(m), false);
    TEST_ASSERT_TRUE(b == day || b == night);   // always one of the two
    n += b == day;
  }
  TEST_ASSERT_EQUAL(dayMinutes, n);
  TEST_ASSERT_EQUAL_UINT8(day, brightnessFor(s, at(ds), false));
  if (ds != ns) {
    TEST_ASSERT_EQUAL_UINT8(night, brightnessFor(s, at((ds + 1439) % 1440), false));
    TEST_ASSERT_EQUAL_UINT8(night, brightnessFor(s, at(ns), false));
    TEST_ASSERT_EQUAL_UINT8(day, brightnessFor(s, at((ns + 1439) % 1440), false));
  }
}

static void test_schedule_odd_times() {
  assertSchedule(7 * 60, 22 * 60, 15 * 60);
  assertSchedule(22 * 60, 7 * 60, 9 * 60);         // swapped: the day crosses midnight
  assertSchedule(12 * 60, 30, 12 * 60 + 30);       // night from 00:30
  assertSchedule(0, 1439, 1439);
  assertSchedule(1439, 0, 1);
  assertSchedule(8 * 60, 8 * 60, 1440);            // equal: day all the time
  assertSchedule(0, 0, 1440);
}

static void test_schedule_stay_bright() {
  Settings s;
  TEST_ASSERT_EQUAL_UINT8(81, brightnessFor(s, at(23 * 60), true));
  s.stayBright = false;
  TEST_ASSERT_EQUAL_UINT8(30, brightnessFor(s, at(23 * 60), true));   // the schedule always applies
  TEST_ASSERT_EQUAL_UINT8(81, brightnessFor(s, at(12 * 60), true));
}

static void test_schedule_night_may_be_brighter() {
  Settings s;
  s.dayPct = 20;
  s.nightPct = 100;
  TEST_ASSERT_EQUAL_UINT8(18, brightnessFor(s, at(12 * 60), false));
  TEST_ASSERT_EQUAL_UINT8(90, brightnessFor(s, at(23 * 60), false));
}

static void test_schedule_epoch() {
  setBoardZone(0);
  Settings s;
  s.dayPct = 50;
  TEST_ASSERT_EQUAL_UINT8(45, brightnessForEpoch(s, 0, false));   // no clock: day
  const int64_t ten = localToEpoch(2026, 12, 6, 22, 0, 0);
  TEST_ASSERT_EQUAL_UINT8(45, brightnessForEpoch(s, ten - 1, false));
  TEST_ASSERT_EQUAL_UINT8(30, brightnessForEpoch(s, ten, false));
  setBoardZone(zoneIndex("America/Los_Angeles"));                 // 19:00 there: still day
  TEST_ASSERT_EQUAL_UINT8(45, brightnessForEpoch(s, ten, false));
  setBoardZone(0);
}

// ------------------------------------------------------------------ document
static void test_settings_default_document() {
  SettingsDoc d;
  assertDefaults(d.get(), "new");
  TEST_ASSERT_EQUAL_STRING(DEFAULT_DOC, text(d).c_str());
  char tiny[20];
  TEST_ASSERT_EQUAL_UINT(0, d.toJson(tiny, sizeof tiny));
  char exact[sizeof DEFAULT_DOC];
  TEST_ASSERT_EQUAL_UINT(sizeof DEFAULT_DOC - 1, d.toJson(exact, sizeof exact));
  TEST_ASSERT_EQUAL_UINT(0, d.toJson(exact, sizeof exact - 1));   // no room for the terminator
}

static void test_settings_load_good() {
  SettingsDoc d;
  TEST_ASSERT_TRUE(load(d, "{\"v\":1,\"brightness\":{\"day\":60,\"night\":10,\"dayStart\":\"06:30\",\"nightStart\":\"23:59\","
                           "\"stayBright\":false},\"clock\":{\"tz\":\"Pacific/Honolulu\"},\"system\":{\"name\":\"den\"}}"));
  const Settings &s = d.get();
  TEST_ASSERT_EQUAL_UINT8(60, s.dayPct);
  TEST_ASSERT_EQUAL_UINT8(10, s.nightPct);
  TEST_ASSERT_EQUAL_UINT16(390, s.dayStartMin);
  TEST_ASSERT_EQUAL_UINT16(1439, s.nightStartMin);
  TEST_ASSERT_FALSE(s.stayBright);
  TEST_ASSERT_EQUAL_UINT8(zoneIndex("Pacific/Honolulu"), s.zone);
  TEST_ASSERT_EQUAL_STRING("den", s.name);
  d.reset();
  assertDefaults(d.get(), "reset");
  TEST_ASSERT_EQUAL_STRING(DEFAULT_DOC, text(d).c_str());
}

static void test_settings_load_bad_document() {
  for (const char *j : {"", "[]", "5", "null", "\"x\"", "garbage", "{\"brightness\":{\"day\":60", "{\"v\":1,"}) {
    SettingsDoc d;
    SettingsError e;
    TEST_ASSERT_TRUE(patch(d, "{\"brightness\":{\"day\":50}}", e));   // something to forget
    TEST_ASSERT_FALSE_MESSAGE(load(d, j), j);
    assertDefaults(d.get(), j);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(DEFAULT_DOC, text(d).c_str(), j);
  }
  SettingsDoc d;
  TEST_ASSERT_FALSE(d.load(nullptr, 0));
  assertDefaults(d.get(), "null");
}

// One bad key falls back to its own default; the good ones beside it stay.
static void test_settings_load_bad_values() {
  static const char *bad[] = {"\"day\":\"60\"", "\"day\":9",      "\"day\":101",  "\"day\":-1",        "\"day\":60.5",
                              "\"day\":true",   "\"day\":null",   "\"day\":1e99", "\"day\":4294967356", "\"day\":{}"};
  for (const char *b : bad) {
    char j[160];
    snprintf(j, sizeof j, "{\"v\":1,\"brightness\":{%s,\"night\":40}}", b);
    SettingsDoc d;
    TEST_ASSERT_TRUE_MESSAGE(load(d, j), j);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(90, d.get().dayPct, j);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(40, d.get().nightPct, j);
    TEST_ASSERT_TRUE_MESSAGE(text(d).find("\"day\":90") != std::string::npos, j);   // repaired in the document too
  }
  for (const char *t : {"7:00", "24:00", "07:60", "07:0", "07:000", "0700", "ab:cd", "", " 7:00", "07:00 ", "+7:00", "-1:00"}) {
    char j[160];
    snprintf(j, sizeof j, "{\"brightness\":{\"nightStart\":\"%s\",\"night\":40}}", t);
    SettingsDoc d;
    TEST_ASSERT_TRUE_MESSAGE(load(d, j), j);
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(1320, d.get().nightStartMin, j);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(40, d.get().nightPct, j);
  }
  // a whole section, or the version, of the wrong kind
  for (const char *j : {"{\"brightness\":5}", "{\"brightness\":[]}", "{\"brightness\":null,\"clock\":\"x\",\"system\":7}", "{}",
                        "{\"v\":\"one\"}", "{\"clock\":{\"tz\":\"Europe/London\"},\"system\":{\"name\":\"-x\"}}"}) {
    SettingsDoc d;
    TEST_ASSERT_TRUE_MESSAGE(load(d, j), j);
    assertDefaults(d.get(), j);
    SettingsDoc again;
    TEST_ASSERT_TRUE_MESSAGE(load(again, text(d).c_str()), j);
  }
}

static bool nameOk(const char *name) {
  SettingsDoc d;
  SettingsError e;
  char j[120];
  snprintf(j, sizeof j, "{\"system\":{\"name\":\"%s\"}}", name);
  return patch(d, j, e);
}

static void test_settings_name_rule() {
  for (const char *n : {"a", "7", "sports-board", "a-b", "a--b", "abcdefghijklmnopqrstuvwx"}) TEST_ASSERT_TRUE_MESSAGE(nameOk(n), n);
  for (const char *n : {"", "-", "-a", "a-", "a b", "a.b", "a_b", "caf\xC3\xA9", "abcdefghijklmnopqrstuvwxy", "a\\u0000b", "a\\n"})
    TEST_ASSERT_FALSE_MESSAGE(nameOk(n), n);
  SettingsDoc d;
  SettingsError e;
  TEST_ASSERT_TRUE(patch(d, "{\"system\":{\"name\":\"Den-Board\"}}", e));
  TEST_ASSERT_EQUAL_STRING("den-board", d.get().name);
  TEST_ASSERT_TRUE(text(d).find("\"name\":\"den-board\"") != std::string::npos);
}

static void test_settings_patch_leaves_others_alone() {
  SettingsDoc d;
  SettingsError e;
  TEST_ASSERT_TRUE(patch(d, "{\"brightness\":{\"night\":20}}", e));
  TEST_ASSERT_TRUE(patch(d, "{\"brightness\":{\"day\":70}}", e));
  TEST_ASSERT_TRUE(patch(d, "{\"clock\":{\"tz\":\"America/Chicago\"}}", e));
  TEST_ASSERT_EQUAL_UINT8(70, d.get().dayPct);
  TEST_ASSERT_EQUAL_UINT8(20, d.get().nightPct);
  TEST_ASSERT_EQUAL_UINT16(420, d.get().dayStartMin);
  TEST_ASSERT_EQUAL_UINT8(zoneIndex("America/Chicago"), d.get().zone);
  const std::string before = text(d);
  TEST_ASSERT_TRUE(patch(d, "{}", e));
  TEST_ASSERT_TRUE(patch(d, "{\"v\":99}", e));   // the version is the board's own
  TEST_ASSERT_EQUAL_STRING(before.c_str(), text(d).c_str());
}

static void assertRefused(const char *j, const char *key) {
  SettingsDoc d;
  SettingsError e;
  TEST_ASSERT_TRUE(patch(d, "{\"brightness\":{\"night\":20}}", e));
  const std::string before = text(d);
  TEST_ASSERT_FALSE_MESSAGE(patch(d, j, e), j);
  TEST_ASSERT_EQUAL_STRING_MESSAGE(key, e.key, j);
  TEST_ASSERT_TRUE_MESSAGE(e.msg[0] != 0, j);
  TEST_ASSERT_EQUAL_STRING_MESSAGE(before.c_str(), text(d).c_str(), j);
  TEST_ASSERT_EQUAL_UINT8(90, d.get().dayPct);
  TEST_ASSERT_EQUAL_UINT8(20, d.get().nightPct);
}

static void test_settings_patch_bad_changes_nothing() {
  assertRefused("{\"brightness\":{\"day\":50,\"night\":5}}", "brightness.night");
  assertRefused("{\"brightness\":{\"day\":500,\"night\":50}}", "brightness.day");
  assertRefused("{\"brightness\":{\"day\":50},\"clock\":{\"tz\":\"Mars\"}}", "clock.tz");
  assertRefused("{\"brightness\":{\"day\":50},\"system\":{\"name\":\"a b\"}}", "system.name");
  assertRefused("{\"brightness\":{\"dayStart\":\"25:00\"}}", "brightness.dayStart");
  assertRefused("{\"brightness\":{\"nightStart\":420}}", "brightness.nightStart");
  assertRefused("{\"brightness\":{\"stayBright\":1}}", "brightness.stayBright");
  assertRefused("{\"brightness\":{\"day\":null}}", "brightness.day");
  assertRefused("{\"brightness\":7}", "brightness");
  assertRefused("{\"system\":null}", "system");
  for (const char *j : {"", "[]", "7", "{\"brightness\":{\"day\":50}", "nope"}) assertRefused(j, "");
}

static void test_settings_theme() {
  SettingsDoc d;
  SettingsError e;
  TEST_ASSERT_TRUE(load(d, "{\"v\":1,\"brightness\":{\"day\":60}}"));   // saved before there were page colors
  TEST_ASSERT_EQUAL_STRING("black-orange", d.get().theme);
  TEST_ASSERT_TRUE(text(d).find("\"page\":{\"theme\":\"black-orange\"}") != std::string::npos);
  TEST_ASSERT_TRUE(patch(d, "{\"page\":{\"theme\":\"Red-White-Blue\"}}", e));
  TEST_ASSERT_EQUAL_STRING("red-white-blue", d.get().theme);
  TEST_ASSERT_TRUE(text(d).find("\"theme\":\"red-white-blue\"") != std::string::npos);
  TEST_ASSERT_EQUAL_UINT8(60, d.get().dayPct);
  d.reset();
  TEST_ASSERT_EQUAL_STRING("black-orange", d.get().theme);
  TEST_ASSERT_TRUE(text(d).find("\"theme\":\"black-orange\"") != std::string::npos);
  // colors a newer version saved stay
  TEST_ASSERT_TRUE(load(d, "{\"v\":1,\"page\":{\"theme\":\"neon-pink\"}}"));
  TEST_ASSERT_EQUAL_STRING("neon-pink", d.get().theme);
  TEST_ASSERT_TRUE(text(d).find("\"theme\":\"neon-pink\"") != std::string::npos);
  for (const char *v : {"\"\"", "\"abcdefghijklmnopqrstuvwxy\"", "\"red white\"", "7", "null", "\"-red\""}) {
    char j[120];
    snprintf(j, sizeof j, "{\"brightness\":{\"day\":50},\"page\":{\"theme\":%s}}", v);
    assertRefused(j, "page.theme");
    SettingsDoc n;
    TEST_ASSERT_FALSE(patch(n, j, e));
    TEST_ASSERT_EQUAL_STRING_MESSAGE("Pick page colors from the list.", e.msg, j);
  }
}

static void test_settings_unknown_keys_kept() {
  SettingsDoc d;
  SettingsError e;
  TEST_ASSERT_TRUE(load(d, "{\"v\":2,\"teams\":{\"list\":[{\"id\":\"nhl.chi\",\"on\":true}]},\"brightness\":{\"day\":60,\"curve\":3}}"));
  TEST_ASSERT_TRUE(patch(d, "{\"brightness\":{\"day\":70},\"lamp\":{\"zip\":\"10001\"}}", e));
  TEST_ASSERT_TRUE(patch(d, "{\"lamp\":{\"alerts\":true}}", e));
  const std::string t = text(d);
  for (const char *want : {"\"v\":2", "\"teams\":{\"list\":[{\"id\":\"nhl.chi\",\"on\":true}]}", "\"curve\":3", "\"day\":70",
                           "\"lamp\":{\"zip\":\"10001\",\"alerts\":true}"})
    TEST_ASSERT_TRUE_MESSAGE(t.find(want) != std::string::npos, want);
  SettingsDoc again;
  TEST_ASSERT_TRUE(load(again, t.c_str()));
  TEST_ASSERT_EQUAL_STRING(t.c_str(), text(again).c_str());
}

static void test_settings_size_limit() {
  SettingsDoc d;
  SettingsError e;
  const std::string base = text(d);
  const size_t extra = strlen(",\"x\":\"\"");
  const std::string fits = "{\"x\":\"" + std::string(SETTINGS_JSON_MAX - base.size() - extra, 'a') + "\"}";
  const std::string over = "{\"x\":\"" + std::string(SETTINGS_JSON_MAX - base.size() - extra + 1, 'a') + "\"}";
  TEST_ASSERT_FALSE(d.patch(over.data(), over.size(), e));
  TEST_ASSERT_EQUAL_STRING("", e.key);
  TEST_ASSERT_TRUE(e.msg[0] != 0);
  TEST_ASSERT_EQUAL_STRING(base.c_str(), text(d).c_str());
  TEST_ASSERT_TRUE(d.patch(fits.data(), fits.size(), e));
  TEST_ASSERT_EQUAL_UINT(SETTINGS_JSON_MAX, text(d).size());
  // A stored document that only fits without the keys this version adds: the known settings win, never an unreadable one.
  const std::string old = "{\"brightness\":{\"day\":60},\"x\":\"" + std::string(2900, 'a') + "\"}";
  SettingsDoc o;
  TEST_ASSERT_TRUE(o.load(old.data(), old.size()));
  TEST_ASSERT_EQUAL_UINT8(60, o.get().dayPct);
  TEST_ASSERT_TRUE(text(o).size() > 0);
}

// ------------------------------------------------------------------ saving (settingsSave)
namespace {
// A store that can fail to write, or read back something else.
struct FakeStore : SettingsStore {
  std::string kept;
  int writes = 0;
  bool failWrite = false;      // refuses and keeps what it had (NVS full)
  bool failRead = false;
  int garbleWrites = 0;        // this many writes store something else
  bool write(const char *json) override {
    writes++;
    if (failWrite) return false;
    kept = garbleWrites > 0 ? "{\"brightness\":" : json;
    if (garbleWrites > 0) garbleWrites--;
    return true;
  }
  bool read(char *out, size_t n) override {
    if (failRead || kept.empty() || kept.size() + 1 > n) return false;
    memcpy(out, kept.c_str(), kept.size() + 1);
    return true;
  }
};
SettingsDoc patched(const SettingsDoc &from, const char *j) {
  SettingsDoc d(from);
  SettingsError e;
  TEST_ASSERT_TRUE_MESSAGE(patch(d, j, e), j);
  return d;
}
}  // namespace

static void test_save_writes_then_swaps() {
  SettingsDoc run;
  FakeStore st;
  TEST_ASSERT_EQUAL(ApplyResult::Ok, settingsSave(run, patched(run, "{\"brightness\":{\"day\":50}}"), st));
  TEST_ASSERT_EQUAL(1, st.writes);
  TEST_ASSERT_EQUAL_UINT8(50, run.get().dayPct);
  TEST_ASSERT_EQUAL_STRING(text(run).c_str(), st.kept.c_str());
  TEST_ASSERT_EQUAL(ApplyResult::Ok, settingsSave(run, patched(run, "{\"brightness\":{\"day\":50}}"), st));
  TEST_ASSERT_EQUAL(1, st.writes);   // unchanged: no flash wear
}

static void test_save_write_failure_keeps_old() {
  SettingsDoc run;
  FakeStore st;
  TEST_ASSERT_EQUAL(ApplyResult::Ok, settingsSave(run, patched(run, "{\"brightness\":{\"day\":50}}"), st));
  const std::string old = st.kept;
  st.failWrite = true;
  TEST_ASSERT_EQUAL(ApplyResult::SaveFailed, settingsSave(run, patched(run, "{\"brightness\":{\"day\":60}}"), st));
  TEST_ASSERT_EQUAL_UINT8(50, run.get().dayPct);
  TEST_ASSERT_EQUAL_STRING(old.c_str(), text(run).c_str());
  TEST_ASSERT_EQUAL_STRING(old.c_str(), st.kept.c_str());
  st.failWrite = false;   // and it works again once the store does
  TEST_ASSERT_EQUAL(ApplyResult::Ok, settingsSave(run, patched(run, "{\"brightness\":{\"day\":60}}"), st));
  TEST_ASSERT_EQUAL_UINT8(60, run.get().dayPct);
}

static void test_save_read_back_mismatch_restores_old() {
  SettingsDoc run;
  FakeStore st;
  TEST_ASSERT_EQUAL(ApplyResult::Ok, settingsSave(run, patched(run, "{\"brightness\":{\"day\":50}}"), st));
  const std::string old = st.kept;
  st.garbleWrites = 1;
  TEST_ASSERT_EQUAL(ApplyResult::SaveFailed, settingsSave(run, patched(run, "{\"brightness\":{\"day\":60}}"), st));
  TEST_ASSERT_EQUAL_UINT8(50, run.get().dayPct);
  TEST_ASSERT_EQUAL_STRING(old.c_str(), st.kept.c_str());   // put back, so a restart comes up as it was
  st.failRead = true;
  TEST_ASSERT_EQUAL(ApplyResult::SaveFailed, settingsSave(run, patched(run, "{\"brightness\":{\"day\":60}}"), st));
  TEST_ASSERT_EQUAL_UINT8(50, run.get().dayPct);
  TEST_ASSERT_EQUAL_STRING(old.c_str(), st.kept.c_str());
}

// ------------------------------------------------------------------ brightness preview
static void test_preview_window() {
  BrightnessPreview p;
  uint8_t level = 77;
  TEST_ASSERT_FALSE(p.active(0, level));
  TEST_ASSERT_EQUAL_UINT8(77, level);   // untouched when there is no preview
  p.set(40, 1000);
  TEST_ASSERT_TRUE(p.active(1000, level));
  TEST_ASSERT_EQUAL_UINT8(36, level);
  TEST_ASSERT_TRUE(p.active(1000 + 4999, level));
  TEST_ASSERT_FALSE(p.active(1000 + 5000, level));
  p.set(40, 10000);
  p.set(100, 14000);                    // a second call: its level, for 5 s from then
  TEST_ASSERT_TRUE(p.active(18999, level));
  TEST_ASSERT_EQUAL_UINT8(90, level);
  TEST_ASSERT_FALSE(p.active(19000, level));
  p.set(-3, 20000);                     // clamped, never dark
  TEST_ASSERT_TRUE(p.active(20001, level));
  TEST_ASSERT_EQUAL_UINT8(9, level);
}

static void test_preview_millis_wrap() {
  BrightnessPreview p;
  uint8_t level = 0;
  p.set(50, 0xFFFFFF00u);
  TEST_ASSERT_TRUE(p.active(0xFFFFFFFFu, level));
  TEST_ASSERT_TRUE(p.active(0xFFFFFF00u + 4999u, level));
  TEST_ASSERT_FALSE(p.active(0xFFFFFF00u + 5000u, level));
  // An old preview does not come back when millis() passes the same value 49.7 days later.
  TEST_ASSERT_FALSE(p.active(0xFFFFFF00u + 10u, level));
}

void runSettingsTests() {
  RUN_TEST(test_save_writes_then_swaps);
  RUN_TEST(test_save_write_failure_keeps_old);
  RUN_TEST(test_save_read_back_mismatch_restores_old);
  RUN_TEST(test_preview_window);
  RUN_TEST(test_preview_millis_wrap);
  RUN_TEST(test_pct_to_level);
  RUN_TEST(test_schedule_defaults_equal_old_rule);
  RUN_TEST(test_schedule_odd_times);
  RUN_TEST(test_schedule_stay_bright);
  RUN_TEST(test_schedule_night_may_be_brighter);
  RUN_TEST(test_schedule_epoch);
  RUN_TEST(test_settings_default_document);
  RUN_TEST(test_settings_load_good);
  RUN_TEST(test_settings_load_bad_document);
  RUN_TEST(test_settings_load_bad_values);
  RUN_TEST(test_settings_name_rule);
  RUN_TEST(test_settings_theme);
  RUN_TEST(test_settings_patch_leaves_others_alone);
  RUN_TEST(test_settings_patch_bad_changes_nothing);
  RUN_TEST(test_settings_unknown_keys_kept);
  RUN_TEST(test_settings_size_limit);
}
