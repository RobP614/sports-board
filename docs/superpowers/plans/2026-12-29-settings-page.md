# Settings Page Implementation Plan (design step 1)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A settings page on the board for brightness, time zone and board name, with the board otherwise unchanged and still on its three fixed teams.

**Architecture:** A portable settings model (validated JSON document) feeds a brightness schedule and a selectable US time zone. A thin NVS layer persists it. A portable API handler serves the page, which is compiled into the app image. Everything runs on the loop task.

**Tech Stack:** ESP32-S3 Arduino (PlatformIO), ArduinoJson 7.4.2, built-in WebServer, plain JavaScript, Unity native tests.

**Spec:** `docs/superpowers/specs/2026-12-29-team-picker-and-settings-design.md` (4.1-4.4, 4.7, 5.4). Teams (4.5, 5.1-5.3) and AHL (4.6) are later plans.

## Global Constraints

- Branch `settings-page` in `~/Documents/SportsBoard-settings`. Never edit `~/Documents/SportsBoard`, `Bills` or `ShackBoard`. No push, tag, deploy or flash.
- With default settings, every existing native test and golden frame passes unedited except for mechanical renames.
- `BRIGHTNESS_CAP` stays 90. Percent to panel value: `round(90 * pct / 100)`. Range 10..100.
- Defaults: day 90 (= 81), night 33 (= 30), day start `07:00`, night start `22:00`, stay bright on, zone `America/New_York`, name `sports-board`.
- LED text: B8 or B12 only, nothing one pixel wide, no `&`. `tools/mockups/check_bold.py` reports 0 violations.
- No new libraries. Portable code goes in `src/model/` with no Arduino headers. Settings and the panel are touched only by the loop task.
- Page copy is plain English for a non-technical owner. No team logos. No personal names in the repo (it is public).
- Commit per task. End messages with `Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>`.

## Review Focus

1. Power cut or a full NVS while saving: the old settings survive and the page says the save failed. (Task 3)
2. Day and night that cross midnight, are equal, or are swapped (day `22:00`, night `07:00`): always a defined level. (Task 2)
3. A zone change while a game card is showing: day, time, GAME DAY and countdown agree at once. (Task 1)
4. Two phones with the page open, or a stale page: a change to one setting never overwrites another. (Task 4: partial merge)
5. The board leaves WiFi with the page open: the page says so, puts the unsaved value back, and recovers by itself. (Task 5)

## Files

| File | Responsibility |
|---|---|
| `src/model/localtime.{h,cpp}` (replaces `eastern.*`) | Zone table, current zone, epoch to and from local time, day/time text |
| `src/model/settings.{h,cpp}` | Settings struct, validation, JSON document |
| `src/model/brightness.{h,cpp}` | Level from settings and time; fader |
| `src/model/settings_api.{h,cpp}` | `/api/*` request to reply, portable |
| `src/model/boot_button.{h,cpp}` | Short press versus hold |
| `src/settings_store.{h,cpp}` | NVS load and save |
| `src/webctl.cpp` | HTTP glue; settings page at `/`, command page at `/dev` |
| `data/{index.html,app.js,style.css}`, `webdev/` | The page; a mock board for trying it in a browser |
| `tools/gen_webassets*.py`, `src/gen/webassets_gen.*` | Embedding, copied from the Shack Board |

---

### Task 1: Selectable time zone

**Files:** create `src/model/localtime.{h,cpp}`; delete `src/model/eastern.{h,cpp}`; modify every caller (`cards`, `hockey`, `screens`, `phase`, `brightness`, `ota_policy`, `main`), `net.cpp` (`TZ_INFO`); test `test/test_native/test_localtime.cpp`.

**Produces:**
```cpp
struct ZoneInfo { const char *id; const char *posix; const char *label; int32_t stdOffsetS; bool dst; };
const ZoneInfo *zones(size_t &count);        // New_York, Chicago, Denver, Phoenix, Los_Angeles, Anchorage, Honolulu ("America/..", "Pacific/Honolulu")
int zoneIndex(const char *id);               // -1 if unknown
void setBoardZone(int index);                // std::atomic<uint8_t>; out of range is ignored
const ZoneInfo &boardZone();
LocalTime toLocal(int64_t epoch);            // same LocalTime struct as today
int64_t localToEpoch(int y, int mo, int d, int h, int mi, int s, int dayOffset = 0);
void formatDay(int64_t epoch, char *out, size_t n);    // "SUN 12/6"
void formatTime12(int64_t epoch, char *out, size_t n); // "8:00 PM"
void localizeBoard(BoardState &b);           // in board_merge.*
```
All seven zones use the US rule (2nd Sunday of March to 1st Sunday of November, 02:00 local) or no daylight time. The OTA task reads the zone too, hence the atomic index into a constant table.

`localizeBoard` rewrites each block's `nextDay`/`nextTime` from its epoch start. It leaves the relay's text alone when the epoch is 0 or the text is not a real time (`H:MM AM/PM`), so placeholders such as `TBD` survive. The main loop calls it on its own copy right after `relayGetBoard`, so a zone change shows at once; drawing code does not change.

- [ ] Write failing tests: every zone at noon UTC on 2026-01-15 and 2026-07-15; one second either side of 2026-03-08 02:00 and 2026-11-01 02:00 local in Eastern and Pacific; Phoenix and Honolulu never shift; `localToEpoch(toLocal(e)) == e` hourly through 2026 except the repeated fall hour; 2026-12-07T01:00Z formats `SUN 12/6` / `8:00 PM` Eastern and `SUN 12/6` / `5:00 PM` Pacific; `TBD` and epoch 0 keep the relay text; in Eastern, `localizeBoard` leaves every fixture in `test/fixtures` and `test/gen` unchanged.
- [ ] Add zone tests on existing logic: in Pacific, GAME DAY starts 08:00 Pacific, a final clears at 06:00 Pacific, `otaCheckDue` opens at 03:00 Pacific. Reset the zone to Eastern after each test.
- [ ] Run `pio test -e native`: the new tests fail to build.
- [ ] Implement, rename callers, apply the POSIX string on a zone change (`setenv`/`tzset`, and in `configTzTime`).
- [ ] Run `pio test -e native`: all pass. Commit.

### Task 2: Settings model and brightness schedule

**Files:** create `src/model/settings.{h,cpp}`; modify `src/model/brightness.{h,cpp}`, `include/config.h`; test `test/test_native/test_settings.cpp`.

**Produces:**
```cpp
struct Settings {
  uint8_t dayPct = 90, nightPct = 33;
  uint16_t dayStartMin = 420, nightStartMin = 1320;
  bool stayBright = true;
  uint8_t zone = 0;                 // index into zones()
  char name[25] = "sports-board";
};
struct SettingsError { char key[32]; char msg[96]; };
class SettingsDoc {
 public:
  bool load(const char *json, size_t len);           // false: not a JSON object, defaults in use. Bad key -> its default.
  bool patch(const char *json, size_t len, SettingsError &err);  // deep merge; any bad key: nothing changes
  void reset();
  size_t toJson(char *out, size_t n) const;          // the whole document, unknown keys kept; 0 if it does not fit
  const Settings &get() const;
};
constexpr size_t SETTINGS_JSON_MAX = 3000;           // NVS string limit is 4000
uint8_t pctToLevel(int pct);                         // clamps to 10..100 first
uint8_t brightnessFor(const Settings &s, const LocalTime &t, bool liveEarly);
uint8_t brightnessForEpoch(const Settings &s, int64_t epoch, bool liveEarly);
```
Document: `{"v":1,"brightness":{"day":90,"night":33,"dayStart":"07:00","nightStart":"22:00","stayBright":true},"clock":{"tz":"America/New_York"},"system":{"name":"sports-board"}}`. Validation comes from one table (key, type, range, message) so later milestones add rows. Name: `^[a-z0-9]([a-z0-9-]{0,22}[a-z0-9])?$`, upper case lowered. Times are strict 24-hour `HH:MM`.

Rules: day runs from `dayStart` up to `nightStart`, wrapping midnight; equal means day always. `liveEarly` gives the day level only when `stayBright`. Epoch 0 gives the day level. Night may be brighter than day (night-shift owners); remove that `static_assert`.

- [ ] Write failing tests: `pctToLevel` 90 to 81, 33 to 30, 100 to 90, 10 to 9, 0 to 9, 200 to 90; the default schedule equals the old rule for every minute of a day with `liveEarly` on and off; swapped, equal and midnight-crossing times; `stayBright` off during a live game; `load` of `""`, `[]`, truncated JSON, a wrong type and an out-of-range value; an unknown key and an unknown section survive load, patch, `toJson`; a patch with one bad and one good key changes nothing and names the bad key; a patch of `day` leaves `night` alone; a document that would exceed `SETTINGS_JSON_MAX` is refused.
- [ ] Run (fail), implement, run (all pass), commit.

### Task 3: Save, apply and preview on the board

**Files:** create `src/settings_store.{h,cpp}`; modify `src/main.cpp`, `src/net.cpp`, `src/health.cpp`; test in `test_settings.cpp`.

**Produces:**
```cpp
void settingsBegin();                       // before displayBegin: load NVS "cfg"/"doc", clamp, apply the zone
const Settings &settings();                 // compiled defaults while in safe mode
enum class ApplyResult : uint8_t { Ok, Invalid, SaveFailed };
ApplyResult settingsPatch(const char *json, size_t len, SettingsError &err);   // validate, save, then apply
ApplyResult settingsReset();
void brightnessPreview(int pct);            // panel shows this level for 5 s after the last call
```
- Save order: validate a copy, write NVS, read it back, then swap it in. Any failure leaves the running settings untouched. An unchanged document is not written.
- Preview: portable `class BrightnessPreview { void set(int pct, uint32_t nowMs); bool active(uint32_t nowMs, uint8_t &level) const; }` in `brightness.h`, applied in `applyAutoBrightness`. Calibration and the serial `+`/`-` override win over it.
- Clearing WiFi keeps the settings. Serial and `/dev` command `C` prints them; add it to the help and the web allow-list.

- [ ] Write failing tests for `BrightnessPreview` (active at 4999 ms, over at 5000 ms, a second call extends it, across `millis()` wrap) and for the save order with a fake store that fails to write or reads back something else.
- [ ] Run (fail), implement, run (all pass), build `pio run -e dev -e rob`, commit.

### Task 4: The board's API and page serving

**Files:** create `src/model/settings_api.{h,cpp}`, `tools/gen_webassets.py`, `tools/gen_webassets_pre.py`; modify `src/webctl.cpp`, `platformio.ini`, `src/net.*`; test `test/test_native/test_settings_api.cpp`.

**Contract (the page in Task 5 is built against this):**

| Request | Reply |
|---|---|
| `GET /api/settings` | 200, the document |
| `POST /api/settings` partial document | 200 with the whole document; 400 `{"error":msg,"key":"brightness.day"}`; 500 `{"error":msg}` when saving failed |
| `POST /api/settings/reset` | 200 with the document |
| `POST /api/brightness-preview` `{"pct":40}` | 204 |
| `POST /api/update-check` | 202 |
| `GET /api/status` | `{"version","channel","name","ip","rssi","uptimeS","safeMode","updating","time":epoch,"zones":[{"id","label"}]}` |
| `GET /api/frame` | 4096 bytes, 64x32 RGB565 little-endian, the last frame shown |

- Every POST needs `Content-Type: application/json`, else 415. This stops other web sites from posting to the board. Bodies over 3000 bytes get 413. Unknown `/api/` paths get 404 JSON.
- `/` serves the settings page (gzip, `Cache-Control: no-cache`). `/dev` serves today's command page; `/log` and `/cmd` stay as they are.
- A changed name restarts mDNS at once.
- In safe mode the page still works and `safeMode` is true.

- [ ] Write failing tests for `apiHandle` against a fake platform: each row above, wrong content type, oversized body, bad JSON, and two partial posts to different keys both sticking.
- [ ] Run (fail), implement, run (all pass), build `dev` and `rob`, commit.

### Task 5: The page

**Files:** create `data/index.html`, `data/app.js`, `data/style.css`, `webdev/index.html`, `webdev/mock-api.js`, `webdev/README.md`.

Follow the Shack Board's look (`~/Documents/ShackBoard/firmware/data`) and the sketch in design 4.1, without tabs and without the MY TEAMS section. Sections: live picture, BRIGHTNESS, CLOCK, ABOUT.

- Each control saves on release or change by posting only its own key. While saving it is marked; a refusal restores the old value and shows the board's message.
- Dragging a slider calls the preview at most every 150 ms, then posts on release. The label shows the percent.
- The time zone list comes from `/api/status`. The page shows the board's current local time beside it.
- A new name is saved with a button, then the page shows the new address as a link.
- "Check for update" and "Reset settings" (with an "Are you sure?" step). Reset text: teams are not affected.
- If the board stops answering, show a banner, keep trying every 5 s, and clear it by itself. Pause polling when the tab is hidden.
- Works at 360 px wide; every control has a label; touch targets are at least 44 px.
- The mock board implements the Task 4 contract in the browser, including a refused save, a failed save and an offline mode switched by the query string.

- [ ] Build it; open `webdev/index.html` through a local server; check every item above at 375 px and 1280 px wide with no console errors.
- [ ] Commit.

### Task 6: Address screen on a short BOOT press

**Files:** create `src/model/boot_button.{h,cpp}`; modify `src/net.*`, `src/main.cpp`, `src/render/screens.*`, `tools/mockups/hockey.py` (system screens), `firmware/tools/gen_expected.py`; mockups `assets/mockups/raw/sys_address.png`, `sys_address_long.png`, `sys_address_nowifi.png` and their `led/` copies; tests in `test_main.cpp`.

**Produces:** `class BootButton { enum class Event { None, Short, Hold }; Event update(bool down, uint32_t nowMs); }`; `void screenAddress(Frame &f, const char *ip)`.

- Short is released after 30 ms and before 1000 ms. Hold fires once at `BOOT_HOLD_MS` (5000). Between the two: nothing.
- Screen: `SETUP AT` title in the style of `sys_wifi.png`, then the address split after the second dot (`192.168.` / `100.100`), both B8 YELLOW, centered. No address: `NO WIFI`.
- Shown for 20 s on a short press (a second press closes it), and for 60 s after the first join. The setup portal restarts the board right after a first join, so the "show it once" mark is kept in NVS (set with `storeVerified`, cleared when shown).
- Never over a celebration or the UPDATING screen: it waits. A celebration that starts while it shows takes the screen, and the timer keeps running.

- [ ] Write failing tests for `BootButton` (bounce, 999 ms, 1000 ms, 4999 ms, 5000 ms, held on) and golden frames for `192.168.100.100`, `10.0.0.7` and no address.
- [ ] Run (fail), implement, run (all pass), run `check_bold.py` (0 violations), commit.

### Task 7: Documentation and full check

- [ ] Update `docs/SPEC.md` (brightness, time zone, page, address screen, storage) and `firmware/README.md` (commands, trying the page in a browser).
- [ ] Run `pio test -e native`, `pio run -e dev -e rob`, `python3 -B tools/mockups/check_bold.py`; record the counts and image sizes in the commit message. Commit.

**Then stop.** The owner sees the page and the address screen before anything goes on the board.
