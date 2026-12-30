#include "local_wx.h"

#include <ArduinoJson.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

// A number within min..max, rounded; false for anything else (and `out` untouched).
template <typename T>
bool readInt(JsonVariantConst v, int min, int max, T &out) {
  if (v.is<bool>() || !v.is<double>()) return false;
  const double d = v.as<double>();
  if (!(d >= min && d <= max)) return false;
  out = (T)lround(d);
  return true;
}

bool readTemp(JsonVariantConst v, int16_t &out) { return readInt(v, -150, 199, out); }

bool readDay(JsonVariantConst v, WxDay &out) {
  const char *dow = v["dow"].as<const char *>();
  if (!dow || !dow[0] || strlen(dow) >= sizeof out.dow) return false;
  WxDay d;
  if (!readInt(v["code"], 0, 99, d.code)) return false;
  memcpy(d.dow, dow, strlen(dow) + 1);
  d.haveHi = readTemp(v["hi"], d.hi);
  d.haveLo = readTemp(v["lo"], d.lo);
  readInt(v["pop"], 0, 100, d.pop);
  out = d;
  return true;
}

}  // namespace

bool parseLocal(const char *json, size_t len, LocalReply &out) {
  JsonDocument doc;
  if (!json || len > WX_BODY_MAX || deserializeJson(doc, json, len)) return false;
  const JsonObjectConst root = doc.as<JsonObjectConst>();
  if (root.isNull() || root["v"] != 1) return false;
  LocalReply r;
  int poll = WX_POLL_DEFAULT_S;
  readInt(root["poll"], 0, 1000000, poll);
  r.pollS = poll < WX_POLL_MIN_S ? WX_POLL_MIN_S : poll > WX_POLL_MAX_S ? WX_POLL_MAX_S : poll;

  const JsonVariantConst wx = root["wx"];
  if (wx.isUnbound()) return false;
  if (!wx.isNull()) {
    LocalWx &w = r.wx;
    const JsonVariantConst at = wx["at"], cur = wx["cur"];
    if (!at.is<int64_t>() || at.as<int64_t>() <= 0) return false;
    w.at = at.as<int64_t>();
    if (!readTemp(cur["t"], w.temp) || !readInt(cur["code"], 0, 99, w.code)) return false;
    w.day = cur["day"] | true;
    w.haveFeels = readTemp(cur["feels"], w.feels);
    w.haveRh = readInt(cur["rh"], 0, 100, w.rh);
    w.haveWind = readInt(cur["wind"], 0, 400, w.wind);
    for (JsonVariantConst d : wx["daily"].as<JsonArrayConst>()) {
      if (w.days >= WX_DAYS || !readDay(d, w.daily[w.days])) break;
      w.days++;
    }
    w.have = true;
  }
  out = r;
  return true;
}

bool wxFresh(const LocalWx &w, int64_t now) {
  return w.have && now > 0 && now - w.at <= WX_MAX_AGE_S && w.at - now <= WX_AHEAD_MAX_S;
}

void WxKeeper::set(const Place &p, bool show) {
  const bool moved = strcmp(p.zip, place_.zip) != 0 || p.lat != place_.lat || p.lon != place_.lon;
  if (!moved && show == show_) return;
  gen_++;
  if (moved || !show) wx_ = LocalWx();
  due_.now();
  place_ = p;
  show_ = show;
}

bool WxKeeper::mayFetch(bool mock, bool anyLive, uint32_t nowMs) {
  return hasPlace() && show_ && !mock && !anyLive && due_.due(nowMs);
}

void WxKeeper::done(uint32_t generation, bool ok, const LocalReply &r, uint32_t nowMs) {
  if (generation != gen_) return;   // asked for another place, or before it was switched off
  if (ok) wx_ = r.wx;
  due_.after(nowMs, ok ? (uint32_t)r.pollS * 1000 : WX_RETRY_MS);
}

void wxStatusLine(char *out, size_t n, const WxKeeper &k, int64_t now, uint32_t nowMs) {
  const unsigned next = (unsigned)(k.nextInMs(nowMs) / 1000);
  const LocalWx &w = k.wx();
  if (!k.hasPlace()) snprintf(out, n, "weather: none (no ZIP code saved)");
  else if (!k.shown()) snprintf(out, n, "weather: none (switched off)");
  else if (!w.have) snprintf(out, n, "weather: none (nothing from the relay) next=%us", next);
  else if (now == 0) snprintf(out, n, "weather: none (the clock is not set) next=%us", next);
  else {
    const long age = (long)(now - w.at);
    snprintf(out, n, "weather: %dF code=%u age=%lds next=%us%s", w.temp, (unsigned)w.code, age > 0 ? age : 0, next,
             wxFresh(w, now) ? "" : " (too old to show)");
  }
}
