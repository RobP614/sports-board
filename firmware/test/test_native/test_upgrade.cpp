// Host tests: the step from the fixed list to picked teams (model/upgrade.*) against a fake NVS. Registered from
// test_main.cpp.
#include <ArduinoJson.h>
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <map>
#include <string>

#include "model/upgrade.h"

namespace {

// Writes in the order the upgrade makes them: three event ids, the unlock, the document.
constexpr int WRITES = 5;

struct FakeNvs : UpgradeStore {
  std::map<std::string, std::string> bb, evt;   // old and new event ids
  bool ahl = false, hasDoc = false;
  std::string doc;
  int writes = 0;         // writes attempted
  int failAt = -1;        // this write (0-based) is refused
  int cutAfter = -1;      // the power goes after this many writes: every later one is lost
  bool garble = false;    // the next document write stores something else
  std::string log;        // what was stored, in order

  bool attempt() {
    const int n = writes++;
    return n != failAt && (cutAfter < 0 || n < cutAfter);
  }
  bool write(const char *json) override {
    if (!attempt()) return false;
    doc = garble ? "{\"v\":" : json;
    garble = false;
    hasDoc = true;
    log += "doc ";
    return true;
  }
  bool read(char *out, size_t n) override {
    if (!hasDoc || doc.size() + 1 > n) return false;
    memcpy(out, doc.c_str(), doc.size() + 1);
    return true;
  }
  bool copyEventId(const char *oldKey, const char *id) override {
    if (evt.count(id)) return true;
    if (!attempt()) return false;
    evt[id] = bb[oldKey];
    log += std::string(id) + " ";
    return true;
  }
  bool unlockAhl() override {
    if (ahl) return true;
    if (!attempt()) return false;
    ahl = true;
    log += "ahl ";
    return true;
  }
  unsigned found() const {
    unsigned bits = 0;
    for (int i = 0; i < OLD_EVENT_IDS_N; i++)
      if (bb.count(OLD_EVENT_IDS[i].key)) bits |= 1u << i;
    return bits;
  }
  void restart() {
    writes = 0;
    failAt = cutAfter = -1;
    log.clear();
  }
};

// The version before this one, on a board that has followed all three teams.
FakeNvs oldBoard() {
  FakeNvs n;
  n.bb = {{"evid", "401-td"}, {"evid_s", "2026-g3"}, {"evid_r", "99-final"}};
  n.hasDoc = true;
  n.doc = "{\"v\":1,\"brightness\":{\"day\":60,\"night\":20,\"dayStart\":\"06:00\",\"nightStart\":\"23:00\",\"stayBright\":false},"
          "\"clock\":{\"tz\":\"America/Chicago\"},\"system\":{\"name\":\"den\"},\"x\":1}";
  return n;
}

// One start of the board, as settingsBegin does it.
struct Boot {
  SettingsDoc running;
  Upgrade up;
  Upgrade::Result result;
  explicit Boot(FakeNvs &n) {
    static char text[SETTINGS_JSON_MAX + 1];
    const bool have = n.read(text, sizeof text);
    if (have) running.load(text, strlen(text));
    result = up.run(running, have ? text : nullptr, n.found(), n);
  }
};

std::string textOf(const SettingsDoc &d) {
  static char buf[SETTINGS_JSON_MAX + 1];
  return std::string(buf, d.toJson(buf, sizeof buf));
}
const char UPGRADED[] = "\"teams\":{\"list\":[{\"id\":\"ahl.roc\",\"on\":true},{\"id\":\"nfl.buf\",\"on\":true},"
                        "{\"id\":\"nhl.buf\",\"on\":true}]}";
void assertList(const SettingsDoc &d, const char *what) {
  TEST_ASSERT_TRUE_MESSAGE(textOf(d).find(UPGRADED) != std::string::npos, what);
  TEST_ASSERT_EQUAL_MESSAGE(3, d.get().active.n, what);
  TEST_ASSERT_TRUE_MESSAGE(d.get().active == (TeamList{TEAM_AMERKS, TEAM_BILLS, TEAM_SABRES}), what);
}
// Everything the upgrade must leave behind, after however many starts.
void assertUpgraded(FakeNvs &n, const char *what) {
  n.restart();
  Boot b(n);
  TEST_ASSERT_EQUAL_MESSAGE((int)Upgrade::Result::NotDue, (int)b.result, what);
  TEST_ASSERT_EQUAL_MESSAGE(0, n.writes, what);
  assertList(b.running, what);
  TEST_ASSERT_TRUE_MESSAGE(n.ahl, what);
  TEST_ASSERT_EQUAL_STRING_MESSAGE("401-td", n.evt["nfl.buf"].c_str(), what);
  TEST_ASSERT_EQUAL_STRING_MESSAGE("2026-g3", n.evt["nhl.buf"].c_str(), what);
  TEST_ASSERT_EQUAL_STRING_MESSAGE("99-final", n.evt["ahl.roc"].c_str(), what);
  TEST_ASSERT_EQUAL_MESSAGE(3, n.bb.size(), what);
  TEST_ASSERT_EQUAL_UINT8_MESSAGE(60, b.running.get().dayPct, what);
  TEST_ASSERT_EQUAL_STRING_MESSAGE("den", b.running.get().name, what);
}

}  // namespace

static void test_upgrade_of_the_old_board() {
  FakeNvs n = oldBoard();
  const std::string before = n.doc;
  Boot b(n);
  TEST_ASSERT_EQUAL((int)Upgrade::Result::Saved, (int)b.result);
  TEST_ASSERT_EQUAL_STRING("ahl.roc nfl.buf nhl.buf ahl doc ", n.log.c_str());   // the document last
  assertList(b.running, "running");
  // the rest of the document is as it was
  const std::string added = ",\"page\":{\"theme\":\"black-orange\"},\"weather\":{\"show\":true},\"sky\":{\"show\":true},\"alerts\":{\"show\":true},"
                            "\"sound\":{\"on\":false,\"vol\":40,\"quietStart\":\"22:00\",\"quietEnd\":\"08:00\",\"own\":true},"
                            "\"place\":{\"zip\":\"\",\"name\":\"\",\"lat\":0,\"lon\":0},";
  TEST_ASSERT_EQUAL_STRING((before.substr(0, before.size() - 1) + added + UPGRADED + "}").c_str(), n.doc.c_str());
  TEST_ASSERT_EQUAL_STRING(textOf(b.running).c_str(), n.doc.c_str());
  assertUpgraded(n, "next start");
}

static void test_upgrade_with_each_set_of_old_keys() {
  for (unsigned set = 0; set < 8; set++) {
    for (const bool hasDoc : {false, true}) {
      char what[32];
      snprintf(what, sizeof what, "keys %u doc %d", set, (int)hasDoc);
      FakeNvs n = oldBoard();
      n.hasDoc = hasDoc;
      const std::map<std::string, std::string> all = n.bb;
      n.bb.clear();
      for (int i = 0; i < OLD_EVENT_IDS_N; i++)
        if (set & (1u << i)) n.bb[OLD_EVENT_IDS[i].key] = all.at(OLD_EVENT_IDS[i].key);
      Boot b(n);
      if (!set) {   // nothing of the old version: a new board
        TEST_ASSERT_EQUAL_MESSAGE((int)Upgrade::Result::NotDue, (int)b.result, what);
        TEST_ASSERT_EQUAL_MESSAGE(0, n.writes, what);
        TEST_ASSERT_EQUAL_MESSAGE(0, b.running.get().teamCount, what);
        TEST_ASSERT_FALSE_MESSAGE(n.ahl, what);
        continue;
      }
      TEST_ASSERT_EQUAL_MESSAGE((int)Upgrade::Result::Saved, (int)b.result, what);
      assertList(b.running, what);
      TEST_ASSERT_TRUE_MESSAGE(n.ahl, what);
      TEST_ASSERT_EQUAL_MESSAGE(n.bb.size(), n.evt.size(), what);   // no id is made up
      for (int i = 0; i < OLD_EVENT_IDS_N; i++)
        if (set & (1u << i))
          TEST_ASSERT_EQUAL_STRING_MESSAGE(all.at(OLD_EVENT_IDS[i].key).c_str(),
                                           n.evt[catalog(OLD_EVENT_IDS[i].team).id].c_str(), what);
    }
  }
}

static void test_upgrade_old_keys() {
  TEST_ASSERT_EQUAL(3, OLD_EVENT_IDS_N);
  const char *keys[] = {"evid_r", "evid", "evid_s"}, *ids[] = {"ahl.roc", "nfl.buf", "nhl.buf"};
  for (int i = 0; i < OLD_EVENT_IDS_N; i++) {
    TEST_ASSERT_EQUAL_STRING(keys[i], OLD_EVENT_IDS[i].key);
    TEST_ASSERT_EQUAL_STRING(ids[i], catalog(OLD_EVENT_IDS[i].team).id);
  }
}

static void test_upgrade_due() {
  TEST_ASSERT_FALSE(upgradeDue(nullptr, 0));
  TEST_ASSERT_TRUE(upgradeDue(nullptr, 1));
  for (const char *j : {"{}", "{\"v\":1}", "", "garbage", "[]", "{\"v\":", "{\"teamz\":{}}", "{\"x\":{\"teams\":1}}"}) {
    TEST_ASSERT_TRUE_MESSAGE(upgradeDue(j, 4), j);
    TEST_ASSERT_FALSE_MESSAGE(upgradeDue(j, 0), j);
  }
  for (const char *j : {"{\"teams\":{\"list\":[]}}", "{\"teams\":{}}", "{\"teams\":null}", "{\"teams\":5}",
                        "{\"v\":1,\"teams\":{\"list\":[{\"id\":\"nhl.chi\"}]}}"})
    TEST_ASSERT_FALSE_MESSAGE(upgradeDue(j, 7), j);
}

static void test_upgrade_twice_changes_nothing() {
  FakeNvs n = oldBoard();
  Boot first(n);
  const FakeNvs after = n;
  for (int i = 0; i < 2; i++) {
    n.restart();
    Boot again(n);
    TEST_ASSERT_EQUAL((int)Upgrade::Result::NotDue, (int)again.result);
    TEST_ASSERT_EQUAL(0, n.writes);
    TEST_ASSERT_EQUAL_STRING(after.doc.c_str(), n.doc.c_str());
    TEST_ASSERT_TRUE(after.evt == n.evt);
  }
}

static void test_upgrade_reset_then_restart_stays_empty() {
  FakeNvs n = oldBoard();
  Boot b(n);
  TEST_ASSERT_EQUAL((int)ApplyResult::Ok, (int)settingsSave(b.running, SettingsDoc(), n));
  n.restart();
  Boot again(n);
  TEST_ASSERT_EQUAL((int)Upgrade::Result::NotDue, (int)again.result);
  TEST_ASSERT_EQUAL(0, again.running.get().teamCount);
  TEST_ASSERT_TRUE(n.ahl);   // the unlock is not a setting
}

static void test_upgrade_with_an_unreadable_document() {
  for (const char *j : {"garbage", "", "[1]", "{\"brightness\":{\"day\":60}"}) {
    FakeNvs n = oldBoard();
    n.doc = j;
    Boot b(n);
    TEST_ASSERT_EQUAL_MESSAGE((int)Upgrade::Result::Saved, (int)b.result, j);
    assertList(b.running, j);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(textOf(b.running).c_str(), n.doc.c_str(), j);
  }
}

static void test_upgrade_failed_write_uses_the_list_and_retries() {
  for (int k = 0; k < WRITES; k++) {
    char what[24];
    snprintf(what, sizeof what, "write %d fails", k);
    FakeNvs n = oldBoard();
    const std::string before = n.doc;
    n.failAt = k;
    Boot b(n);
    TEST_ASSERT_EQUAL_MESSAGE((int)Upgrade::Result::NotSaved, (int)b.result, what);
    assertList(b.running, what);                                       // for this run
    TEST_ASSERT_EQUAL_STRING_MESSAGE(before.c_str(), n.doc.c_str(), what);   // not marked as done
    n.restart();
    Boot again(n);
    TEST_ASSERT_EQUAL_MESSAGE((int)Upgrade::Result::Saved, (int)again.result, what);
    assertUpgraded(n, what);
  }
}

static void test_upgrade_power_cut_at_any_point() {
  for (int k = 0; k <= WRITES; k++) {
    char what[24];
    snprintf(what, sizeof what, "cut after %d", k);
    FakeNvs n = oldBoard();
    n.cutAfter = k;
    { Boot b(n); }
    n.restart();
    { Boot again(n); }
    assertUpgraded(n, what);
  }
}

static void test_upgrade_garbled_document_is_put_back() {
  FakeNvs n = oldBoard();
  const std::string before = n.doc;
  n.garble = true;
  Boot b(n);
  TEST_ASSERT_EQUAL((int)Upgrade::Result::NotSaved, (int)b.result);
  TEST_ASSERT_EQUAL_STRING(before.c_str(), n.doc.c_str());
  assertList(b.running, "garbled");
}

// The upgrade could not be saved, then the owner changes a setting: the list goes into what is saved, and what the upgrade
// still owed is written first.
static void test_upgrade_then_an_ordinary_change() {
  for (int k = 0; k < WRITES; k++) {
    char what[24];
    snprintf(what, sizeof what, "write %d failed", k);
    FakeNvs n = oldBoard();
    n.failAt = k;
    Boot b(n);
    n.restart();
    TEST_ASSERT_TRUE_MESSAGE(b.up.finishKeys(n), what);
    SettingsDoc next(b.running);
    SettingsError e;
    const char *j = "{\"brightness\":{\"night\":15}}";
    TEST_ASSERT_TRUE(next.patch(j, strlen(j), e));
    TEST_ASSERT_EQUAL_MESSAGE((int)ApplyResult::Ok, (int)settingsSave(b.running, next, n), what);
    TEST_ASSERT_TRUE_MESSAGE(n.doc.find(UPGRADED) != std::string::npos, what);
    assertUpgraded(n, what);
  }
}

// A retry never puts an old id over one this version has saved since.
static void test_upgrade_retry_keeps_newer_ids() {
  FakeNvs n = oldBoard();
  n.failAt = WRITES - 1;   // the document
  { Boot b(n); }
  n.evt["nfl.buf"] = "402-fg";   // played before the restart
  n.restart();
  Boot again(n);
  TEST_ASSERT_EQUAL((int)Upgrade::Result::Saved, (int)again.result);
  TEST_ASSERT_EQUAL_STRING("402-fg", n.evt["nfl.buf"].c_str());
}

// The owner's lock (serial Y) is not undone by a retry.
static void test_upgrade_forgets_the_unlock() {
  FakeNvs n = oldBoard();
  n.failAt = 3;   // the unlock
  Boot b(n);
  b.up.forgetUnlock();
  n.restart();
  TEST_ASSERT_TRUE(b.up.finishKeys(n));
  TEST_ASSERT_FALSE(n.ahl);
}

static void test_upgrade_nothing_owed_writes_nothing() {
  FakeNvs n;
  Boot b(n);
  TEST_ASSERT_TRUE(b.up.finishKeys(n));
  TEST_ASSERT_EQUAL(0, n.writes);
}

void runUpgradeTests() {
  RUN_TEST(test_upgrade_of_the_old_board);
  RUN_TEST(test_upgrade_with_each_set_of_old_keys);
  RUN_TEST(test_upgrade_old_keys);
  RUN_TEST(test_upgrade_due);
  RUN_TEST(test_upgrade_twice_changes_nothing);
  RUN_TEST(test_upgrade_reset_then_restart_stays_empty);
  RUN_TEST(test_upgrade_with_an_unreadable_document);
  RUN_TEST(test_upgrade_failed_write_uses_the_list_and_retries);
  RUN_TEST(test_upgrade_power_cut_at_any_point);
  RUN_TEST(test_upgrade_garbled_document_is_put_back);
  RUN_TEST(test_upgrade_then_an_ordinary_change);
  RUN_TEST(test_upgrade_retry_keeps_newer_ids);
  RUN_TEST(test_upgrade_forgets_the_unlock);
  RUN_TEST(test_upgrade_nothing_owed_writes_nothing);
}
