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
  FakePlatform() { shown.clear(); }

  size_t settingsJson(char *out, size_t n) override { return doc.toJson(out, n); }
  ApplyResult patchSettings(const char *json, size_t len, SettingsError &err) override {
    SettingsDoc next(doc);
    if (!next.patch(json, len, err)) return ApplyResult::Invalid;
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
}

static void test_api_post_settings() {
  FakePlatform p;
  Reply r = call(p, "POST", "/api/settings", "{\"brightness\":{\"day\":60}}");
  TEST_ASSERT_EQUAL(200, r.status);
  TEST_ASSERT_EQUAL(60, parse(r)["brightness"]["day"].as<int>());
  TEST_ASSERT_EQUAL(33, parse(r)["brightness"]["night"].as<int>());   // the whole document comes back
  assertError(call(p, "POST", "/api/settings", "{\"brightness\":{\"day\":5}}"), 400, "brightness.day");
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

void runSettingsApiTests() {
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
