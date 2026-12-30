// Host tests: the board's HTTP API (model/settings_api.*) against a fake platform. Registered from test_main.cpp.
#include <ArduinoJson.h>
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include <string>

#include "model/localtime.h"
#include "model/settings_api.h"

namespace {

struct FakePlatform : ApiPlatform {
  SettingsDoc doc;
  bool failSave = false;
  int previews = 0, lastPct = 0, checks = 0;
  Frame shown;
  ApiStatus st;
  int holds = 0;
  HoldMode held = HoldMode::None;
  bool noClock = false;
  BrightnessNow bright;
  FakePlatform() { shown.clear(); }

  size_t settingsJson(char *out, size_t n) override { return doc.toJson(out, n); }
  ApplyResult patchSettings(const char *json, size_t len, SettingsError &err) override {
    SettingsDoc next(doc);
    if (!next.patch(json, len, err, st.ahl)) return ApplyResult::Invalid;
    if (failSave) return ApplyResult::SaveFailed;
    doc = next;
    return ApplyResult::Ok;
  }
  ApplyResult resetSettings() override {
    if (failSave) return ApplyResult::SaveFailed;
    doc.reset();
    return ApplyResult::Ok;
  }
  void previewBrightness(int pct) override {
    previews++;
    lastPct = pct;
  }
  void requestUpdateCheck() override { checks++; }
  bool holdBrightness(HoldMode m) override {
    if (noClock && m != HoldMode::None) return false;
    holds++;
    held = m;
    bright.night = m == HoldMode::Night;
    bright.why = m == HoldMode::None ? BrightnessWhy::Schedule : BrightnessWhy::Hold;
    bright.pct = bright.night ? doc.get().nightPct : doc.get().dayPct;
    bright.until = m == HoldMode::None ? 0 : 1796644800;
    return true;
  }
  BrightnessNow brightness() override { return bright; }
  ApiStatus status() override { return st; }
  const Frame &frame() override { return shown; }
};

struct Reply {
  int status;
  std::string type, body;
};

Reply call(FakePlatform &p, const char *method, const char *path, const std::string &body = "",
           const char *type = "application/json") {
  static char out[API_REPLY_MAX];
  const ApiRequest r = {method, path, type, body.data(), body.size()};
  const ApiReply a = apiHandle(p, r, out, sizeof out);
  TEST_ASSERT_TRUE(a.len <= sizeof out);
  return {a.status, a.type, std::string(out, a.len)};
}

JsonDocument parse(const Reply &r) {
  JsonDocument d;
  TEST_ASSERT_EQUAL_STRING("application/json", r.type.c_str());
  TEST_ASSERT_FALSE_MESSAGE(deserializeJson(d, r.body.data(), r.body.size()), r.body.c_str());
  return d;
}

void assertError(const Reply &r, int status, const char *key = nullptr) {
  TEST_ASSERT_EQUAL_MESSAGE(status, r.status, r.body.c_str());
  JsonDocument d = parse(r);
  TEST_ASSERT_TRUE_MESSAGE(strlen(d["error"] | "") > 0, r.body.c_str());
  if (key) TEST_ASSERT_EQUAL_STRING(key, d["key"] | "(none)");
}

}  // namespace

static void test_api_get_settings() {
  FakePlatform p;
  const Reply r = call(p, "GET", "/api/settings", "", "");
  TEST_ASSERT_EQUAL(200, r.status);
  JsonDocument d = parse(r);
  TEST_ASSERT_EQUAL(1, d["v"].as<int>());
  TEST_ASSERT_EQUAL(90, d["brightness"]["day"].as<int>());
  TEST_ASSERT_EQUAL_STRING("sports-board", d["system"]["name"]);
  TEST_ASSERT_EQUAL_STRING("black-orange", d["page"]["theme"]);
}

static void test_api_post_settings() {
  FakePlatform p;
  Reply r = call(p, "POST", "/api/settings", "{\"brightness\":{\"day\":60}}");
  TEST_ASSERT_EQUAL(200, r.status);
  TEST_ASSERT_EQUAL(60, parse(r)["brightness"]["day"].as<int>());
  TEST_ASSERT_EQUAL(33, parse(r)["brightness"]["night"].as<int>());   // the whole document comes back
  assertError(call(p, "POST", "/api/settings", "{\"brightness\":{\"day\":5}}"), 400, "brightness.day");
  assertError(call(p, "POST", "/api/settings", "{\"page\":{\"theme\":\"a b\"}}"), 400, "page.theme");
  assertError(call(p, "POST", "/api/settings", "{\"brightness\":"), 400, "");
  assertError(call(p, "POST", "/api/settings", ""), 400, "");
  assertError(call(p, "POST", "/api/settings", "[1]"), 400, "");
  TEST_ASSERT_EQUAL_UINT8(60, p.doc.get().dayPct);
  p.failSave = true;
  assertError(call(p, "POST", "/api/settings", "{\"brightness\":{\"day\":70}}"), 500);
  TEST_ASSERT_EQUAL_UINT8(60, p.doc.get().dayPct);
}

// Review focus 4: two phones, each sending only what it changed.
static void test_api_two_partial_posts_both_stick() {
  FakePlatform p;
  TEST_ASSERT_EQUAL(200, call(p, "POST", "/api/settings", "{\"brightness\":{\"night\":20}}").status);
  const Reply r = call(p, "POST", "/api/settings", "{\"clock\":{\"tz\":\"America/Denver\"}}");
  TEST_ASSERT_EQUAL(200, r.status);
  JsonDocument d = parse(r);
  TEST_ASSERT_EQUAL(20, d["brightness"]["night"].as<int>());
  TEST_ASSERT_EQUAL_STRING("America/Denver", d["clock"]["tz"]);
}

static void test_api_reset() {
  FakePlatform p;
  call(p, "POST", "/api/settings", "{\"brightness\":{\"day\":60}}");
  p.failSave = true;
  assertError(call(p, "POST", "/api/settings/reset", "{}"), 500);
  TEST_ASSERT_EQUAL_UINT8(60, p.doc.get().dayPct);
  p.failSave = false;
  for (const char *body : {"{}", ""}) {
    call(p, "POST", "/api/settings", "{\"brightness\":{\"day\":60}}");
    const Reply r = call(p, "POST", "/api/settings/reset", body);
    TEST_ASSERT_EQUAL(200, r.status);
    TEST_ASSERT_EQUAL(90, parse(r)["brightness"]["day"].as<int>());
  }
}

static void test_api_preview() {
  FakePlatform p;
  const Reply r = call(p, "POST", "/api/brightness-preview", "{\"pct\":40}");
  TEST_ASSERT_EQUAL(204, r.status);
  TEST_ASSERT_EQUAL_UINT(0, r.body.size());
  TEST_ASSERT_EQUAL(1, p.previews);
  TEST_ASSERT_EQUAL(40, p.lastPct);
  for (const char *b : {"{\"pct\":\"40\"}", "{\"pct\":true}", "{\"pct\":9}", "{\"pct\":101}", "{}", "[40]", "40", "", "{\"pct\":4"})
    assertError(call(p, "POST", "/api/brightness-preview", b), 400, "pct");
  TEST_ASSERT_EQUAL(1, p.previews);
}

static void test_api_update_check() {
  FakePlatform p;
  TEST_ASSERT_EQUAL(202, call(p, "POST", "/api/update-check", "{}").status);
  TEST_ASSERT_EQUAL(202, call(p, "POST", "/api/update-check").status);
  TEST_ASSERT_EQUAL(2, p.checks);
}

static void test_api_status() {
  FakePlatform p;
  p.st.version = "0.2.0-beta.1";
  p.st.channel = "beta";
  p.st.name = "abcdefghijklmnopqrstuvwx";
  p.st.ip = "192.168.100.100";
  p.st.rssi = -58;
  p.st.uptimeS = 4000000000u;
  p.st.safeMode = true;
  p.st.updating = true;
  p.st.time = 1796605200;
  p.st.ahl = true;
  p.st.relay = "https://relay.example.workers.dev";
  const Reply r = call(p, "GET", "/api/status", "", "");
  TEST_ASSERT_EQUAL(200, r.status);
  JsonDocument d = parse(r);
  TEST_ASSERT_EQUAL_STRING("0.2.0-beta.1", d["version"]);
  TEST_ASSERT_EQUAL_STRING("beta", d["channel"]);
  TEST_ASSERT_EQUAL_STRING("abcdefghijklmnopqrstuvwx", d["name"]);
  TEST_ASSERT_EQUAL_STRING("192.168.100.100", d["ip"]);
  TEST_ASSERT_EQUAL(-58, d["rssi"].as<int>());
  TEST_ASSERT_EQUAL_UINT32(4000000000u, d["uptimeS"].as<uint32_t>());
  TEST_ASSERT_TRUE(d["safeMode"].is<bool>() && d["safeMode"].as<bool>());
  TEST_ASSERT_TRUE(d["updating"].is<bool>() && d["updating"].as<bool>());
  TEST_ASSERT_EQUAL_INT64(1796605200, d["time"].as<int64_t>());
  TEST_ASSERT_TRUE(d["ahl"].is<bool>() && d["ahl"].as<bool>());
  TEST_ASSERT_EQUAL_STRING("https://relay.example.workers.dev", d["relay"]);
  size_t n = 0;
  const ZoneInfo *z = zones(n);
  TEST_ASSERT_EQUAL_UINT(n, d["zones"].size());
  for (size_t i = 0; i < n; i++) {
    TEST_ASSERT_EQUAL_STRING(z[i].id, d["zones"][i]["id"]);
    TEST_ASSERT_EQUAL_STRING(z[i].label, d["zones"][i]["label"]);
  }
}

static void test_api_frame() {
  FakePlatform p;
  p.shown.set(0, 0, 0xFF0000);
  p.shown.set(1, 0, 0x00FF00);
  p.shown.set(63, 31, 0x0000FF);
  p.shown.set(0, 1, 0xEB142D);
  const Reply r = call(p, "GET", "/api/frame", "", "");
  TEST_ASSERT_EQUAL(200, r.status);
  TEST_ASSERT_EQUAL_STRING("application/octet-stream", r.type.c_str());
  TEST_ASSERT_EQUAL_UINT(4096, r.body.size());
  const auto px = [&](int x, int y) {
    const size_t i = (size_t)(y * 64 + x) * 2;
    return (unsigned)(uint8_t)r.body[i] | (unsigned)(uint8_t)r.body[i + 1] << 8;
  };
  TEST_ASSERT_EQUAL_HEX16(0xF800, px(0, 0));
  TEST_ASSERT_EQUAL_HEX16(0x07E0, px(1, 0));
  TEST_ASSERT_EQUAL_HEX16(0x001F, px(63, 31));
  TEST_ASSERT_EQUAL_HEX16((0xEB >> 3) << 11 | (0x14 >> 2) << 5 | 0x2D >> 3, px(0, 1));
  TEST_ASSERT_EQUAL_HEX16(0, px(2, 0));
}

static void test_api_content_type() {
  FakePlatform p;
  const char *posts[] = {"/api/settings", "/api/settings/reset", "/api/brightness-preview", "/api/update-check"};
  for (const char *path : posts)
    for (const char *t : {"", "text/plain", "application/x-www-form-urlencoded", "multipart/form-data; boundary=x",
                          "application/jsonp", "text/plain; application/json"})
      assertError(call(p, "POST", path, "{\"pct\":40}", t), 415);
  TEST_ASSERT_EQUAL(0, p.previews + p.checks);
  for (const char *t : {"application/json", "application/json; charset=utf-8", "application/json;charset=utf-8",
                        "Application/JSON", "application/json "})
    TEST_ASSERT_EQUAL_MESSAGE(204, call(p, "POST", "/api/brightness-preview", "{\"pct\":40}", t).status, t);
}

static void test_api_body_limit() {
  FakePlatform p;
  std::string body = "{\"pct\":40}";
  body += std::string(3000 - body.size(), ' ');
  TEST_ASSERT_EQUAL(204, call(p, "POST", "/api/brightness-preview", body).status);
  body += ' ';
  for (const char *path : {"/api/settings", "/api/settings/reset", "/api/brightness-preview", "/api/update-check"})
    assertError(call(p, "POST", path, body), 413);
  TEST_ASSERT_EQUAL(1, p.previews);
  TEST_ASSERT_EQUAL(0, p.checks);
}

static void test_api_unknown_paths() {
  FakePlatform p;
  for (const char *path : {"/api/", "/api/nope", "/api/settings/", "/api/settingsx", "/api/settings/reset/x"}) {
    assertError(call(p, "GET", path, "", ""), 404);
    assertError(call(p, "POST", path, "{}"), 404);
  }
  // a known path with the wrong method changes nothing
  assertError(call(p, "GET", "/api/settings/reset", "", ""), 405);
  assertError(call(p, "GET", "/api/update-check", "", ""), 405);
  assertError(call(p, "POST", "/api/status", "{}"), 405);
  assertError(call(p, "OPTIONS", "/api/settings", "", ""), 405);
  assertError(call(p, "DELETE", "/api/settings", "", ""), 405);
  TEST_ASSERT_EQUAL(0, p.checks);
}

static void assertBrightness(JsonVariantConst b, const char *use, int pct, const char *why, int64_t until) {
  TEST_ASSERT_EQUAL(4, b.size());
  TEST_ASSERT_EQUAL_STRING(use, b["use"] | "(none)");
  TEST_ASSERT_EQUAL(pct, b["pct"].as<int>());
  TEST_ASSERT_EQUAL_STRING(why, b["why"] | "(none)");
  TEST_ASSERT_EQUAL_INT64(until, b["until"].as<int64_t>());
}

static void test_api_brightness_hold() {
  FakePlatform p;
  const char *path = "/api/brightness-hold";
  Reply r = call(p, "POST", path, "{\"use\":\"night\"}");
  TEST_ASSERT_EQUAL(200, r.status);
  assertBrightness(parse(r).as<JsonVariantConst>(), "night", 33, "hold", 1796644800);
  TEST_ASSERT_EQUAL((int)HoldMode::Night, (int)p.held);
  r = call(p, "POST", path, "{\"use\":\"day\"}");
  assertBrightness(parse(r).as<JsonVariantConst>(), "day", 90, "hold", 1796644800);
  TEST_ASSERT_EQUAL((int)HoldMode::Day, (int)p.held);
  r = call(p, "POST", path, "{\"use\":\"schedule\"}");
  TEST_ASSERT_EQUAL(200, r.status);
  assertBrightness(parse(r).as<JsonVariantConst>(), "day", 90, "schedule", 0);
  TEST_ASSERT_EQUAL((int)HoldMode::None, (int)p.held);
  TEST_ASSERT_EQUAL(3, p.holds);
}

static void test_api_brightness_hold_bad_requests() {
  FakePlatform p;
  const char *path = "/api/brightness-hold";
  for (const char *b : {"{\"use\":\"dusk\"}", "{\"use\":\"Day\"}", "{\"use\":\"\"}", "{\"use\":\"day \"}", "{\"use\":1}",
                        "{\"use\":true}", "{\"use\":null}", "{\"use\":[\"day\"]}", "{\"use\":{}}", "{}", "{\"pct\":40}",
                        "[\"day\"]", "\"day\"", "", "{\"use\":\"day\""})
    assertError(call(p, "POST", path, b), 400, "use");
  assertError(call(p, "GET", path, "", ""), 405);
  assertError(call(p, "POST", path, "{\"use\":\"day\"}", "text/plain"), 415);
  assertError(call(p, "POST", path, "{\"use\":\"day\"}" + std::string(3000, ' ')), 413);
  TEST_ASSERT_EQUAL(0, p.holds);
}

static void test_api_brightness_hold_without_a_clock() {
  FakePlatform p;
  p.noClock = true;
  for (const char *b : {"{\"use\":\"day\"}", "{\"use\":\"night\"}"}) assertError(call(p, "POST", "/api/brightness-hold", b), 409);
  TEST_ASSERT_EQUAL(0, p.holds);
  TEST_ASSERT_EQUAL(200, call(p, "POST", "/api/brightness-hold", "{\"use\":\"schedule\"}").status);
}

static void test_api_reset_cancels_the_hold() {
  FakePlatform p;
  call(p, "POST", "/api/brightness-hold", "{\"use\":\"night\"}");
  p.failSave = true;
  assertError(call(p, "POST", "/api/settings/reset", "{}"), 500);
  TEST_ASSERT_EQUAL((int)HoldMode::Night, (int)p.held);   // nothing was changed
  p.failSave = false;
  TEST_ASSERT_EQUAL(200, call(p, "POST", "/api/settings/reset", "{}").status);
  TEST_ASSERT_EQUAL((int)HoldMode::None, (int)p.held);
}

// Saving settings leaves a hold alone.
static void test_api_saving_keeps_the_hold() {
  FakePlatform p;
  call(p, "POST", "/api/brightness-hold", "{\"use\":\"night\"}");
  call(p, "POST", "/api/settings", "{\"brightness\":{\"night\":14}}");
  TEST_ASSERT_EQUAL((int)HoldMode::Night, (int)p.held);
  TEST_ASSERT_EQUAL(1, p.holds);
}

static void test_api_status_brightness() {
  FakePlatform p;
  const struct { BrightnessWhy why; const char *name; } whys[] = {{BrightnessWhy::Schedule, "schedule"},
                                                                 {BrightnessWhy::Game, "game"},
                                                                 {BrightnessWhy::Hold, "hold"},
                                                                 {BrightnessWhy::Manual, "manual"}};
  for (const auto &w : whys) {
    p.bright.why = w.why;
    p.bright.pct = 14;
    p.bright.night = true;
    p.bright.until = w.why == BrightnessWhy::Hold ? 1796644800 : 0;
    const Reply r = call(p, "GET", "/api/status", "", "");
    TEST_ASSERT_EQUAL(200, r.status);
    assertBrightness(parse(r)["brightness"], "night", 14, w.name, p.bright.until);
  }
}

// The longest status still fits easily in the reply buffer.
static void test_api_status_size() {
  FakePlatform p;
  const std::string version(48, 'v'), name(24, 'n');
  p.st.version = version.c_str();
  p.st.channel = "stable";
  p.st.name = name.c_str();
  p.st.ip = "255.255.255.255";
  p.st.rssi = -127;
  p.st.uptimeS = 4294967295u;
  p.st.safeMode = false;
  p.st.updating = false;
  p.st.time = 9999999999LL;
  p.bright.night = true;
  p.bright.why = BrightnessWhy::Schedule;
  p.bright.pct = 100;
  p.bright.until = 9999999999LL;
  const Reply r = call(p, "GET", "/api/status", "", "");
  TEST_ASSERT_EQUAL(200, r.status);
  TEST_ASSERT_TRUE(r.body.size() < API_REPLY_MAX / 4);
  TEST_ASSERT_EQUAL_INT64(9999999999LL, parse(r)["brightness"]["until"].as<int64_t>());
}

// The team list through the API: the Amerks unlock comes from the board, and the status says whether it is there.
static void test_api_teams() {
  FakePlatform p;
  JsonDocument off = parse(call(p, "GET", "/api/status", "", ""));
  TEST_ASSERT_TRUE(off["ahl"].is<bool>() && !off["ahl"].as<bool>());
  const char *roc = "{\"teams\":{\"list\":[{\"id\":\"ahl.roc\",\"on\":true}]}}";
  const Reply no = call(p, "POST", "/api/settings", roc);
  assertError(no, 400, "teams.list");
  TEST_ASSERT_EQUAL_STRING("The Rochester Americans are not offered on this board.", parse(no)["error"]);
  p.st.ahl = true;
  const Reply yes = call(p, "POST", "/api/settings", roc);
  TEST_ASSERT_EQUAL(200, yes.status);
  TEST_ASSERT_EQUAL_STRING("ahl.roc", parse(yes)["teams"]["list"][0]["id"]);
  p.st.ahl = false;
  TEST_ASSERT_EQUAL(200, call(p, "POST", "/api/settings", roc).status);   // saved already
  const Reply reset = call(p, "POST", "/api/settings/reset", "{}");
  TEST_ASSERT_EQUAL(0, parse(reset)["teams"]["list"].size());
  assertError(call(p, "POST", "/api/settings", roc), 400, "teams.list");
}

void runSettingsApiTests() {
  RUN_TEST(test_api_teams);
  RUN_TEST(test_api_brightness_hold);
  RUN_TEST(test_api_brightness_hold_bad_requests);
  RUN_TEST(test_api_brightness_hold_without_a_clock);
  RUN_TEST(test_api_reset_cancels_the_hold);
  RUN_TEST(test_api_saving_keeps_the_hold);
  RUN_TEST(test_api_status_brightness);
  RUN_TEST(test_api_status_size);
  RUN_TEST(test_api_get_settings);
  RUN_TEST(test_api_post_settings);
  RUN_TEST(test_api_two_partial_posts_both_stick);
  RUN_TEST(test_api_reset);
  RUN_TEST(test_api_preview);
  RUN_TEST(test_api_update_check);
  RUN_TEST(test_api_status);
  RUN_TEST(test_api_frame);
  RUN_TEST(test_api_content_type);
  RUN_TEST(test_api_body_limit);
  RUN_TEST(test_api_unknown_paths);
}
