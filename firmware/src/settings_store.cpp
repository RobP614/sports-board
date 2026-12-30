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
#include "model/upgrade.h"
#include "net.h"

static const char NS[] = "cfg", KEY[] = "doc";
static const char BB_NS[] = "bb", AHL_KEY[] = "ahl";   // "bb" also holds the event ids of the fixed team list
static SettingsDoc doc;
static Upgrade upgrade;
static bool ahlUnlocked = false;
static BrightnessPreview preview;
static BrightnessHold hold;   // RAM only, never saved: a restart goes back to the schedule

namespace {
// nvs_set_str adds the new value before it drops the old one, so a power cut leaves one of the two.
// Every namespace is opened read-write: opening a missing one read-only logs an error. isKey: so does a missing key.
class NvsStore : public UpgradeStore {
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
    if (!p.begin(NS, false)) return false;
    const size_t n = p.isKey(KEY) ? p.getString(KEY, out, size) : 0;   // counts the terminator
    p.end();
    return n > 0;
  }
  bool copyEventId(const char *oldKey, const char *teamId) override {
    Preferences from, to;
    if (!from.begin(BB_NS, false) || !to.begin(EVENT_ID_NS, false)) return false;
    if (to.isKey(teamId)) return true;
    const String id = from.getString(oldKey, "");
    to.putString(teamId, id);   // returns the length, so an empty id is checked by reading it back
    return to.isKey(teamId) && to.getString(teamId, "") == id;
  }
  bool unlockAhl() override { return setAhl(true); }

  bool setAhl(bool on) {
    Preferences p;
    return p.begin(BB_NS, false) && p.putBool(AHL_KEY, on) == 1;
  }
  bool ahl() {
    Preferences p;
    return p.begin(BB_NS, false) && p.isKey(AHL_KEY) && p.getBool(AHL_KEY, false);
  }
  unsigned oldEventIds() {   // as upgradeDue takes them
    Preferences p;
    unsigned found = 0;
    if (p.begin(BB_NS, false))
      for (int i = 0; i < OLD_EVENT_IDS_N; i++)
        if (p.isKey(OLD_EVENT_IDS[i].key)) found |= 1u << i;
    return found;
  }
};
NvsStore store;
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
  const bool have = text && store.read(text.get(), TEXT_SIZE);
  if (!have) Con.println("settings: none saved, using the defaults");
  else if (!doc.load(text.get(), strlen(text.get()))) Con.println("settings: the saved ones are unreadable, using the defaults");
  ahlUnlocked = store.ahl();
  if (text) {   // without the buffer the saved document is unknown, not absent: nothing may be written over it
    const Upgrade::Result r = upgrade.run(doc, have ? text.get() : nullptr, store.oldEventIds(), store);
    if (r != Upgrade::Result::NotDue) {
      ahlUnlocked = true;
      Con.println(r == Upgrade::Result::Saved
                      ? "settings: updated from the fixed teams: ahl.roc, nfl.buf, nhl.buf"
                      : "settings: the update from the fixed teams is NOT SAVED; using them, trying again at the next start");
    }
  }
  applyZone();
}

const Settings &settings() {
  if (!healthSafeMode()) return doc.get();
  static Settings safe;
  safe = safeModeSettings(doc.get());
  return safe;
}

bool settingsAhlUnlocked() { return ahlUnlocked; }

void settingsToggleAhl() {
  const bool on = !ahlUnlocked;
  if (!store.setAhl(on)) {
    Con.println("amerks: SAVE FAILED, nothing changed");
    return;
  }
  ahlUnlocked = on;
  upgrade.forgetUnlock();
  Con.println(on ? "amerks: unlocked, the settings page now offers the Rochester Americans"
                 : "amerks: locked, the settings page no longer offers them (a saved entry stays)");
}

size_t settingsJson(char *out, size_t n) { return doc.toJson(out, n); }

static ApplyResult saveAndApply(const SettingsDoc &next) {
  upgrade.finishKeys(store);   // a failed upgrade: what it still owes goes first, this save marks it as done
  const ApplyResult r = settingsSave(doc, next, store);
  if (r == ApplyResult::Ok) applyZone();
  Con.println(r == ApplyResult::Ok ? "settings: saved" : "settings: SAVE FAILED, keeping the old ones");
  return r;
}

ApplyResult settingsPatch(const char *json, size_t len, SettingsError &err) {
  SettingsDoc next(doc);
  if (!next.patch(json, len, err, ahlUnlocked)) {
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
