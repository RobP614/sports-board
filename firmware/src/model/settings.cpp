#include "settings.h"

#include <math.h>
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
  char (Settings::*text)[25];        // Name
  const char *msg;
};

const char MSG_PCT[] = "Brightness must be a whole number from 10 to 100.";
const char MSG_VOL[] = "Volume must be a whole number from 10 to 100.";
const char MSG_TIME[] = "Enter the time as HH:MM, from 00:00 to 23:59.";
const char MSG_FLAG[] = "This setting can only be on or off.";
const char MSG_ZONE[] = "Pick a time zone from the list.";
const char MSG_NAME[] = "Use 1 to 24 letters, numbers and dashes. A dash cannot be first or last.";
const char MSG_READ[] = "The board could not read that change.";
const char MSG_THEME[] = "Pick page colors from the list.";
const char MSG_ZIP[] = "Enter a 5-digit ZIP code.";
// The page's mock (firmware/webdev/mock-api.js) has the same texts.
const char MSG_MANY[] = "The board can follow up to 6 teams.";
const char MSG_TWICE[] = "That team is on the list twice.";
const char MSG_UNKNOWN[] = "The board does not know that team.";
const char MSG_LOCKED[] = "The Rochester Americans are not offered on this board.";
static_assert(MAX_TEAMS == 6, "MSG_MANY names the number");

const Row ROWS[] = {
    {"brightness", "day", Type::Percent, 10, 100, &Settings::dayPct, nullptr, nullptr, nullptr, MSG_PCT},
    {"brightness", "night", Type::Percent, 10, 100, &Settings::nightPct, nullptr, nullptr, nullptr, MSG_PCT},
    {"brightness", "dayStart", Type::Minutes, 0, 0, nullptr, &Settings::dayStartMin, nullptr, nullptr, MSG_TIME},
    {"brightness", "nightStart", Type::Minutes, 0, 0, nullptr, &Settings::nightStartMin, nullptr, nullptr, MSG_TIME},
    {"brightness", "stayBright", Type::Flag, 0, 0, nullptr, nullptr, &Settings::stayBright, nullptr, MSG_FLAG},
    {"clock", "tz", Type::Zone, 0, 0, &Settings::zone, nullptr, nullptr, nullptr, MSG_ZONE},
    {"system", "name", Type::Name, 0, 0, nullptr, nullptr, nullptr, &Settings::name, MSG_NAME},
    {"page", "theme", Type::Name, 0, 0, nullptr, nullptr, nullptr, &Settings::theme, MSG_THEME},
    {"weather", "show", Type::Flag, 0, 0, nullptr, nullptr, &Settings::weatherShow, nullptr, MSG_FLAG},
    {"sky", "show", Type::Flag, 0, 0, nullptr, nullptr, &Settings::skyShow, nullptr, MSG_FLAG},
    {"alerts", "show", Type::Flag, 0, 0, nullptr, nullptr, &Settings::alertsShow, nullptr, MSG_FLAG},
    {"sound", "on", Type::Flag, 0, 0, nullptr, nullptr, &Settings::soundOn, nullptr, MSG_FLAG},
    {"sound", "vol", Type::Percent, 10, 100, &Settings::soundVol, nullptr, nullptr, nullptr, MSG_VOL},
    {"sound", "quietStart", Type::Minutes, 0, 0, nullptr, &Settings::quietStartMin, nullptr, nullptr, MSG_TIME},
    {"sound", "quietEnd", Type::Minutes, 0, 0, nullptr, &Settings::quietEndMin, nullptr, nullptr, MSG_TIME},
    {"sound", "own", Type::Flag, 0, 0, nullptr, nullptr, &Settings::soundOwn, nullptr, MSG_FLAG},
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
    case Type::Name: return parseName(cleanString(v), s.*r.text);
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
    case Type::Name: section[r.key] = (const char *)(s.*r.text); break;
  }
}

JsonObject sectionOf(JsonDocument &doc, const char *name) {
  JsonObject o = doc[name].as<JsonObject>();
  return o.isNull() ? doc[name].to<JsonObject>() : o;   // to<> replaces a value of the wrong kind
}

// ------------------------------------------------------------------ place
// Degrees within +-max, as hundredths.
bool readDegrees(JsonVariantConst v, double max, int16_t &out) {
  if (v.is<bool>() || !v.is<double>()) return false;
  const double d = v.as<double>();
  if (!(d >= -max && d <= max)) return false;
  out = (int16_t)lround(d * 100);
  return true;
}

// The whole group or nothing: all four keys, valid. With zip "" the other three do not matter: they are the defaults.
bool readPlace(JsonVariantConst v, Place &out) {
  const char *zip = cleanString(v["zip"]);
  if (!zip || v["name"].isUnbound() || v["lat"].isUnbound() || v["lon"].isUnbound()) return false;
  Place p;
  if (zip[0]) {
    if (strlen(zip) != 5 || strspn(zip, "0123456789") != 5) return false;
    const char *name = cleanString(v["name"]);
    const size_t n = name ? strlen(name) : 0;
    if (n == 0 || n >= sizeof p.name) return false;
    for (size_t i = 0; i < n; i++)
      if (name[i] < ' ' || name[i] > '~') return false;   // printable ASCII (a high byte is negative or above '~')
    if (!readDegrees(v["lat"], 90, p.lat) || !readDegrees(v["lon"], 180, p.lon)) return false;
    memcpy(p.zip, zip, sizeof p.zip);
    memcpy(p.name, name, n + 1);
  }
  out = p;
  return true;
}

// The four keys in their stored form (a pointer, so the texts are copied).
void writePlace(const Place &p, JsonObject o) {
  o["zip"] = (const char *)p.zip;
  o["name"] = (const char *)p.name;
  o["lat"] = p.lat / 100.0;
  o["lon"] = p.lon / 100.0;
}

void merge(JsonObject dst, JsonObjectConst src) {
  for (JsonPairConst kv : src) {
    JsonObjectConst from = kv.value().as<JsonObjectConst>();
    JsonObject to = dst[kv.key()].as<JsonObject>();
    if (!from.isNull() && !to.isNull()) merge(to, from);
    else dst[kv.key()].set(kv.value());
  }
}

// ------------------------------------------------------------------ teams.list
bool listHas(JsonArrayConst list, const char *id) {
  for (JsonVariantConst e : list) {
    const char *other = cleanString(e["id"]);
    if (other && !strcmp(other, id)) return true;
  }
  return false;
}

// One entry in its stored form: {"id","on"} and whatever else it holds. A missing or bad "on" is on.
void addEntry(JsonArray out, JsonObjectConst in) {
  JsonObject e = out.add<JsonObject>();
  e["id"] = in["id"];
  e["on"] = in["on"].is<bool>() ? in["on"].as<bool>() : true;
  for (JsonPairConst kv : in)
    if (strcmp(kv.key().c_str(), "id") && strcmp(kv.key().c_str(), "on")) e[kv.key()] = kv.value();
}

// Rewrites teams.list from `from` in the stored form: entries without a usable id, repeats and everything past MAX_TEAMS
// are dropped. Ids this version does not know stay.
void storeTeams(JsonDocument &doc, JsonVariantConst from) {
  JsonDocument copy;   // `from` may be the list being rewritten
  copy.set(from);
  JsonArray out = sectionOf(doc, "teams")["list"].to<JsonArray>();
  for (JsonVariantConst v : copy.as<JsonArrayConst>()) {
    const char *id = cleanString(v["id"]);
    if (!id || !id[0] || strlen(id) > TEAM_ID_MAX) continue;
    if (out.size() < MAX_TEAMS && !listHas(out, id)) addEntry(out, v.as<JsonObjectConst>());
  }
}

// The stored list's known teams into `s`.
void readTeams(JsonArrayConst list, Settings &s) {
  s.teamCount = 0;
  s.active = TeamList();
  for (JsonVariantConst e : list) {
    const char *id = cleanString(e["id"]);
    const Team t = id ? teamById(id) : Team::None;
    if (!isTeam(t) || s.teamCount >= MAX_TEAMS) continue;
    const bool on = e["on"].as<bool>();
    s.teams[s.teamCount++] = {t, on};
    if (on) s.active.add(t);
  }
}

// Why a new list is refused; nullptr if it is fine. An id that is saved already is always accepted: a newer version's team
// (after a rollback) and the Amerks on a locked board must not stop every other change to the list.
const char *teamsRefusal(JsonVariantConst list, JsonArrayConst saved, bool mayAddAhl) {
  if (!list.is<JsonArrayConst>()) return MSG_READ;
  if (list.size() > MAX_TEAMS) return MSG_MANY;
  const char *seen[MAX_TEAMS];
  int n = 0;
  for (JsonVariantConst e : list.as<JsonArrayConst>()) {
    const char *id = e.is<JsonObjectConst>() ? cleanString(e["id"]) : nullptr;
    const JsonVariantConst on = e["on"];
    if (!id || !id[0] || (!on.isUnbound() && !on.is<bool>())) return MSG_READ;
    for (int i = 0; i < n; i++)
      if (!strcmp(seen[i], id)) return MSG_TWICE;
    seen[n++] = id;
    if (listHas(saved, id)) continue;
    const Team t = teamById(id);
    if (!isTeam(t)) return MSG_UNKNOWN;
    if (isLeague(t, League::Ahl) && !mayAddAhl) return MSG_LOCKED;
  }
  return nullptr;
}

void setError(SettingsError &e, const char *section, const char *key, const char *msg) {
  snprintf(e.key, sizeof e.key, "%s%s%s", section, key[0] ? "." : "", key);
  snprintf(e.msg, sizeof e.msg, "%s", msg);
}

}  // namespace

Settings safeModeSettings(const Settings &saved) {
  Settings s;
  for (int i = 0; i < saved.teamCount; i++) s.teams[i] = saved.teams[i];
  s.teamCount = saved.teamCount;
  s.active = saved.active;
  return s;
}

void SettingsDoc::reset() {
  doc_.clear();
  doc_["v"] = VERSION;
  s_ = Settings();
  for (const Row &r : ROWS) writeRow(r, s_, sectionOf(doc_, r.section));
  writePlace(s_.place, sectionOf(doc_, "place"));
  storeTeams(doc_, JsonVariantConst());
}

void SettingsDoc::adopt(JsonDocument &in, const Settings &s) {
  if (in.overflowed() || measureJson(in) > SETTINGS_JSON_MAX) {   // keep what this version knows, drop the rest
    reset();
    for (const Row &r : ROWS) writeRow(r, s, sectionOf(doc_, r.section));
    writePlace(s.place, sectionOf(doc_, "place"));
    JsonArray out = doc_["teams"]["list"];
    for (JsonVariantConst e : in["teams"]["list"].as<JsonArrayConst>()) {
      JsonObject o = out.add<JsonObject>();
      o["id"] = e["id"];
      o["on"] = e["on"];
    }
  } else {
    doc_ = std::move(in);
  }
  s_ = s;
}

void SettingsDoc::setTeams(const TeamList &list) {
  JsonDocument next(doc_);
  JsonArray out = sectionOf(next, "teams")["list"].to<JsonArray>();
  for (Team t : list) {
    JsonObject e = out.add<JsonObject>();
    e["id"] = catalog(t).id;
    e["on"] = true;
  }
  Settings s = s_;
  readTeams(out, s);
  adopt(next, s);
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
  readPlace(in["place"], s.place);   // a damaged one stays none
  writePlace(s.place, sectionOf(in, "place"));
  storeTeams(in, in["teams"]["list"]);
  readTeams(in["teams"]["list"], s);
  adopt(in, s);
  return true;
}

bool SettingsDoc::patch(const char *json, size_t len, SettingsError &err, bool mayAddAhl) {
  setError(err, "", "", "");
  JsonDocument in;
  if (!json || deserializeJson(in, json, len) || !in.is<JsonObject>()) {
    setError(err, "", "", MSG_READ);
    return false;
  }
  in["v"] = doc_["v"];
  JsonDocument next(doc_);
  merge(next.as<JsonObject>(), in.as<JsonObjectConst>());
  Settings s;
  for (const Row &r : ROWS) {
    if (!next[r.section].is<JsonObject>()) {
      setError(err, r.section, "", MSG_READ);
      return false;
    }
    if (!readRow(r, next[r.section][r.key], s)) {
      setError(err, r.section, r.key, r.msg);
      return false;
    }
    writeRow(r, s, next[r.section]);   // the stored form (a lowered name)
  }
  // The place is held to its rule by what the patch itself says: merged with the saved one, half a place would pass.
  const JsonVariantConst place = in["place"];
  if (!readPlace(place.isUnbound() ? JsonVariantConst(next["place"]) : place, s.place)) {
    setError(err, "place", "zip", MSG_ZIP);
    return false;
  }
  writePlace(s.place, sectionOf(next, "place"));
  // Only a patch that names the list is held to its rules; otherwise the saved one stays as it is.
  const JsonVariantConst teams = in["teams"];
  if (!teams.isUnbound() && (!teams.is<JsonObjectConst>() || !teams["list"].isUnbound())) {
    const char *why = teamsRefusal(next["teams"]["list"], doc_["teams"]["list"].as<JsonArrayConst>(), mayAddAhl);
    if (why) {
      setError(err, "teams", "list", why);
      return false;
    }
    storeTeams(next, next["teams"]["list"]);
  }
  readTeams(next["teams"]["list"], s);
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

size_t SettingsDoc::toLog(char *out, size_t n) const {
  JsonDocument d(doc_);
  d["place"] = s_.place.zip[0] ? "set" : "none";
  const size_t len = measureJson(d);
  if (d.overflowed() || !out || len + 1 > n) return 0;
  return serializeJson(d, out, n);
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
