#include "settings_api.h"

#include <ArduinoJson.h>
#include <string.h>
#include <strings.h>

#include "localtime.h"

static_assert(API_REPLY_MAX > SETTINGS_JSON_MAX, "a reply must hold the whole document");

namespace {

const char JSON[] = "application/json";

struct Out {
  char *buf;
  size_t size;
};

ApiReply empty(int status) { return {status, JSON, 0}; }

ApiReply json(int status, const JsonDocument &d, Out o) {
  if (d.overflowed() || measureJson(d) + 1 > o.size) return empty(500);
  return {status, JSON, serializeJson(d, o.buf, o.size)};
}

ApiReply error(int status, const char *msg, Out o, const char *key = nullptr) {
  JsonDocument d;
  d["error"] = msg;
  if (key) d["key"] = key;
  return json(status, d, o);
}

ApiReply document(ApiPlatform &p, Out o) {
  const size_t n = p.settingsJson(o.buf, o.size);
  return n ? ApiReply{200, JSON, n} : error(500, "The board could not read its settings.", o);
}

ApiReply applied(ApiPlatform &p, ApplyResult res, const SettingsError &e, Out o) {
  switch (res) {
    case ApplyResult::Ok: return document(p, o);
    case ApplyResult::Invalid: return error(400, e.msg, o, e.key);
    default: return error(500, "The board could not save that. Nothing was changed.", o);
  }
}

ApiReply getSettings(ApiPlatform &p, const ApiRequest &, Out o) { return document(p, o); }

ApiReply postSettings(ApiPlatform &p, const ApiRequest &r, Out o) {
  SettingsError e = {};
  const ApplyResult res = p.patchSettings(r.body, r.len, e);
  return applied(p, res, e, o);
}

ApiReply postReset(ApiPlatform &p, const ApiRequest &, Out o) {
  const ApplyResult res = p.resetSettings();
  if (res == ApplyResult::Ok) p.holdBrightness(HoldMode::None);   // back to new: no "use this now" either
  return applied(p, res, SettingsError(), o);
}

void addBrightness(JsonObject e, const BrightnessNow &b) {
  e["use"] = b.night ? "night" : "day";
  e["pct"] = b.pct;
  e["why"] = brightnessWhyName(b.why);
  e["until"] = b.until;
}

ApiReply postHold(ApiPlatform &p, const ApiRequest &r, Out o) {
  JsonDocument d;
  const bool parsed = r.body && !deserializeJson(d, r.body, r.len);
  const char *use = parsed ? d["use"].as<const char *>() : nullptr;   // nullptr unless it is a string
  HoldMode mode = HoldMode::None;
  if (use && !strcmp(use, "day")) mode = HoldMode::Day;
  else if (use && !strcmp(use, "night")) mode = HoldMode::Night;
  else if (!use || strcmp(use, "schedule")) return error(400, "Pick day, night or schedule.", o, "use");
  if (!p.holdBrightness(mode))
    return error(409, "The board does not know the time yet. Try again in a minute.", o);
  JsonDocument reply;
  addBrightness(reply.to<JsonObject>(), p.brightness());
  return json(200, reply, o);
}

ApiReply postPreview(ApiPlatform &p, const ApiRequest &r, Out o) {
  JsonDocument d;
  const bool parsed = r.body && !deserializeJson(d, r.body, r.len);
  const JsonVariantConst v = d["pct"];
  if (!parsed || v.is<bool>() || !v.is<int>() || v.as<int>() < 10 || v.as<int>() > 100)
    return error(400, "Brightness must be a whole number from 10 to 100.", o, "pct");
  p.previewBrightness(v.as<int>());
  return empty(204);
}

ApiReply postUpdateCheck(ApiPlatform &p, const ApiRequest &, Out) {
  p.requestUpdateCheck();
  return empty(202);
}

ApiReply getStatus(ApiPlatform &p, const ApiRequest &, Out o) {
  const ApiStatus s = p.status();
  JsonDocument d;
  d["version"] = s.version;
  d["channel"] = s.channel;
  d["name"] = s.name;
  d["ip"] = s.ip;
  d["rssi"] = s.rssi;
  d["uptimeS"] = s.uptimeS;
  d["safeMode"] = s.safeMode;
  d["updating"] = s.updating;
  d["time"] = s.time;
  d["ahl"] = s.ahl;
  d["ownSounds"] = s.ownSounds;
  d["relay"] = s.relay;
  addBrightness(d["brightness"].to<JsonObject>(), p.brightness());
  size_t n = 0;
  const ZoneInfo *z = zones(n);
  JsonArray a = d["zones"].to<JsonArray>();
  for (size_t i = 0; i < n; i++) {
    JsonObject e = a.add<JsonObject>();
    e["id"] = z[i].id;
    e["label"] = z[i].label;
  }
  return json(200, d, o);
}

ApiReply getFrame(ApiPlatform &p, const ApiRequest &, Out o) {
  if (o.size < API_REPLY_MAX) return empty(500);
  frameToRgb565(p.frame(), (uint8_t *)o.buf);
  return {200, "application/octet-stream", API_REPLY_MAX};
}

struct Route {
  const char *method, *path;
  ApiReply (*run)(ApiPlatform &, const ApiRequest &, Out);
};
const Route ROUTES[] = {
    {"GET", "/api/settings", getSettings},
    {"POST", "/api/settings", postSettings},
    {"POST", "/api/settings/reset", postReset},
    {"POST", "/api/brightness-preview", postPreview},
    {"POST", "/api/brightness-hold", postHold},
    {"POST", "/api/update-check", postUpdateCheck},
    {"GET", "/api/status", getStatus},
    {"GET", "/api/frame", getFrame},
};

bool isJsonType(const char *t) {   // "application/json", with or without parameters
  const size_t n = sizeof JSON - 1;
  return t && !strncasecmp(t, JSON, n) && (t[n] == 0 || t[n] == ';' || t[n] == ' ');
}

}  // namespace

ApiReply apiHandle(ApiPlatform &p, const ApiRequest &r, char *out, size_t size) {
  const Out o = {out, size};
  bool known = false;
  for (const Route &route : ROUTES) {
    if (strcmp(route.path, r.path)) continue;
    known = true;
    if (strcmp(route.method, r.method)) continue;
    if (!strcmp(r.method, "POST")) {
      if (!isJsonType(r.contentType)) return error(415, "Send this as application/json.", o);
      if (r.len > API_BODY_MAX) return error(413, "That is more than the board can save.", o);
    }
    return route.run(p, r, o);
  }
  return known ? error(405, "That cannot be done here.", o) : error(404, "Not found.", o);
}
