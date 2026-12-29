#include "settings_store.h"

#include <Arduino.h>
#include <Preferences.h>

#include "console.h"
#include "health.h"
#include "model/brightness.h"
#include "model/localtime.h"
#include "net.h"

static const char NS[] = "cfg", KEY[] = "doc";
static char textBuf[SETTINGS_JSON_MAX + 1];   // load and print (loop task only)
static SettingsDoc doc;
static BrightnessPreview preview;

namespace {
// nvs_set_str adds the new value before it drops the old one, so a power cut leaves one of the two.
class NvsSettingsStore : public SettingsStore {
 public:
  bool write(const char *json) override {
    Preferences p;
    if (!p.begin(NS, false)) return false;
    const size_t n = p.putString(KEY, json);
    p.end();
    return n == strlen(json);
  }
  bool read(char *out, size_t size) override {
    Preferences p;
    if (!p.begin(NS, false)) return false;   // read-write: opening a missing namespace read-only logs an error
    const size_t n = p.isKey(KEY) ? p.getString(KEY, out, size) : 0;   // counts the terminator
    p.end();
    return n > 0;
  }
};
NvsSettingsStore store;
}  // namespace

static void applyZone() {
  setBoardZone(settings().zone);
  netApplyTimeZone();
}

void settingsBegin() {
  if (!store.read(textBuf, sizeof textBuf)) Con.println("settings: none saved, using the defaults");
  else if (!doc.load(textBuf, strlen(textBuf))) Con.println("settings: the saved ones are unreadable, using the defaults");
  applyZone();
}

const Settings &settings() {
  static const Settings DEFAULTS;
  return healthSafeMode() ? DEFAULTS : doc.get();
}

size_t settingsJson(char *out, size_t n) { return doc.toJson(out, n); }

static ApplyResult saveAndApply(const SettingsDoc &next) {
  const ApplyResult r = settingsSave(doc, next, store);
  if (r == ApplyResult::Ok) applyZone();
  Con.println(r == ApplyResult::Ok ? "settings: saved" : "settings: SAVE FAILED, keeping the old ones");
  return r;
}

ApplyResult settingsPatch(const char *json, size_t len, SettingsError &err) {
  SettingsDoc next(doc);
  if (!next.patch(json, len, err)) {
    Con.printf("settings: refused %s: %s\n", err.key[0] ? err.key : "(document)", err.msg);
    return ApplyResult::Invalid;
  }
  return saveAndApply(next);
}

ApplyResult settingsReset() { return saveAndApply(SettingsDoc()); }

void settingsSafeModeEnded() { applyZone(); }

void settingsPrint() {
  if (healthSafeMode()) Con.println("safe mode: the defaults are in use, not these");
  Con.println(doc.toJson(textBuf, sizeof textBuf) ? textBuf : "settings: do not fit the buffer");
}

void brightnessPreview(int pct) { preview.set(pct, millis()); }
bool brightnessPreviewActive(uint32_t nowMs, uint8_t &level) { return preview.active(nowMs, level); }
