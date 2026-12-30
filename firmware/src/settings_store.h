#pragma once
// The owner's settings on the board: NVS (namespace "cfg", key "doc") around model/settings.*, the Amerks unlock (namespace
// "bb", key "ahl", not a setting: a reset keeps it) and the upgrade from the fixed team list (model/upgrade.*).
// Loop task only.
#include <stddef.h>
#include <stdint.h>

#include "model/brightness.h"
#include "model/settings.h"

// setup(), after healthBegin and before displayBegin and the event queue: load, upgrade, apply the zone.
void settingsBegin();
// What the board runs on: the compiled defaults while in safe mode, except for the teams, which stay the saved ones.
const Settings &settings();
bool settingsAhlUnlocked();                 // the Amerks may be added to the team list
void settingsToggleAhl();                   // serial `Y`
// The saved document (also in safe mode), NUL-terminated. Returns its length, 0 if `n` is too small.
size_t settingsJson(char *out, size_t n);
// Validate, save, then apply. On Invalid `err` names the setting; on SaveFailed the old settings stay in use.
ApplyResult settingsPatch(const char *json, size_t len, SettingsError &err);
ApplyResult settingsReset();                // back to the defaults
void settingsSafeModeEnded();               // the saved settings count again
void settingsPrint();                       // serial / web `C` (without the place: it is never logged)

void brightnessPreview(int pct);            // the panel shows this level for 5 s after the last call
bool brightnessPreviewActive(uint32_t nowMs, uint8_t &level);

// "Use this now" (model/brightness.h). RAM only: after a restart the board is back on the schedule.
bool brightnessHoldSet(HoldMode mode);       // false: the clock is not set yet
const BrightnessHold *brightnessHold();      // nullptr in safe mode, which ignores a hold
