#include "settings.h"

#include <stdio.h>
#include <string.h>

#include "localtime.h"

namespace {

constexpr int VERSION = 1;

enum class Type : uint8_t { Percent, Minutes, Flag, Zone, Name };

// One row per setting: where it lives in the document, its type and range, the field it fills, and what the page says
// when a value is refused. The defaults are Settings' own initializers.
struct Row {
  const char *section, *key;
  Type type;
  int min, max;                      // Percent only
  uint8_t Settings::*u8;             // Percent, Zone
  uint16_t Settings::*u16;           // Minutes
  bool Settings::*flag;              // Flag
  const char *msg;
};

const char MSG_PCT[] = "Brightness must be a whole number from 10 to 100.";
const char MSG_TIME[] = "Enter the time as HH:MM, from 00:00 to 23:59.";
const char MSG_FLAG[] = "This setting can only be on or off.";
const char MSG_ZONE[] = "Pick a time zone from the list.";
const char MSG_NAME[] = "Use 1 to 24 letters, numbers and dashes. A dash cannot be first or last.";

const Row ROWS[] = {
    {"brightness", "day", Type::Percent, 10, 100, &Settings::dayPct, nullptr, nullptr, MSG_PCT},
    {"brightness", "night", Type::Percent, 10, 100, &Settings::nightPct, nullptr, nullptr, MSG_PCT},
    {"brightness", "dayStart", Type::Minutes, 0, 0, nullptr, &Settings::dayStartMin, nullptr, MSG_TIME},
    {"brightness", "nightStart", Type::Minutes, 0, 0, nullptr, &Settings::nightStartMin, nullptr, MSG_TIME},
    {"brightness", "stayBright", Type::Flag, 0, 0, nullptr, nullptr, &Settings::stayBright, MSG_FLAG},
    {"clock", "tz", Type::Zone, 0, 0, &Settings::zone, nullptr, nullptr, MSG_ZONE},
    {"system", "name", Type::Name, 0, 0, nullptr, nullptr, nullptr, MSG_NAME},
};

// A JSON string without embedded NULs, else nullptr.
const char *cleanString(JsonVariantConst v) {
  if (!v.is<const char *>()) return nullptr;
  const JsonString s = v.as<JsonString>();
  return strlen(s.c_str()) == s.size() ? s.c_str() : nullptr;
}

bool parseMinutes(const char *t, uint16_t &out) {   // strict 24-hour HH:MM
  if (!t || strlen(t) != 5 || t[2] != ':') return false;
  for (int i : {0, 1, 3, 4})
    if (t[i] < '0' || t[i] > '9') return false;
  const int h = (t[0] - '0') * 10 + (t[1] - '0'), m = (t[3] - '0') * 10 + (t[4] - '0');
  if (h > 23 || m > 59) return false;
  out = (uint16_t)(h * 60 + m);
  return true;
}

// ^[a-z0-9]([a-z0-9-]{0,22}[a-z0-9])?$ after lowering; `out` gets the lowered name.
bool parseName(const char *t, char (&out)[sizeof Settings::name]) {
  if (!t) return false;
  const size_t n = strlen(t);
  if (n == 0 || n >= sizeof out) return false;
  char low[sizeof out];
  for (size_t i = 0; i <= n; i++) low[i] = t[i] >= 'A' && t[i] <= 'Z' ? (char)(t[i] - 'A' + 'a') : t[i];
  for (size_t i = 0; i < n; i++) {
    const char c = low[i];
    const bool alnum = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    if (!alnum && !(c == '-' && i > 0 && i + 1 < n)) return false;
  }
  memcpy(out, low, n + 1);
  return true;
}

// Reads one value into `s`; false (field untouched) if it is missing or bad.
bool readRow(const Row &r, JsonVariantConst v, Settings &s) {
  switch (r.type) {
    case Type::Percent: {
      if (v.is<bool>() || !v.is<int>()) return false;
      const int n = v.as<int>();
      if (n < r.min || n > r.max) return false;
      s.*r.u8 = (uint8_t)n;
      return true;
    }
    case Type::Minutes: return parseMinutes(cleanString(v), s.*r.u16);
    case Type::Flag:
      if (!v.is<bool>()) return false;
      s.*r.flag = v.as<bool>();
      return true;
    case Type::Zone: {
      const int z = zoneIndex(cleanString(v));
      if (z < 0) return false;
      s.*r.u8 = (uint8_t)z;
      return true;
    }
    case Type::Name: return parseName(cleanString(v), s.name);
  }
  return false;
}

// Writes the field back in its stored form.
void writeRow(const Row &r, const Settings &s, JsonObject section) {
  switch (r.type) {
    case Type::Percent: section[r.key] = s.*r.u8; break;
    case Type::Minutes: {
      char t[8];
      const unsigned m = s.*r.u16 % 1440u;
      snprintf(t, sizeof t, "%02u:%02u", m / 60, m % 60);
      section[r.key] = (const char *)t;   // a pointer, so the text is copied
      break;
    }
    case Type::Flag: section[r.key] = s.*r.flag; break;
    case Type::Zone: {
      size_t n;
      section[r.key] = zones(n)[s.*r.u8].id;
      break;
    }
    case Type::Name: section[r.key] = (const char *)s.name; break;
  }
}

JsonObject sectionOf(JsonDocument &doc, const char *name) {
  JsonObject o = doc[name].as<JsonObject>();
  return o.isNull() ? doc[name].to<JsonObject>() : o;   // to<> replaces a value of the wrong kind
}

void merge(JsonObject dst, JsonObjectConst src) {
  for (JsonPairConst kv : src) {
    JsonObjectConst from = kv.value().as<JsonObjectConst>();
    JsonObject to = dst[kv.key()].as<JsonObject>();
    if (!from.isNull() && !to.isNull()) merge(to, from);
    else dst[kv.key()].set(kv.value());
  }
}

void setError(SettingsError &e, const char *section, const char *key, const char *msg) {
  snprintf(e.key, sizeof e.key, "%s%s%s", section, key[0] ? "." : "", key);
  snprintf(e.msg, sizeof e.msg, "%s", msg);
}

}  // namespace

void SettingsDoc::reset() {
  doc_.clear();
  doc_["v"] = VERSION;
  s_ = Settings();
  for (const Row &r : ROWS) writeRow(r, s_, sectionOf(doc_, r.section));
}

bool SettingsDoc::load(const char *json, size_t len) {
  JsonDocument in;
  if (!json || deserializeJson(in, json, len) || !in.is<JsonObject>()) {
    reset();
    return false;
  }
  if (!in["v"].is<int>() || in["v"].as<int>() < 1) in["v"] = VERSION;
  Settings s;
  for (const Row &r : ROWS) {
    readRow(r, in[r.section][r.key], s);   // a missing or bad value leaves the default
    writeRow(r, s, sectionOf(in, r.section));
  }
  if (in.overflowed() || measureJson(in) > SETTINGS_JSON_MAX) {   // keep what this version knows, drop the rest
    reset();
    for (const Row &r : ROWS) writeRow(r, s, sectionOf(doc_, r.section));
  } else {
    doc_ = std::move(in);
  }
  s_ = s;
  return true;
}

bool SettingsDoc::patch(const char *json, size_t len, SettingsError &err) {
  setError(err, "", "", "");
  JsonDocument in;
  if (!json || deserializeJson(in, json, len) || !in.is<JsonObject>()) {
    setError(err, "", "", "The board could not read that change.");
    return false;
  }
  in["v"] = doc_["v"];
  JsonDocument next(doc_);
  merge(next.as<JsonObject>(), in.as<JsonObjectConst>());
  Settings s;
  for (const Row &r : ROWS) {
    if (!next[r.section].is<JsonObject>()) {
      setError(err, r.section, "", "The board could not read that change.");
      return false;
    }
    if (!readRow(r, next[r.section][r.key], s)) {
      setError(err, r.section, r.key, r.msg);
      return false;
    }
    writeRow(r, s, next[r.section]);   // the stored form (a lowered name)
  }
  if (next.overflowed() || measureJson(next) > SETTINGS_JSON_MAX) {
    setError(err, "", "", "The board has no room for that change.");
    return false;
  }
  doc_ = std::move(next);
  s_ = s;
  return true;
}

size_t SettingsDoc::toJson(char *out, size_t n) const {
  const size_t len = measureJson(doc_);
  if (!out || len + 1 > n) return 0;
  return serializeJson(doc_, out, n);
}

ApplyResult settingsSave(SettingsDoc &running, const SettingsDoc &next, SettingsStore &store) {
  static char text[SETTINGS_JSON_MAX + 1], back[SETTINGS_JSON_MAX + 1];   // off the loop task's small stack
  if (!running.toJson(back, sizeof back) || !next.toJson(text, sizeof text)) return ApplyResult::SaveFailed;
  if (!strcmp(text, back)) return ApplyResult::Ok;
  if (store.write(text) && store.read(back, sizeof back) && !strcmp(text, back)) {
    running = next;
    return ApplyResult::Ok;
  }
  running.toJson(text, sizeof text);
  if (!store.read(back, sizeof back) || strcmp(text, back)) store.write(text);
  return ApplyResult::SaveFailed;
}
