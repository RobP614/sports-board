#pragma once
// The owner's settings: one JSON document (design 5.4), validated from one table in settings.cpp. Portable: the NVS
// side is src/settings_store.*. Keys this version does not know are kept, so a rollback or an update loses nothing.
//
//   {"v":1,"brightness":{"day":90,"night":33,"dayStart":"07:00","nightStart":"22:00","stayBright":true},
//    "clock":{"tz":"America/New_York"},"system":{"name":"sports-board"},
//    "page":{"theme":"black-orange"},"weather":{"show":true},"sky":{"show":true},"alerts":{"show":true},
//    "sound":{"on":false,"vol":40,"quietStart":"22:00","quietEnd":"08:00","own":true},
//    "place":{"zip":"10001","name":"New York, NY","lat":40.71,"lon":-74.01},"teams":{"list":[{"id":"nhl.chi","on":true}]}}
//
// "place" (the ZIP code of the weather, sun and moon) changes only as a whole, all four keys at once; zip "" = none.
//
// teams.list is the picked teams in priority order, at most MAX_TEAMS. An id this version does not know (saved by a newer
// one, before a rollback) stays in the document in its place and is never shown.
#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>

#include "team_map.h"

struct TeamPick {
  Team team = Team::None;
  bool on = true;
};

// Where the weather, sun, moon and weather alerts are for: a 5-digit US ZIP code, the town the settings page found for
// it, and where that is, in hundredths of a degree. zip "" = no place, and then the rest is empty too. Never printed to the board's log.
struct Place {
  char zip[6] = "";
  char name[41] = "";
  int16_t lat = 0, lon = 0;
};

struct Settings {
  uint8_t dayPct = 90, nightPct = 33;                  // 10..100, percent of BRIGHTNESS_CAP
  uint16_t dayStartMin = 420, nightStartMin = 1320;    // minutes after local midnight
  bool stayBright = true;                              // day level while an early-starting game is live
  uint8_t zone = 0;                                    // index into zones()
  char name[25] = "sports-board";                      // http://<name>.local
  char theme[25] = "black-orange";                     // the settings page's colors; the page knows the list
  bool weatherShow = true;                             // weather.show: the weather cards between games
  bool skyShow = true;                                 // sky.show: the sun and moon card between games
  bool alertsShow = true;                              // alerts.show: National Weather Service alerts
  bool soundOn = false;                                // off until the owner asks: it needs a speaker on the board
  uint8_t soundVol = 40;                               // 10..100
  bool soundOwn = true;                                // the board's own sounds (own_sound.h), where it has any
  uint16_t quietStartMin = 1320, quietEndMin = 480;    // no sounds in between; not the brightness schedule
  Place place;
  TeamPick teams[MAX_TEAMS];                           // the saved list's teams this version knows, in its order
  uint8_t teamCount = 0;
  TeamList active;                                     // those of them that are switched on
};

// What the board runs on in safe mode: the compiled defaults, but it keeps following the saved teams.
Settings safeModeSettings(const Settings &saved);

struct SettingsError {
  char key[32];   // "brightness.day"; "" when no single setting is to blame
  char msg[96];   // plain English, shown on the settings page
};

constexpr size_t SETTINGS_JSON_MAX = 3000;   // characters, without the terminator. The NVS string limit is 4000.
constexpr size_t TEAM_ID_MAX = 15;           // the longest team id kept: it is also an NVS key (model/upgrade.h)

class SettingsDoc {
 public:
  SettingsDoc() { reset(); }
  // Replaces everything. false: not a JSON object, the defaults are in use. A missing or bad key gets its own default.
  bool load(const char *json, size_t len);
  // Deep merge of a partial document. Any bad key, or a result over SETTINGS_JSON_MAX: false, `err` says why, nothing
  // changes. "v" is ignored: the version is the board's own. A teams.list replaces the whole list; `mayAddAhl` = an AHL
  // team that is not saved yet may be put on it.
  bool patch(const char *json, size_t len, SettingsError &err, bool mayAddAhl = false);
  // Replaces the team list with these, all on (the upgrade).
  void setTeams(const TeamList &list);
  void reset();
  // The whole document, NUL-terminated. Returns its length, 0 if `n` is too small.
  size_t toJson(char *out, size_t n) const;
  // The same for the board's log: "place" only says "set" or "none".
  size_t toLog(char *out, size_t n) const;
  const Settings &get() const { return s_; }

 private:
  // Makes `in` the document. One over SETTINGS_JSON_MAX is cut down to what this version knows.
  void adopt(JsonDocument &in, const Settings &s);

  JsonDocument doc_;
  Settings s_;
};

// Where the document is kept (NVS on the board, a fake in the tests). Both directions are NUL-terminated text.
class SettingsStore {
 public:
  virtual ~SettingsStore() {}
  virtual bool write(const char *json) = 0;      // false: not stored
  virtual bool read(char *out, size_t n) = 0;    // false: nothing there, or it does not fit
};

enum class ApplyResult : uint8_t { Ok, Invalid, SaveFailed };

// Stores `next`, reads it back, and only then makes it the running document. On any failure `running` is untouched and
// the store gets the running document back if it holds anything else, so a restart comes up the same. A document equal
// to the running one is not written. Loop task only (static buffers).
ApplyResult settingsSave(SettingsDoc &running, const SettingsDoc &next, SettingsStore &store);
