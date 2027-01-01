# Sports Board firmware

ESP32-S3 firmware for the 64x32 Sports Board. It started as a copy of the Bills Board firmware
(renamed: WiFi SSID `SPORTS-BOARD`, hostname `sports-board`, relay `sports-board-relay`); the Bills
screens, event animations, OTA, watchdog and safe mode came with it. It shows up to six teams from the catalog, picked
on its settings page, polled from the relay's `/v2/board`.

PlatformIO, Arduino framework (pioarduino platform), ESP32-S3 (Waveshare ESP32-S3-RGB-Matrix, N32R16:
32 MB OPI flash, 16 MB OPI PSRAM).

## Environments
| Env | Purpose |
| --- | --- |
| `dev` | Bench board: OTA channel `beta`, serial dev tools (`BB_DEV_TOOLS=1`) |
| `rob` | Rob's board: OTA channel `stable` |
| `demo` | Boots straight into the demo loop (every screen and animation, no network). A dev-style build (`-DBB_DEMO=1`, channel `beta`); never flash it to the stable board |
| `native` | Host unit tests (portable renderer, fonts, parser, policies) |
| `mockview` | Phase 0 panel mock viewer (builds only `src/mockview.cpp`) |

## Build, test, flash
    cd firmware
    pio test -e native          # host tests, no hardware
    pio run -e dev              # build (dev is the default env)
    pio run -e rob              # build the stable-channel firmware
    pio run -e demo             # build the demo loop (no network needed)
    pio run -e dev -t upload    # flash (plug the Mac into the USB-C port labelled USB)
    pio device monitor          # serial at 115200 (Ctrl-C to quit)

The first build downloads the toolchain (a few minutes).

If upload fails ("No serial data received" / port missing), put the chip in download mode: hold **BOOT**,
tap **RESET**, release **BOOT**, then run the upload again. Tap RESET afterwards to run.

`BB_VERSION=1.2.3 pio run -e dev` sets the firmware version (`tools/version.py`); otherwise `LOCAL_VERSION` is used.

### Host tests (`pio test -e native`)
Run on the Mac with no hardware. They cover the pixel-exact screens and animations against the mockups, the relay
JSON parser, the event player, and the portable policies (OTA, SemVer, brightness, crash guard, soak stats).
The `native` env compiles only `src/gen`, `src/render` and `src/model`.

## Generated files (run with Pillow, from the repo root or anywhere)
- `python3 firmware/tools/gen_fonts.py`    -> `src/gen/fonts_gen.*` (from `tools/mockups/font_big.py`, `fonts.py`)
- `python3 tools/catalog/gen_catalog.py`   -> `src/gen/catalog_gen.*` and `data/teams.json` (from `catalog/teams.json`;
  also the relay's table). Needs no Pillow; `--check` fails when one is out of date, and the release workflow runs it
- `python3 firmware/tools/gen_sounds.py`   -> `src/gen/sounds_gen.*`, `test/gen/sound_cases.h` (from `assets/sounds/`)
- `python3 firmware/tools/gen_anims.py`    -> `src/gen/anims_gen.*` (from `tools/mockups/render.py`, `hockey.py`) and
  `src/gen/hockey_anims_gen.*` (goal and win of every hockey team in the catalog); rerun after editing `render.py`,
  `hockey.py` or a team's lettering or colors, then rerun `gen_expected.py` and `pio test -e native`
- `python3 firmware/tools/gen_expected.py` -> `test/gen/*` (golden frames from `assets/mockups/raw/`: Bills in `bills/`,
  system screens from `sys_wifi.png` / `sys_safe.png`; parser cases from `relay/test/fixtures/cases`)
- `src/gen/mock_frames.h` is produced by `tools/mockups/export_frames.py` for the `mockview` env.

## Mock viewer (`pio run -e mockview -t upload`)
Open `pio device monitor` (115200). Frames auto-advance every 4 s.
- BOOT button: next frame; `n` / `p`: next / previous; number + Enter: jump (1-based); `h`: toggle hold.

## First-time WiFi setup (for the person using the board)
1. Plug the board in (the USB-C port labelled POWER). The screen shows **JOIN WIFI / SPORTS- / BOARD**.
2. On a phone, open the WiFi settings and join the network **SPORTS-BOARD** (no password).
3. A setup page opens by itself. If it does not, open a browser and go to `192.168.4.1`.
4. Tap **Configure WiFi**, pick the home WiFi network, type its password, tap **Save**.
5. The board restarts after a few seconds and shows its normal screen. Done: it remembers the network.

Good to know:
- The setup page only appears when the board has **no** saved WiFi. A router restart or a short outage
  never opens it: the board keeps showing the last score and reconnects by itself.
- After more than 2 minutes without internet the screen shows **NO INTERNET / RETRYING** and goes back to
  the game as soon as it is online again.
- **Changing the WiFi network (or fixing a wrong password):** hold the **BOOT** button on the board for
  5 seconds. It erases the saved WiFi and restarts into the setup page above. Serial `W` does the same.
- **Wrong password:** if the password typed in step 4 was wrong, the board saves it anyway but never
  connects. It notices: a board whose saved network has **never** connected reopens the JOIN WIFI page by
  itself 3 minutes after power-up, so just repeat steps 2-4. (BOOT held 5 s also works.)
- Once the saved network has connected even once, it counts as verified and the setup page never opens
  by itself again: an outage only shows NO INTERNET after 2 minutes. (The verified flag is stored in flash as
  the SSID that connected; erasing WiFi clears it.)

## What it does
- Polls `/v2/board?teams=<ids>` at `RELAY_BASE` (`include/config.h`) over HTTPS with certificate checking (the
  Arduino core's built-in CA bundle). It obeys the relay's
  `poll` seconds (clamped 5 s to 6 h). Errors back off 10, 20, 40 ... 300 s and the last good data stays on screen.
- Time: NTP, in the time zone from the settings (default Eastern); if NTP is not reachable the clock is set from the
  relay's `ts`. The relay's Eastern next-game day and time are rewritten in that zone.
- Screens: live (quarter + clock for 4 s, then the down line for 2 s), halftime, final win / loss
  (held until 06:00 the day after the game ended), next game, game day, off-season clock,
  JOIN WIFI, NO INTERNET, and the crash-fallback SAFE MODE screen. Football shows the team with the ball, timeouts
  come from the relay.
- Red zone (`redzone` true): the red rails stay on and the bottom line alternates the red "RED ZONE" bar (0.7 s)
  with the down line (1.3 s) like `redzone.gif`; with no down line it alternates with the clock line.
- Event animations: when a poll returns an `event.id` different from the last one played, the animation for
  `event.type` plays once (`TD` touchdown, `FG` field goal, `SAFETY` safety, `TAKEAWAY` takeaway with the word by
  `event.kind`: `INT` "PICKED OFF", `FUMBLE` "FUMBLE", missing kind "TAKEAWAY"; `WIN` bills win), then the normal
  screen returns. Polling keeps running during an animation; a newer event that arrives meanwhile is queued
  (one slot per team, the latest wins) and plays afterwards. The id of each team's last event is stored in flash (NVS
  namespace `evt`, key = team id), so a reboot never replays the same event but a new one still plays. The last frame
  of touchdown (live screen with the new score) and bills win (final screen) is drawn from the current data for the same
  duration, not stored.
- Mock fixtures (`m <name>`) trigger animations too (handy for testing) but never write the stored id; the same
  mock event plays once until `m live` (use `a <type>` to replay on demand).
- Idle screens (state `pre` / `none`, all by the board's local time): kickoff within 21 days and not game day shows the
  next-game countdown ("2 DAYS", under 24 h "14:05:33", bottom line rotating day / time / "ON <tv>" every 3 s)
  for 20 s, then the "GO BILLS" + 12-hour clock screen for 10 s, repeating. From 08:00 on the kickoff date it
  shows the GAME DAY countdown only (it stays at 0:00:00 while the relay still says `pre`). With no next game, or
  one more than 21 days away, it shows the clock screen only. The countdown ticks from the board's own clock
  (NTP, else the relay's `ts`), not from polls. The durations are `ROTATE_*` in `include/config.h`.
- Settings page at `http://sports-board.local` (or the board's own name): **My teams** (up to 6 in order of priority,
  each with an on/off switch; add, move, remove with Undo; Rochester is offered only where the board says so), brightness
  and its times, weather, sounds (with buttons to hear them), time zone, board name, update check, reset (which also removes the teams), and a live picture of the
  panel. The team names come from `/teams.json`. The API, storage and the upgrade are in SPEC section 9. The source is
  `data/`, gzipped into the firmware at every build (`tools/gen_webassets.py`).
- A short press of **BOOT** shows the board's address for 20 s (press again to close); the first join of a WiFi network
  shows it once for 60 s.
- Text must be upright with the panel power cables at the bottom; if it is upside down set
  `ROTATE_180 = true` in `include/config.h`.

## Trying the settings page in a browser
No board needed. From `firmware/`: `python3 -m http.server 8000 --bind 127.0.0.1`, then open
<http://127.0.0.1:8000/webdev/>: the real page from `data/` with a mock board. Failure modes are in `webdev/README.md`.

## Web command page (`/dev`)
`http://<name>.local/dev` (not linked from the settings page) has buttons for the serial commands, a command box and a
live copy of the console. `W`, `Y`, `P`, `H` and `J` are USB only.

## Serial commands (115200)
Single keys act immediately; `m`, `a`, `D`, `I`, `N` and `u` start a line that ends with Enter. Every card change prints `[<s>s] card <kind> <team> <dwell>s (<live|idle>, F=<team>)`.

| Key | Action |
|---|---|
| `h` | help |
| `N <type>` | hear a sound now: `td`, `fg`, `goal`, `win`, at the saved volume, also when sounds are off and in quiet hours (not during an update or in safe mode); `N stop` stops it; `N on`, `N off` and `N vol <10..100>` save those settings; `N` prints the sound settings, whether the codec answered, the last sound and the lowest free internal heap seen while one played |
| `s` | status: one line per team on the board, e.g. `nfl.buf pre next=SUN 4:25 PM phase=next`, `nhl.buf in 2ND 8:42 2-1 fresh=12s phase=live` (`(stale)` after 3 min without a fresh block), `ahl.roc (no data)`; then the card on screen (`card=live nhl.buf for 6s of 20s F=nhl.buf mode=live anim=-`), WiFi, the evening scene while `E` runs, safe mode and brightness, and the poll line (polls, last result, http, fails, last good, next poll, mock on/off, uptime, heap) |
| `S` | soak stats (one screen): uptime, reset reason, safe mode, min free heap, max loop gap, polls / failures, longest poll; then `stack headroom: loop=<n> B relay=<n> B` (the least free stack each task has had since boot) and, in safe mode, the minutes left |
| `P` / `H` | **dev builds only** (`BB_DEV_TOOLS`): `P` crashes (abort -> panic reset), `H` hangs the loop 40 s to trip the task watchdog. Three crashes within 10 min enter safe mode |
| `r` | poll the relay now |
| `m <id>=<case> ...` / `m <name>` | show a relay mock board with exactly these teams (up to 6, in this order, whatever is picked), e.g. `m ahl.roc=live_away nhl.chi=live`. A bare `<name>` is a Bills case (`nfl.buf=<name>`). The web page takes at most 127 characters. Fetches `/v2/board?mock=1&teams=..&cases=..` once (the parser is `src/model/mock_query.*`; stays until `m live` or reboot; its clocks use the fixture's own `ts`, frozen, and it never goes stale). Mock events play but are never saved |
| `m list` | print the relay's mock case tables, one line per league: `mock cases (nfl): ...`, `mock cases (nhl): ...`, `mock cases (ahl): ...`. AHL cases: `none pre_away live_away int_away final_w final_so final_home live_home web_next` |
| `m live` | leave mock mode and go back to real data (the tracker and director return to their pre-mock state) |
| `a <type>` | play an animation now: `td`, `fg`, `safety`, `int`, `fumble`, `take` (generic takeaway), `win`. Uses the current data for the last frame; never stored |
| `d` | toggle demo mode: loops every screen and every animation with built-in sample data (the mockup data), no network needed. `d` again returns to the real screens |
| `D <name>` | jump the demo to a named step (`D list` = the names; starts the demo if it is off) |
| `E` | scripted overlap evening (SPEC 8.8): ten scenes of a Sabres + Amerks evening on synthetic time, about 5 min, run as a mock (nothing saved, no relay reads). Each scene prints `evening: <scene>`; card changes print as usual. `E` again, or the last scene ending, returns to live data and automatic brightness. Disabled in safe mode |
| `n` / `p` | in demo: next / previous step. While `E` runs: next / previous scene (each scene restarts from a clean model primed with the earlier scenes) |
| `W` | erase saved WiFi and reboot into the setup portal (same as BOOT held 5 s) |
| `Y` | **USB only.** Offer the Rochester Americans on the settings page; `Y` again stops offering them (a saved entry stays). Kept through Reset settings |
| `t` | hardware test screens: ORIENTATION, then COLOR BARS, then off |
| `w` | calibration: full-screen white at the calibration level (never above `BRIGHTNESS_CAP`) |
| `+` / `-` | brightness +/- 8 (range 8..`BRIGHTNESS_CAP` in calibration, starts at 32); prints `brightness=<n> (<pct>%)`. Outside calibration it pauses automatic day/night dimming until `x` |
| `c` | show the cap, the day / night values and the current brightness |
| `C` | print the saved settings (JSON) |
| `x` | exit calibration / test screen, restore day brightness and resume automatic day/night dimming |
| `v` | version, channel, running partition, OTA state (`PENDING_VERIFY` / `VALID`), rollback gate, install-attempt count, last OTA check |
| `u` + Enter | check for an update now (ignores the nightly schedule; still skips while a game is `in` or within 3 h of kickoff) |
| `u!` + Enter | same, but forces the update even during a game / near kickoff / past the 3-strike limit / without a good last poll (still only if the manifest version is newer) |
| `i` | restart the display now (full teardown + rebuild, then redraw; refused during an OTA download). Prints rebuilt / in place, dark time and time with redraw |
| `I <n>` + Enter | stress: n display restarts back to back (default 100, max 500); prints free heap / DMA heap / largest DMA block before and after (a leak shows as a drop) and the health check result |
| `k` | panel health check now: `ok`, or the first thing that is off (LCD_CAM stopped, a pin re-routed, ...) |
| `K` / `J` | dev builds only: inject a dark panel. `K` takes OE away from LCD_CAM (the health check restarts within ~2 s); `J` turns the FM6126A output off (only the 5-minute timer or `i` fixes it). `K` also works from the web page, `J` is USB only |

Every poll prints one line, e.g. `poll ok http=200 state=in q=Q3 poll=10s heap=187000`
(failures print `poll FAIL http=-1 (...) retry=20s`).

### Demo mode
`d` toggles it in every env; the `demo` env boots straight into it. It loops every screen and every event animation
with built-in sample data and needs no network, so it is the quickest check that the panel, orientation and colors are
right. Press `d` again to return to the real screens.

## Hardening
- **Night dimming.** By default day brightness = 81 (90% of the cap of 90) from 07:00 and night = 30 (33%) from 22:00,
  board time; levels and times are settings. With "stay bright during games" on (default), a live game that started before
  21:30 keeps the day value. Changes fade over about 2 s; the time is the board clock (NTP, else the relay `ts`); with no
  clock yet it uses the day value. Never above the cap. Safe mode uses the defaults (SPEC 8.7, 9).
- **Task watchdog (30 s).** The loop task, the relay poll task and the OTA task are subscribed to the ESP-IDF task watchdog
  (`src/watchdog.*`); a task that does not check in for 30 s causes a panic reset. Long blocking network/flash calls
  (DNS + TLS + HTTP in the poller, the manifest fetch, the OTA connect and flash erase) cannot feed the watchdog from inside
  the library, so they are wrapped in `WdtBlocking`: the task steps off the watchdog for that call and the **loop task**
  supervises it instead, aborting (a panic reset) if one call is still blocked after 75 s. The OTA download loop feeds the
  watchdog on every chunk (its own 30 s no-data stall check still applies). The rollback gate is untouched: a reset before
  an image validates still reverts it.
- **Crash fallback (safe mode).** Every boot logs the reset reason (`reset reason: TASK_WDT (abnormal)`). Abnormal resets
  (panic, interrupt/task/other watchdog, brownout) are counted in RTC memory, which survives a reset but not a power loss
  (`src/model/crash_guard.*`, `src/health.*`). **3 abnormal resets within 10 minutes** switch the board to safe mode: a
  static "SPORTS" / "BOARD" screen, no animations, no demo; WiFi setup, WiFi, polling, OTA checks and
  the serial console keep working so a fixed release can still arrive. It ends after **30 minutes of running without another
  crash** (a crash in safe mode restarts the 30 minutes) and the normal display resumes; events that happened meanwhile are
  not replayed. A power-on or RESET-button reset, or a firmware version change (e.g. an OTA update), starts the history over.
  A brownout counts as a crash and also prints a brownout warning (power supply or brightness too high). Safe mode never
  hides the JOIN WIFI screen.
- **Offline.** The last screen stays on; after 2 minutes of WiFi down or failed polls it shows NO INTERNET / RETRYING. A live
  game whose last good poll is more than 3 minutes old shows the down line instead of the clock line (or just the quarter if
  there is no down line), so the clock is never frozen. (With the 2-minute NO INTERNET rule above, this only appears when the
  link still looks healthy but polls have stopped, e.g. a stuck poll.)
- **Soak test.** Serial `S` prints a one-screen summary (uptime, reset reason, safe-mode entries, min free heap, longest
  loop gap, poll count / failures, longest poll). The same numbers are logged as one `stats:` line every 10 minutes, so a
  captured serial log of a full game is enough to review. Every NVS read checks `isKey()` first, so there are no noisy
  `Preferences ... NOT_FOUND` errors.

## Picked teams and the update from the fixed list
The team list is a setting (**My teams**); a new or reset board follows no team. A board that followed the Amerks, Bills
and Sabres before the picker comes up with that list, the Amerks unlocked and its last event ids kept (SPEC section 9,
"Upgrade from the fixed list"). Before giving a board away, erase it fully and flash it again
(`pio run -e rob -t erase`, then `-t upload`): a board that ran the old firmware unlocks the Amerks by itself.

## Setting BRIGHTNESS_CAP
`BRIGHTNESS_CAP` in `include/config.h` is provisional (90, Waveshare's demo value, **not yet measured** with a USB meter).
Do not raise it without measuring.
1. Put a USB power meter between the 5 V 3 A charger and the POWER port.
2. Press `w`, then `+` one step at a time, letting the reading settle. Stop **before 2.5 A**. (Calibration stops at the
   cap: to test above it, temporarily raise `CAL_MAX` in `include/config.h`, only while watching the meter.)
3. Take the highest `brightness=<n>` that stayed under 2.5 A with full white, and set
   `BRIGHTNESS_CAP` to it (a bit lower for margin), then update the comment with the measured value.
   Day and night levels are percentages of the cap (settings), so they follow it. `BRIGHTNESS_DAY` / `BRIGHTNESS_NIGHT`
   must equal the default 90% / 33% of the cap (a `static_assert` in `model/brightness.cpp`): change them together.
4. Rebuild and flash.

## Layout
- `include/pins.h` - HUB75 and speaker pin map and its source (Waveshare demo, with commit SHA)
- `include/colors.h` - SPEC section 6 colors
- `data/` - the settings page (HTML, CSS, JavaScript); `webdev/` - mock board for trying it in a browser
- `include/config.h` - brightness cap, orientation, relay URL, WiFi/NTP/poll and OTA constants (the version comes from `tools/version.py`)
- `partitions_32mb.csv` - 32 MB flash table: nvs, otadata, two 8 MB OTA slots, coredump, ~15.9 MB `storage`
- `tools/version.py` - PlatformIO pre-script: `-DFW_VERSION` from env `BB_VERSION` (default `LOCAL_VERSION`), `-DBB_FAIL_VALIDATION=1` from env `BB_FAIL_VALIDATION=1`
- `tools/gen_sounds.py` - `assets/sounds/*.wav` into `src/gen/sounds_gen.*` (ADPCM) and `test/gen/sound_cases.h`; committed, run by hand
- `tools/gen_webassets.py` - embeds `data/` into `src/gen/webassets_gen.*` (gitignored; run before every build and native test)
- `src/gen/` - GENERATED fonts and animations (see "Generated files")
- `src/render/` - portable renderer (no Arduino headers): `Frame`, text helpers, screens, animation decoder (`anim.*`)
- `src/ota.*` - OTA task: nightly check, manifest, HTTPS download into the other slot with SHA-256, UPDATING progress, rollback gate (Arduino-only)
- `src/watchdog.*` - task watchdog setup and `WdtBlocking`; `src/health.*` - reset reason, RTC crash record, soak stats (Arduino-only)
- `src/model/crash_guard.*`, `brightness.*`, `block_guard.h`, `soak_stats.*` - portable safe-mode decision, night dimming + fader, blocked-task supervision, stats formatting (host-tested)
- `src/model/ota_policy.*`, `src/model/semver.*` - portable OTA logic: manifest validation, should-update decision, schedule window, rollback gate, SemVer 2.0 precedence (host-tested)
- `src/model/` - relay contract parser (`BillsState`, ArduinoJson), `board_v2.*`, `board_merge.*`, `same_game.*` (the picked teams' blocks), `relay_url.*` (`/v2/board` and mock URLs), quarter/down-line text helpers, `localtime.*` (the US time zones and pure local time / DST conversion), `settings.*` and `settings_api.*` (the settings document and `/api`), `boot_button.*`, `address_timer.h`, `event_player.*` (which event animation plays, queueing, timeline, persisted-id logic; storage is injected) and `demo.*` (demo steps + sample data)
- `src/display.*` - HUB75 panel wrapper (double-buffered; `displayPresent(Frame)`)
- `src/settings_store.*` - settings in NVS and brightness preview; `src/webctl.*` - web server: settings page, `/api`, `/dev`
- `src/sound.*` - speaker: codec, amplifier, I2S and the playback task; `src/model/sound_policy.*`, `sound_stream.*` - which sound plays and when, ADPCM decoder (host-tested)
- `src/net.*` - WiFiManager portal, BOOT button, NTP; `src/relay.*` - background poller task
- `src/main.cpp` - screen selection loop, animation playback (millis() timeline, double-buffered present), NVS id store, demo loop, serial commands
- `src/mockview.cpp` - Phase 0 mock viewer (the `mockview` env only)
- `test/test_native/` - host tests; `test/gen/` GENERATED by `tools/gen_expected.py`
- `boards/` - custom board definition (points at `partitions_32mb.csv`)

## OTA updates and releases
The board side is in place; the release side arrives in **Phase 6**. Until then nothing publishes firmware: there is
no release workflow (no `.github/workflows`) and no manifest to fetch, so a board only changes firmware when flashed over
USB. Repo: `RobP614/sports-board`. The channels are `beta` (env `dev`) and `stable` (env `rob`).

**Planned release flow (Phase 6, not built yet).** Pushing a SemVer tag `vMAJOR.MINOR.PATCH[-prerelease]` to GitHub
will run CI that builds the `dev` and `rob` envs with `BB_VERSION=<tag without v>`, publishes `firmware-beta.bin` /
`firmware-stable.bin` with `.sha256` files, and updates the per-channel manifests the relay serves at
`/firmware/<channel>.json`. A prerelease tag (e.g. `v0.2.0-beta.1`) is intended to move only `beta`; a plain tag
(`v0.2.0`) moves both. A board only ever moves to a *higher* version (`0.2.0-beta.1` < `0.2.0-beta.2` < `0.2.0`).
When cutting a release, `LOCAL_VERSION` in `tools/version.py` should be kept in step (it only affects local builds).

**What the board does today** (`src/ota.*`, `include/config.h`):
- Checks nightly at 03:00 board time + 0-45 min. A download only starts right after a successful relay poll in the same
  cycle (the check forces a poll first); if that poll fails, or the network is down, the check is retried every 10 min
  until 04:30 and then dropped for the night. It is also skipped (retried the next night) while a game is on or within
  3 h of kickoff. To try it now on the dev board: serial `u` then Enter (`u!` forces).
- Downloads `firmware-<channel>.bin` over HTTPS into the *other* OTA slot, hashing it as it streams; if the SHA-256 does not
  match the manifest it throws the download away and keeps running (screen shows UPDATING meanwhile); otherwise it reboots
  into the new slot.

**Rollback.** The prebuilt bootloader in the Arduino core has app rollback enabled (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`),
so a freshly written slot boots as *pending verify*. The new firmware marks itself valid only after it has drawn a screen **and**
got one good relay poll (HTTP 200, parsed). If that has not happened 20 minutes after boot it marks itself invalid and reboots
into the previous slot (while pending verify the poll retry interval is capped at 60 s, so the validation poll is never delayed
by a long backoff); if it crashes/resets before being validated, the bootloader reverts it on its own.

**Three strikes.** Before rebooting into a freshly written image, the *old* image counts that install in NVS (namespace `ota`,
keys `attv` = version, `attn` = count; a different version restarts at 1). A version installed 3 times without ever validating
(rollbacks and crash-loop reverts included) is skipped; the next release starts fresh, and an image that validates clears the
counter. Scheduled retries are on different nights (once per night); `u` may retry at once but still counts; `u!` ignores the
limit. `v` shows the count.

**Testing rollback (deliberately bad build, once releases exist).** Build with `BB_FAIL_VALIDATION=1`
(`BB_FAIL_VALIDATION=1 BB_VERSION=0.3.0-bad.1 pio run -e dev`): that image never validates, so it reverts after 20 minutes.
Pick a version higher than the one the dev board runs (`-bad` sorts before `-beta`, so `0.2.0-bad.1` is *older* than
`0.2.0-beta.1`). Expected on the dev board once the image is delivered by OTA (`u!` or the night check): serial shows
`running a NEW image ... pending verify`, twenty minutes later `NOT validated ... rolling back`, it reboots into the old
version, and `v` shows `install attempts without validation: <bad version> x1`. The board will try the bad version again on
the next two nights and then skip it. The bad release (and any CI `-bad` tag handling) is a Phase 6 item.

**One-time USB flash (partition table).** The 32 MB table (`partitions_32mb.csv`) cannot be changed by OTA, so each board
needs one USB flash: `pio run -e dev -t upload` (or `-e rob` for the stable board). The table keeps NVS at **0x9000 (20 KB)**
and otadata at **0xE000**, and the upload does not erase flash, so saved WiFi credentials survive. After the first flash the
board runs from slot `app0`; every OTA after that alternates `app1` / `app0`. Flash each board over USB at least once before
relying on OTA.

Known limits: a crash so early that the bootloader cannot start the image is a hardware-level failure OTA cannot fix; the
update is skipped (not queued) while a game is on, and the board keeps showing its normal screens during the download
(UPDATING replaces them only while the image streams in, a minute or less on home WiFi).
