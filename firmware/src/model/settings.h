#pragma once
// The owner's settings: one JSON document (design 5.4), validated from one table in settings.cpp. Portable: the NVS
// side is src/settings_store.*. Keys this version does not know are kept, so a rollback or an update loses nothing.
//
//   {"v":1,"brightness":{"day":90,"night":33,"dayStart":"07:00","nightStart":"22:00","stayBright":true},
//    "clock":{"tz":"America/New_York"},"system":{"name":"sports-board"}}
#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>

struct Settings {
  uint8_t dayPct = 90, nightPct = 33;                  // 10..100, percent of BRIGHTNESS_CAP
  uint16_t dayStartMin = 420, nightStartMin = 1320;    // minutes after local midnight
  bool stayBright = true;                              // day level while an early-starting game is live
  uint8_t zone = 0;                                    // index into zones()
  char name[25] = "sports-board";                      // http://<name>.local
};

struct SettingsError {
  char key[32];   // "brightness.day"; "" when no single setting is to blame
  char msg[96];   // plain English, shown on the settings page
};

constexpr size_t SETTINGS_JSON_MAX = 3000;   // characters, without the terminator. The NVS string limit is 4000.

class SettingsDoc {
 public:
  SettingsDoc() { reset(); }
  // Replaces everything. false: not a JSON object, the defaults are in use. A missing or bad key gets its own default.
  bool load(const char *json, size_t len);
  // Deep merge of a partial document. Any bad key, or a result over SETTINGS_JSON_MAX: false, `err` says why, nothing
  // changes. "v" is ignored: the version is the board's own.
  bool patch(const char *json, size_t len, SettingsError &err);
  void reset();
  // The whole document, NUL-terminated. Returns its length, 0 if `n` is too small.
  size_t toJson(char *out, size_t n) const;
  const Settings &get() const { return s_; }

 private:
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
