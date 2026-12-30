#include "settings_store.h"

#include <Arduino.h>
#include <Preferences.h>

#include <time.h>

#include <memory>
#include <new>

#include "console.h"
#include "health.h"
#include "model/brightness.h"
#include "model/localtime.h"
#include "net.h"

static const char NS[] = "cfg", KEY[] = "doc";
static SettingsDoc doc;
static BrightnessPreview preview;
static BrightnessHold hold;   // RAM only, never saved: a restart goes back to the schedule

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

// Room for a whole document while loading or printing it: too big for the stack, too rarely used for a static buffer.
constexpr size_t TEXT_SIZE = SETTINGS_JSON_MAX + 1;
static std::unique_ptr<char[]> textBuffer() { return std::unique_ptr<char[]>(new (std::nothrow) char[TEXT_SIZE]); }

static void applyZone() {
  setBoardZone(settings().zone);
  netApplyTimeZone();
}

void settingsBegin() {
  const auto text = textBuffer();
  if (!text || !store.read(text.get(), TEXT_SIZE)) Con.println("settings: none saved, using the defaults");
  else if (!doc.load(text.get(), strlen(text.get()))) Con.println("settings: the saved ones are unreadable, using the defaults");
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
  const auto text = textBuffer();
  Con.println(text && doc.toJson(text.get(), TEXT_SIZE) ? text.get() : "settings: no memory to print them");
}

void brightnessPreview(int pct) { preview.set(pct, millis()); }
bool brightnessPreviewActive(uint32_t nowMs, uint8_t &level) { return preview.active(nowMs, level); }

bool brightnessHoldSet(HoldMode mode) {
  if (!hold.start(mode, netClockPlausible() ? (int64_t)time(nullptr) : 0)) return false;
  preview.cancel();
  Con.println(mode == HoldMode::None    ? "brightness: back to the schedule"
              : mode == HoldMode::Night ? "brightness: night level held until the day start time"
                                        : "brightness: day level held until the night start time");
  return true;
}

const BrightnessHold *brightnessHold() { return healthSafeMode() ? nullptr : &hold; }
