// Host tests: the team list in the settings (model/settings.*). Registered from test_main.cpp.
#include <ArduinoJson.h>
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <string>

#include "model/localtime.h"
#include "model/settings.h"

namespace {

const char MANY[] = "The board can follow up to 6 teams.";
const char TWICE[] = "That team is on the list twice.";
const char UNKNOWN[] = "The board does not know that team.";
const char LOCKED[] = "The Rochester Americans are not offered on this board.";
const char SHAPE[] = "The board could not read that change.";

bool load(SettingsDoc &d, const std::string &j) { return d.load(j.data(), j.size()); }
bool patch(SettingsDoc &d, const std::string &j, bool mayAddAhl = false) {
  SettingsError e;
  return d.patch(j.data(), j.size(), e, mayAddAhl);
}
std::string text(const SettingsDoc &d) {
  static char buf[SETTINGS_JSON_MAX + 1];
  const size_t n = d.toJson(buf, sizeof buf);
  return std::string(buf, n);
}
std::string listOf(const SettingsDoc &d) {
  JsonDocument j;
  TEST_ASSERT_FALSE(deserializeJson(j, text(d)));
  std::string out;
  serializeJson(j["teams"]["list"], out);
  return out;
}
// "nhl.chi,nfl.buf-" (a dash = off) as a patch or a document.
std::string teams(const char *ids) {
  std::string out = "{\"teams\":{\"list\":[";
  const char *p = ids;
  bool first = true;
  while (*p) {
    const char *end = strchr(p, ',');
    std::string id(p, end ? (size_t)(end - p) : strlen(p));
    const bool off = !id.empty() && id.back() == '-';
    if (off) id.pop_back();
    out += std::string(first ? "" : ",") + "{\"id\":\"" + id + "\",\"on\":" + (off ? "false" : "true") + "}";
    first = false;
    p = end ? end + 1 : p + strlen(p);
  }
  return out + "]}}";
}
// The picked teams as the board sees them, in the same notation: known ones only.
std::string picked(const Settings &s) {
  std::string out;
  for (int i = 0; i < s.teamCount; i++)
    out += std::string(i ? "," : "") + catalog(s.teams[i].team).id + (s.teams[i].on ? "" : "-");
  return out;
}
std::string active(const Settings &s) {
  std::string out;
  for (Team t : s.active) out += std::string(out.empty() ? "" : ",") + catalog(t).id;
  return out;
}

const char SIX[] = "nhl.chi,nhl.bos,nhl.dal,nhl.vgk,nhl.cbj,nfl.buf";

}  // namespace

static void test_teams_new_document_is_empty() {
  SettingsDoc d;
  TEST_ASSERT_EQUAL(0, d.get().teamCount);
  TEST_ASSERT_EQUAL(0, d.get().active.n);
  TEST_ASSERT_EQUAL_STRING("[]", listOf(d).c_str());
  TEST_ASSERT_TRUE(load(d, "{\"v\":1,\"brightness\":{\"day\":60}}"));   // a missing section is an empty list
  TEST_ASSERT_EQUAL(0, d.get().teamCount);
  TEST_ASSERT_EQUAL_STRING("[]", listOf(d).c_str());
}

static void test_teams_load_keeps_order_and_switches() {
  SettingsDoc d;
  TEST_ASSERT_TRUE(load(d, teams("nhl.chi,nfl.buf-,ahl.roc")));
  TEST_ASSERT_EQUAL_STRING("nhl.chi,nfl.buf-,ahl.roc", picked(d.get()).c_str());
  TEST_ASSERT_EQUAL_STRING("nhl.chi,ahl.roc", active(d.get()).c_str());
  d.reset();
  TEST_ASSERT_EQUAL(0, d.get().teamCount);
  TEST_ASSERT_EQUAL(0, d.get().active.n);
}

static void test_teams_load_drops_bad_entries() {
  SettingsDoc d;
  TEST_ASSERT_TRUE(load(d,
                        "{\"teams\":{\"list\":[5,\"nhl.bos\",null,[],true,{},{\"id\":5},{\"id\":\"\"},{\"id\":null},"
                        "{\"on\":true},{\"id\":\"nhl.toolongtobeanid\"},{\"id\":\"a\\u0000b\"},"
                        "{\"id\":\"nhl.chi\",\"on\":false},{\"id\":\"nhl.chi\",\"on\":true},"
                        "{\"id\":\"nhl.dal\"},{\"id\":\"nhl.vgk\",\"on\":\"no\"},{\"id\":\"nhl.cbj\",\"on\":0}]}}"));
  TEST_ASSERT_EQUAL_STRING("nhl.chi-,nhl.dal,nhl.vgk,nhl.cbj", picked(d.get()).c_str());
  TEST_ASSERT_EQUAL_STRING("nhl.dal,nhl.vgk,nhl.cbj", active(d.get()).c_str());
  // missing or bad "on" reads as on, and the document says so
  TEST_ASSERT_EQUAL_STRING("[{\"id\":\"nhl.chi\",\"on\":false},{\"id\":\"nhl.dal\",\"on\":true},"
                           "{\"id\":\"nhl.vgk\",\"on\":true},{\"id\":\"nhl.cbj\",\"on\":true}]",
                           listOf(d).c_str());
}

static void test_teams_load_cuts_after_six() {
  SettingsDoc d;
  TEST_ASSERT_TRUE(load(d, teams("nhl.chi,nhl.chi,nhl.xyz,nhl.bos,nhl.dal,nhl.vgk,nhl.cbj,nfl.buf,nhl.ana")));
  // the unknown id takes one of the six places
  TEST_ASSERT_EQUAL_STRING("nhl.chi,nhl.bos,nhl.dal,nhl.vgk,nhl.cbj", picked(d.get()).c_str());
  TEST_ASSERT_TRUE(listOf(d).find("nhl.xyz") != std::string::npos);
  TEST_ASSERT_TRUE(listOf(d).find("nfl.buf") == std::string::npos);
}

static void test_teams_load_bad_section() {
  for (const char *j : {"{\"teams\":5}", "{\"teams\":null}", "{\"teams\":\"nhl.chi\"}", "{\"teams\":[{\"id\":\"nhl.chi\"}]}",
                        "{\"teams\":{}}", "{\"teams\":{\"list\":5}}", "{\"teams\":{\"list\":null}}",
                        "{\"teams\":{\"list\":{\"id\":\"nhl.chi\"}}}"}) {
    SettingsDoc d;
    TEST_ASSERT_TRUE_MESSAGE(load(d, std::string(j)), j);
    TEST_ASSERT_EQUAL_MESSAGE(0, d.get().teamCount, j);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("[]", listOf(d).c_str(), j);
  }
}

static void test_teams_unknown_keys_kept() {
  SettingsDoc d;
  TEST_ASSERT_TRUE(load(d, "{\"teams\":{\"sort\":1,\"list\":[{\"id\":\"nhl.chi\",\"on\":true,\"nick\":\"hawks\"}]}}"));
  TEST_ASSERT_TRUE(patch(d, "{\"brightness\":{\"day\":50}}"));
  TEST_ASSERT_TRUE(text(d).find("\"sort\":1") != std::string::npos);
  TEST_ASSERT_TRUE(text(d).find("\"nick\":\"hawks\"") != std::string::npos);
  TEST_ASSERT_TRUE(patch(d, "{\"teams\":{\"other\":2}}"));   // no list in it: the list stays
  TEST_ASSERT_EQUAL_STRING("nhl.chi", picked(d.get()).c_str());
  TEST_ASSERT_TRUE(text(d).find("\"other\":2") != std::string::npos);
}

static void test_teams_patch_replaces_the_list() {
  SettingsDoc d;
  TEST_ASSERT_TRUE(patch(d, teams("nhl.chi,nfl.buf")));
  TEST_ASSERT_TRUE(patch(d, teams("nfl.buf-,nhl.bos")));
  TEST_ASSERT_EQUAL_STRING("nfl.buf-,nhl.bos", picked(d.get()).c_str());
  TEST_ASSERT_EQUAL_STRING("nhl.bos", active(d.get()).c_str());
  TEST_ASSERT_TRUE(patch(d, teams("")));
  TEST_ASSERT_EQUAL(0, d.get().teamCount);
  TEST_ASSERT_TRUE(patch(d, "{\"teams\":{\"list\":[{\"id\":\"nhl.chi\"}]}}"));   // no "on": on
  TEST_ASSERT_EQUAL_STRING("[{\"id\":\"nhl.chi\",\"on\":true}]", listOf(d).c_str());
  TEST_ASSERT_TRUE(patch(d, teams(SIX)));
  TEST_ASSERT_EQUAL(6, d.get().teamCount);
}

static void test_teams_brightness_patch_leaves_the_list() {
  SettingsDoc d;
  TEST_ASSERT_TRUE(patch(d, teams("nhl.chi,nfl.buf-")));
  const std::string before = listOf(d);
  TEST_ASSERT_TRUE(patch(d, "{\"brightness\":{\"day\":50}}"));
  TEST_ASSERT_EQUAL_STRING(before.c_str(), listOf(d).c_str());
  TEST_ASSERT_EQUAL_STRING("nhl.chi", active(d.get()).c_str());
}

// Refused with this text under teams.list, and nothing changes, not even what was sent with it.
static void assertRefused(const std::string &saved, const std::string &j, const char *msg, bool mayAddAhl = false) {
  SettingsDoc d;
  TEST_ASSERT_TRUE(load(d, saved));
  const std::string before = text(d), list = picked(d.get());
  SettingsError e;
  TEST_ASSERT_FALSE_MESSAGE(d.patch(j.data(), j.size(), e, mayAddAhl), j.c_str());
  TEST_ASSERT_EQUAL_STRING_MESSAGE("teams.list", e.key, j.c_str());
  TEST_ASSERT_EQUAL_STRING_MESSAGE(msg, e.msg, j.c_str());
  TEST_ASSERT_EQUAL_STRING_MESSAGE(before.c_str(), text(d).c_str(), j.c_str());
  TEST_ASSERT_EQUAL_STRING_MESSAGE(list.c_str(), picked(d.get()).c_str(), j.c_str());
  TEST_ASSERT_EQUAL_UINT8_MESSAGE(90, d.get().dayPct, j.c_str());
}

static void test_teams_refusals() {
  const std::string saved = teams("nhl.buf,nfl.buf");
  assertRefused(saved, teams("nhl.chi,nhl.bos,nhl.dal,nhl.vgk,nhl.cbj,nfl.buf,nhl.ana"), MANY);
  assertRefused(saved, teams("nhl.chi,nhl.chi"), TWICE);
  assertRefused(saved, teams("nhl.chi,nfl.buf,nhl.chi-"), TWICE);
  assertRefused(saved, teams("nhl.zzz"), UNKNOWN);
  assertRefused(saved, teams("nhl.buf,nhl.toolongtobeanid"), UNKNOWN);
  assertRefused(saved, teams("NHL.CHI"), UNKNOWN);
  assertRefused(saved, teams("ahl.roc"), LOCKED);
  assertRefused(saved, teams("nhl.buf,ahl.roc-"), LOCKED);
  for (const char *list : {"5", "null", "\"nhl.chi\"", "{}", "{\"id\":\"nhl.chi\"}", "[5]", "[\"nhl.chi\"]", "[null]",
                           "[[]]", "[{}]", "[{\"id\":5}]", "[{\"id\":\"\"}]", "[{\"on\":true}]",
                           "[{\"id\":\"nhl.chi\",\"on\":1}]", "[{\"id\":\"nhl.chi\",\"on\":null}]",
                           "[{\"id\":\"nhl.chi\",\"on\":\"true\"}]", "[{\"id\":\"a\\u0000b\"}]"})
    assertRefused(saved, std::string("{\"teams\":{\"list\":") + list + "}}", SHAPE);
  for (const char *section : {"5", "null", "[]", "\"x\""})
    assertRefused(saved, std::string("{\"teams\":") + section + "}", SHAPE);
  assertRefused(saved, "{\"brightness\":{\"day\":50},\"teams\":{\"list\":[{\"id\":\"nhl.zzz\"}]}}", UNKNOWN);
  assertRefused(saved, teams("nhl.zzz"), UNKNOWN, true);   // unlocking the Amerks changes nothing else
}

static void test_teams_amerks_unlocked() {
  SettingsDoc d;
  TEST_ASSERT_TRUE(patch(d, teams("ahl.roc,nfl.buf"), true));
  TEST_ASSERT_EQUAL_STRING("ahl.roc,nfl.buf", active(d.get()).c_str());
}

// A locked board keeps the Amerks it already has: otherwise no change to its list could be saved.
static void test_teams_saved_amerks_stay_on_a_locked_board() {
  SettingsDoc d;
  TEST_ASSERT_TRUE(load(d, teams("ahl.roc,nfl.buf")));
  TEST_ASSERT_TRUE(patch(d, teams("nfl.buf,ahl.roc-")));
  TEST_ASSERT_TRUE(patch(d, teams("nfl.buf,ahl.roc,nhl.chi")));
  TEST_ASSERT_EQUAL_STRING("nfl.buf,ahl.roc,nhl.chi", active(d.get()).c_str());
  TEST_ASSERT_TRUE(patch(d, teams("nfl.buf,nhl.chi")));
  TEST_ASSERT_FALSE(patch(d, teams("nfl.buf,nhl.chi,ahl.roc")));   // removed: it cannot come back
}

// After a rollback the list can hold a team only the newer version knows.
static void test_teams_unknown_id_kept() {
  SettingsDoc d;
  TEST_ASSERT_TRUE(load(d, teams("nhl.buf,nhl.xyz-,nfl.buf")));
  TEST_ASSERT_EQUAL_STRING("nhl.buf,nfl.buf", picked(d.get()).c_str());
  TEST_ASSERT_EQUAL_STRING("nhl.buf,nfl.buf", active(d.get()).c_str());
  TEST_ASSERT_TRUE(patch(d, "{\"brightness\":{\"day\":50}}"));
  TEST_ASSERT_EQUAL_STRING("[{\"id\":\"nhl.buf\",\"on\":true},{\"id\":\"nhl.xyz\",\"on\":false},{\"id\":\"nfl.buf\",\"on\":true}]",
                           listOf(d).c_str());
  TEST_ASSERT_TRUE(patch(d, teams("nfl.buf,nhl.buf,nhl.xyz-")));   // a reorder
  TEST_ASSERT_EQUAL_STRING("[{\"id\":\"nfl.buf\",\"on\":true},{\"id\":\"nhl.buf\",\"on\":true},{\"id\":\"nhl.xyz\",\"on\":false}]",
                           listOf(d).c_str());
  TEST_ASSERT_TRUE(patch(d, teams("nfl.buf,nhl.xyz")));   // switched on: still not shown
  TEST_ASSERT_EQUAL_STRING("nfl.buf", active(d.get()).c_str());
  TEST_ASSERT_TRUE(patch(d, teams("nfl.buf")));
  TEST_ASSERT_FALSE(patch(d, teams("nfl.buf,nhl.xyz")));
}

// What the previous version does with this one's document: "teams" is a key it does not know.
static void test_teams_survive_the_previous_version() {
  SettingsDoc now;
  TEST_ASSERT_TRUE(patch(now, "{\"brightness\":{\"day\":60}}"));
  TEST_ASSERT_TRUE(patch(now, teams("nhl.chi,nfl.buf-")));
  TEST_ASSERT_TRUE(text(now).find("\"v\":1,") != std::string::npos);
  SettingsDoc other;
  TEST_ASSERT_TRUE(load(other, text(now)));
  TEST_ASSERT_EQUAL_UINT8(60, other.get().dayPct);
  TEST_ASSERT_TRUE(patch(other, "{\"brightness\":{\"day\":40}}"));
  TEST_ASSERT_EQUAL_STRING(listOf(now).c_str(), listOf(other).c_str());
}

// In safe mode the board runs on the defaults, but keeps following the saved teams.
static void test_teams_safe_mode_keeps_them() {
  SettingsDoc d;
  TEST_ASSERT_TRUE(patch(d, "{\"brightness\":{\"day\":50,\"night\":20,\"dayStart\":\"05:00\",\"nightStart\":\"20:00\","
                            "\"stayBright\":false},\"clock\":{\"tz\":\"America/Chicago\"},\"system\":{\"name\":\"den\"}}"));
  TEST_ASSERT_TRUE(patch(d, teams("nhl.chi,nfl.buf-,nhl.bos")));
  const Settings s = safeModeSettings(d.get());
  TEST_ASSERT_EQUAL_UINT8(90, s.dayPct);
  TEST_ASSERT_EQUAL_UINT8(33, s.nightPct);
  TEST_ASSERT_EQUAL_UINT16(420, s.dayStartMin);
  TEST_ASSERT_EQUAL_UINT16(1320, s.nightStartMin);
  TEST_ASSERT_TRUE(s.stayBright);
  TEST_ASSERT_EQUAL_UINT8(0, s.zone);
  TEST_ASSERT_EQUAL_STRING("sports-board", s.name);
  TEST_ASSERT_EQUAL_STRING("nhl.chi,nfl.buf-,nhl.bos", picked(s).c_str());
  TEST_ASSERT_EQUAL_STRING("nhl.chi,nhl.bos", active(s).c_str());
}

namespace {
struct CountingStore : SettingsStore {
  std::string kept;
  int writes = 0;
  bool write(const char *json) override {
    writes++;
    kept = json;
    return true;
  }
  bool read(char *out, size_t n) override {
    if (kept.empty() || kept.size() + 1 > n) return false;
    memcpy(out, kept.c_str(), kept.size() + 1);
    return true;
  }
};
}  // namespace

// The page sends the whole list on every tap.
static void test_teams_same_list_writes_nothing() {
  SettingsDoc run;
  CountingStore st;
  const auto save = [&](const std::string &j) {
    SettingsDoc next(run);
    TEST_ASSERT_TRUE_MESSAGE(patch(next, j), j.c_str());
    TEST_ASSERT_EQUAL((int)ApplyResult::Ok, (int)settingsSave(run, next, st));
  };
  save(teams("nhl.chi,nfl.buf-"));
  TEST_ASSERT_EQUAL(1, st.writes);
  save(teams("nhl.chi,nfl.buf-"));
  save("{\"teams\":{\"list\":[{\"on\":true,\"id\":\"nhl.chi\"},{\"on\":false,\"id\":\"nfl.buf\"}]}}");
  save("{\"teams\":{\"list\":[{\"id\":\"nhl.chi\"},{\"id\":\"nfl.buf\",\"on\":false}]}}");
  TEST_ASSERT_EQUAL(1, st.writes);
  save(teams("nfl.buf-,nhl.chi"));
  TEST_ASSERT_EQUAL(2, st.writes);
}

static void test_teams_size_limit() {
  const std::string six = teams("nhl.chi-,nhl.bos-,nhl.dal-,nhl.vgk-,nhl.cbj-,nhl.ana-");
  SettingsDoc d;
  TEST_ASSERT_TRUE(patch(d, "{\"x\":\"" + std::string(2400, 'a') + "\"}"));
  TEST_ASSERT_TRUE(patch(d, six));
  TEST_ASSERT_EQUAL(6, d.get().teamCount);
  TEST_ASSERT_TRUE(text(d).size() <= SETTINGS_JSON_MAX);

  SettingsDoc full;
  TEST_ASSERT_TRUE(patch(full, "{\"x\":\"" + std::string(2700, 'a') + "\"}"));
  const std::string before = text(full);
  SettingsError e;
  TEST_ASSERT_FALSE(full.patch(six.data(), six.size(), e, false));
  TEST_ASSERT_EQUAL_STRING("The board has no room for that change.", e.msg);
  TEST_ASSERT_EQUAL_STRING(before.c_str(), text(full).c_str());
  TEST_ASSERT_EQUAL(0, full.get().teamCount);
}

// A stored document that is too long with this version's keys: the teams are among what is kept.
static void test_teams_kept_when_a_document_is_cut_down() {
  const std::string j = "{\"x\":\"" + std::string(2900, 'a') +
                        "\",\"brightness\":{\"day\":60},\"teams\":{\"list\":[{\"id\":\"nhl.chi\",\"on\":false},"
                        "{\"id\":\"nhl.xyz\"}]}}";
  SettingsDoc d;
  TEST_ASSERT_TRUE(load(d, j));
  TEST_ASSERT_EQUAL_UINT8(60, d.get().dayPct);
  TEST_ASSERT_EQUAL_STRING("nhl.chi-", picked(d.get()).c_str());
  TEST_ASSERT_EQUAL_STRING("[{\"id\":\"nhl.chi\",\"on\":false},{\"id\":\"nhl.xyz\",\"on\":true}]", listOf(d).c_str());
  TEST_ASSERT_TRUE(text(d).find("aaaa") == std::string::npos);
}

static void test_teams_set() {
  SettingsDoc d;
  TEST_ASSERT_TRUE(patch(d, "{\"brightness\":{\"day\":50},\"system\":{\"name\":\"den\"},\"x\":1}"));
  d.setTeams({TEAM_AMERKS, TEAM_BILLS, TEAM_SABRES});
  TEST_ASSERT_EQUAL_STRING("ahl.roc,nfl.buf,nhl.buf", picked(d.get()).c_str());
  TEST_ASSERT_EQUAL_STRING("ahl.roc,nfl.buf,nhl.buf", active(d.get()).c_str());
  TEST_ASSERT_EQUAL_UINT8(50, d.get().dayPct);
  TEST_ASSERT_EQUAL_STRING("den", d.get().name);
  TEST_ASSERT_TRUE(text(d).find("\"x\":1") != std::string::npos);
}

// The event ids are stored under the team id, and an NVS key holds 15 characters.
static void test_teams_every_id_fits() {
  for (int i = 0; i < TEAM_COUNT; i++)
    TEST_ASSERT_TRUE_MESSAGE(strlen(CATALOG[i].id) <= TEAM_ID_MAX, CATALOG[i].id);
}

void runTeamSettingsTests() {
  RUN_TEST(test_teams_new_document_is_empty);
  RUN_TEST(test_teams_load_keeps_order_and_switches);
  RUN_TEST(test_teams_load_drops_bad_entries);
  RUN_TEST(test_teams_load_cuts_after_six);
  RUN_TEST(test_teams_load_bad_section);
  RUN_TEST(test_teams_unknown_keys_kept);
  RUN_TEST(test_teams_patch_replaces_the_list);
  RUN_TEST(test_teams_brightness_patch_leaves_the_list);
  RUN_TEST(test_teams_refusals);
  RUN_TEST(test_teams_amerks_unlocked);
  RUN_TEST(test_teams_saved_amerks_stay_on_a_locked_board);
  RUN_TEST(test_teams_unknown_id_kept);
  RUN_TEST(test_teams_survive_the_previous_version);
  RUN_TEST(test_teams_safe_mode_keeps_them);
  RUN_TEST(test_teams_same_list_writes_nothing);
  RUN_TEST(test_teams_size_limit);
  RUN_TEST(test_teams_kept_when_a_document_is_cut_down);
  RUN_TEST(test_teams_set);
  RUN_TEST(test_teams_every_id_fits);
}
