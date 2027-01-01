#pragma once
#include <stdint.h>

// Set by tools/version.py (env BB_VERSION, default 0.1.1). Fallback only for tools that skip the script.
#ifndef FW_VERSION
#define FW_VERSION "0.0.0"
#endif

#ifndef BB_CHANNEL
#define BB_CHANNEL "dev"   // normally set per-env in platformio.ini
#endif

constexpr int PANEL_W = 64;
constexpr int PANEL_H = 32;

// Set true if the picture shows upside down (text must be upright with the
// panel power cables at the bottom). Handled in our pixel wrapper, not GFX.
constexpr bool ROTATE_180 = false;

// Maximum HUB75 brightness (library scale 0..255).
// PROVISIONAL (Waveshare demo value) -- replace with the measured value; worst-case
// full-white must stay < 2.5 A, SPEC section 7. See README "Setting BRIGHTNESS_CAP".
constexpr uint8_t BRIGHTNESS_CAP = 90;

// Day/night brightness (SPEC section 7): the panel values of the default settings, 90% and 33% of the cap (about 11.8%
// of 255 at night). The levels and times in use come from the owner's settings (model/settings.h, model/brightness.h).
// The cap is the hard ceiling (PROVISIONAL until measured with a USB meter).
constexpr uint8_t BRIGHTNESS_DAY   = 81;
constexpr uint8_t BRIGHTNESS_NIGHT = 30;
static_assert(BRIGHTNESS_DAY <= BRIGHTNESS_CAP, "day must not exceed the cap");
constexpr uint32_t BRIGHTNESS_FADE_MS = 2000;     // day <-> night transition time

// Calibration mode (serial 'w'): full white, steps by CAL_STEP, range CAL_MIN..CAL_MAX.
// CAL_MAX = BRIGHTNESS_CAP: there is no USB meter yet, so calibration never exceeds the cap.
// Only raise CAL_MAX above the cap while watching a USB meter on the POWER cable.
constexpr uint8_t CAL_START = 32;
constexpr uint8_t CAL_STEP  = 8;
constexpr uint8_t CAL_MIN   = 8;
constexpr uint8_t CAL_MAX   = BRIGHTNESS_CAP;

// ---- Network / relay (Phase 3) ----
#ifndef RELAY_BASE   // -DRELAY_BASE=...: bench builds only (an address that does not answer)
#define RELAY_BASE "https://sports-board-relay.robp614.workers.dev"
#endif
// OTA manifest for this build's channel: {version,url,sha256} (SPEC section 4).
constexpr const char *OTA_MANIFEST_URL = RELAY_BASE "/firmware/" BB_CHANNEL ".json";
// The same manifest where CI writes it, without the relay: asked when the relay has none (SPEC 7.6, "Backup").
constexpr const char *OTA_BACKUP_MANIFEST_URL =
    "https://github.com/RobP614/sports-board/releases/download/channels/" BB_CHANNEL ".json";
constexpr const char *WIFI_AP_SSID = "SPORTS-BOARD";   // captive-portal AP, open (no password)
constexpr const char *NTP_SERVER_1 = "pool.ntp.org";
constexpr const char *NTP_SERVER_2 = "time.nist.gov";

constexpr uint32_t HTTP_TIMEOUT_MS = 5000;
constexpr uint32_t BACKOFF_MIN_S = 10;       // poll errors: 10, 20, 40 ... s
constexpr uint32_t BACKOFF_MAX_S = 60;        // poll errors never wait longer than this, so a returning link is used within a minute
constexpr uint32_t WIFI_RETRY_MS = 30UL * 1000;               // WiFi down: WiFi.disconnect()+begin() this often
constexpr uint32_t WIFI_RESTART_AFTER_MS = 15UL * 60 * 1000;  // WiFi down this long: software restart
constexpr uint32_t OFFLINE_SCREEN_MS = 2UL * 60 * 1000;   // show no_wifi after this long offline
constexpr uint32_t BOOT_HOLD_MS = 5000;      // hold BOOT this long: erase WiFi + reboot into the portal
constexpr uint32_t BOOT_SHORT_MAX_MS = 1000; // released before this: a short press, the address screen
constexpr uint32_t BOOT_DEBOUNCE_MS = 30;    // shorter than this: contact bounce
constexpr uint32_t ADDRESS_PRESS_MS = 20000; // the address screen after a short press ...
constexpr uint32_t ADDRESS_JOIN_MS = 60000;  // ... and once after the first join of a WiFi network
constexpr uint32_t LIVE_CLOCK_MS = 4000;     // live screen: clock line, then ...
constexpr uint32_t LIVE_DOWN_MS = 2000;      // ... down line (only when dd is non-empty)
// Stoppage (relay "brk": TV break, timeout, two-minute warning, end of quarter): the clock line LIVE_CLOCK_MS, then the
// label LIVE_BRK_MS instead of the down line (Bills breaks.py cycle: 4 s / 3 s).
constexpr uint32_t LIVE_BRK_MS = 3000;
// Red zone (BUF ball inside the opponent 20): the bottom line alternates the RED ZONE bar with the down
// line (the clock line if dd is empty); the red rails stay on. Matches redzone.gif (0.7 s / 1.3 s).
constexpr uint32_t RED_ZONE_LABEL_MS = 700;
constexpr uint32_t RED_ZONE_DOWN_MS = 1300;

// ---- Idle screens (SPEC section 5): in-season rotation = countdown, then the off-season clock ----
constexpr uint32_t ROTATE_COUNTDOWN_MS = 20000;   // next-game countdown screen
constexpr uint32_t ROTATE_CLOCK_MS = 10000;       // "GO BILLS" + local time screen
constexpr uint32_t NEXT_LINE_MS = 3000;           // next-game bottom line: day / time / "ON <tv>" step
constexpr int NEXT_GAME_HORIZON_DAYS = 21;        // kickoff further away than this = off-season clock only
constexpr int GAMEDAY_START_HOUR = 8;             // local hour the game-day countdown screen starts
constexpr int FINAL_UNTIL_HOUR = 6;               // final score is shown until this hour the next day

// ---- WiFi recovery ----
// Saved credentials that have never connected (wrong password): reopen the portal after this long.
constexpr uint32_t UNVERIFIED_PORTAL_MS = 3UL * 60 * 1000;

// ---- OTA (Phase 5, SPEC section 7) ----
constexpr int OTA_HOUR = 3;                       // nightly check from 03:00 board time ...
constexpr int OTA_JITTER_MAX_S = 45 * 60;         // ... plus a random 0..45 min (esp_random)
constexpr int OTA_WINDOW_END_MIN = 4 * 60 + 30;   // retries stop at 04:30 board time: then give up until the next night
constexpr int OTA_KICKOFF_GUARD_S = 3 * 3600;     // no update within 3 h before kickoff (or while a game is "in")
constexpr uint32_t OTA_RETRY_MS = 10UL * 60 * 1000;   // failed check (network, or the last /bills poll failed): retry every 10 min
constexpr uint32_t OTA_VALIDATE_TIMEOUT_MS = 20UL * 60 * 1000;  // new image must validate within 20 min or roll back
constexpr uint32_t PENDING_VERIFY_BACKOFF_MAX_S = 60;           // while pending verify, /bills retries are at most this far apart
constexpr int OTA_MAX_ATTEMPTS = 3;               // a version that failed this many installs (rolled back) is skipped
#ifndef BB_RELAY_GONE_S
#define BB_RELAY_GONE_S (24UL * 3600)   // -DBB_RELAY_GONE_S=...: bench builds only
#endif
constexpr uint32_t OTA_RELAY_GONE_S = BB_RELAY_GONE_S;   // on WiFi this long without one good poll: update without the relay
constexpr uint32_t OTA_BACKUP_TIMEOUT_MS = 10000;        // GitHub redirects to a CDN host: two connections
constexpr uint32_t OTA_STALL_MS = 30000;          // download stalls longer than this: give up (keep running)
// Owner "update now" switch (manifest `now: true`, SPEC section 7.6): checked every 5 min + 0..60 s after a good /board.
constexpr uint32_t OTA_NOW_INTERVAL_MS = 5UL * 60 * 1000;
constexpr uint32_t OTA_NOW_JITTER_MAX_MS = 60UL * 1000;
constexpr int OTA_NOW_MAX_DL_FAILS = 3;           // urgent downloads of one version that failed (net/SHA) before giving up until reboot

// ---- Hardening (Phase 6, SPEC section 7) ----
// Task watchdog: the Arduino loop task, the relay poll task and the OTA task each must check in within this long,
// else panic + reset. Blocking network/flash calls (TLS, DNS, flash erase) take the calling task off the watchdog
// and are supervised by the loop task instead: one that is still blocked after WDT_BLOCKING_MAX_MS is aborted.
constexpr uint32_t WDT_TIMEOUT_S = 30;
constexpr uint32_t WDT_BLOCKING_MAX_MS = 75UL * 1000;
// Crash fallback: this many abnormal resets (panic, watchdogs, brownout) within the window = safe mode
// (static "SPORTS BOARD" screen, no animations; WiFi, polling and OTA keep running).
// Safe mode ends after SAFE_EXIT_S of uptime without another abnormal reset.
constexpr int CRASH_LIMIT = 3;
constexpr uint32_t CRASH_WINDOW_S = 10 * 60;
constexpr uint32_t SAFE_EXIT_S = 30 * 60;
// Offline polish: a live game whose last good poll is older than this keeps its screen but blanks the clock.
constexpr uint32_t LIVE_STALE_MS = 3UL * 60 * 1000;
// Test screens (serial/web `m` mock, `d` demo) give the board back to live data after this, so one left on by
// mistake cannot hide a real game (2026-12-06: a mock sat on screen for 3 h). The `E` evening ends by itself.
constexpr uint32_t TEST_SCREEN_TIMEOUT_MS = 10UL * 60 * 1000;
// Soak test: compact stats line on serial every 10 minutes (serial `S` prints the full summary).
constexpr uint32_t STATS_LINE_MS = 10UL * 60 * 1000;

// ---- Director (Phase 5, SPEC section 7.1-7.5) ----
// Event ids are ESPN play ids / the relay's event.id. Every id buffer is EVENT_ID_LEN bytes including the
// terminator, so ids up to 39 characters are kept in full.
constexpr int EVENT_ID_LEN = 40;
// 8.4 / R6: a Bills event without a dynamic tail (FG, SAFETY, TAKEAWAY) on a game that is not featured plays as
// baked, then the director holds that game's peek card this long, then restarts at F.
constexpr uint32_t EVENT_HOLD_UNFEATURED_MS = 5000;
// An "empty" block (state none, no next game: the relay's failure fallback) replaces kept data only after empties
// have arrived on every good poll for this long (unless the kept block is already over). SPEC 7.5.
constexpr uint32_t EMPTY_ACCEPT_MS = 6UL * 3600 * 1000;
// Post-game hold (SPEC 8.1, 8.5; Rob 2026-12-06): with nothing live, a final holds the screen alone until the relay's
// endTs + FINAL_HOLD_LOSS_S (loss or tie) or + FINAL_HOLD_WIN_S (win), then stays a 10 s rotation card until 06:00.
// Without endTs (older relay, missing field) the window runs from when this boot saw the change to post (a reboot
// during a final does not re-hold it). The relay replays the WIN as new event ids every WIN_REPLAY_EVERY_S inside the
// win window (relay final.ts; same values).
constexpr int64_t FINAL_HOLD_LOSS_S = 20 * 60;
constexpr int64_t FINAL_HOLD_WIN_S = 45 * 60;
constexpr int64_t WIN_REPLAY_EVERY_S = 15 * 60;
// A final arriving while another game is live takes that game's peek slot for this long after the end, the same
// window basis as the hold (SPEC 8.3; the old 3 min FRESH time, kept for the peek slot only).
constexpr int64_t FINAL_PEEK_S = 3 * 60;
// Night brightness exception: a live game that starts at 21:30 board time or later stays at night brightness after 22:00
// (minutes after local midnight on the start's own day). SPEC 8.7.
constexpr int LATE_START_MIN = 21 * 60 + 30;

// Idle playlist (SPEC 8.2): card order Final, Today, AtGame, Next, Clock; dwell per card.
constexpr uint32_t IDLE_FINAL_MS = 10000;    // 8.2 #1: FINAL cards, newest first
constexpr uint32_t IDLE_TODAY_MS = 15000;    // 8.2 #2: TODAY (game-day) cards, soonest first; also pre-game focus
constexpr uint32_t IDLE_ATGAME_MS = 8000;    // 8.2 #3: ATGAME card (game in progress, no live detail)
constexpr uint32_t IDLE_NEXT_MS = 12000;     // 8.2 #4: NEXT cards, soonest first
constexpr uint32_t IDLE_WEATHER_MS = 8000;   // 8.2: weather now, and the next 3 days, between the NEXT cards and the clock
constexpr uint32_t WX_PAGE_MS = 4000;        // each of a weather card's two pages
constexpr uint32_t IDLE_SKY_MS = 8000;       // 8.2: sun and moon, after the weather cards
constexpr uint32_t SKY_PAGE_MS = 4000;       // each of its two pages: sun, then moon
constexpr uint32_t IDLE_ALERT_MS = 8000;     // 8.2: weather alerts, after the NEXT cards: this long for each alert ...
constexpr uint32_t ALERT_PAGE_MS = 4000;     // ... as two pages: the event, then when it ends
constexpr uint32_t ALERT_NEW_MIN_MS = 16000; // the takeover card: at least this long (in a game: for a new fast warning)
constexpr uint32_t ALERT_PULSE_MS = 1000;    // its side rails pulse once a second: full this long ...
constexpr uint32_t ALERT_PULSE_ON_MS = 600;  // ... and dim the rest
constexpr uint32_t IDLE_CLOCK_MS = 10000;    // 8.2 #8: clock card (slogan advances one team per cycle)
constexpr uint32_t CLOCK_ONLY_MS = 60000;    // 8.2 #8: the clock card when it is the only card
constexpr int64_t PREGAME_FOCUS_S = 1800;    // 8.2 pre-game focus: inside 30 min before a start, only game-day cards

// Live playlist (SPEC 8.3): featured game F + peeks; dwell per card.
constexpr uint32_t LIVE_HOLD_MS = 1000;         // 8.3 one live game in play: F holds (the one-card list repeats)
constexpr uint32_t LIVE_BREAK_F_MS = 12000;     // 8.3 one live game in a break: F break screen 12 s ...
constexpr uint32_t LIVE_BREAK_OTHER_MS = 6000;  // ... then one other card (Final / Today / Next of other teams) 6 s
constexpr uint32_t LIVE2_F_MS = 20000;          // 8.3 two live games: F 20 s
constexpr uint32_t LIVE2_PEEK_MS = 8000;        // 8.3 two live games: the other 8 s (also every final in a peek slot, 8.3/8.5)
constexpr uint32_t LIVE3_F_MS = 16000;          // 8.3 three live games: F 16 s
constexpr uint32_t LIVE3_SECOND_MS = 10000;     // 8.3 three live games: second 10 s
constexpr uint32_t LIVE3_THIRD_MS = 8000;       // 8.3 three live games: third 8 s
constexpr uint32_t LIVE4_F_MS = 16000;          // 8.3 four to six live games: F 16 s
constexpr uint32_t LIVE4_OTHER_MS = 8000;       // 8.3 four to six live games: every other one 8 s

// Hockey card timing (SPEC 5.2-5.4, 8.4, 8.5). The status-line and final-line alternations run on the global millis:
// the director restarts a lone in-play game's 1 s hold card every second. The intermission cycle and the held final's
// table alternation run from the card's slot start (SlotClock, cards.h), which survives those restarts, so they open
// at END / at the final card.
constexpr uint32_t HK_ALT_CLOCK_MS = 4000;      // 5.2 live status line: period + clock ...
constexpr uint32_t HK_ALT_LINE_MS = 2000;       // ... then the alternate (PP/PK text, else the scorer) when one applies
constexpr uint32_t HK_INT_END_MS = 2000;        // 5.2 intermission: "END 1ST" ...
constexpr uint32_t HK_INT_CLOCK_MS = 2000;      // ... then "INT" + the intermission clock
constexpr uint32_t HK_INT_SUM_MS = 4000;        // ... then the period summary frame, then the game summary frame, each this long (SPEC 5.2)
static_assert(HK_INT_END_MS + HK_INT_CLOCK_MS + 2 * HK_INT_SUM_MS <= LIVE_BREAK_F_MS,
              "the full intermission cycle must fit the break slot (SPEC 5.2 / 8.3)");
constexpr uint32_t HK_FINAL_STATUS_MS = 4000;   // 5.4 / 8.5 final: "FINAL" / "FINAL OT" ...
constexpr uint32_t HK_FINAL_RECORD_MS = 3000;   // ... then the record line ("W 15-9-3")
constexpr uint32_t HK_HOLD_FINAL_MS = 4000;     // 8.5 post-game hold with final shots: the final card 4 s ...
constexpr uint32_t HK_HOLD_SUM_MS = 4000;       // ... then the GAME table (final score + game SOG) 4 s, repeating
constexpr uint32_t HK_SCORER_WINDOW_MS = 30000; // 5.2 the scorer line stays in the alternation this long after a GOAL animation
constexpr uint32_t HK_OPP_GOAL_MS = 5000;       // 5.2 / 8.4 the "<ABBR> GOAL" line (GRAY) after an opponent goal
// 5.2 Amerks inferred power play (model/ahl_pp.h): it ends at the first of a PP goal, the other side's next opportunity,
// a period change, the game leaving live play, or one of these limits from the sample that started it.
constexpr int AHL_PP_GAME_S = 120;              // game clock elapsed since the trigger's (stale) game clock: a minor's length
constexpr uint32_t AHL_PP_WALL_MS = 210000;     // wall time since the trigger (3.5 min)
// Panel self-heal (SPEC section 9, from the Bills Board): the panel has gone dark while the controller kept running. Every PANEL_REINIT_MS
// the display is fully restarted (panel object torn down and rebuilt: FM6126A init, LCD_CAM + GDMA setup, frame
// buffers) and the current frame redrawn. Deferred while a celebration animation plays or an OTA download/flash
// write runs. Dark for well under 100 ms (bench: serial i prints it). 0 = off.
constexpr uint32_t PANEL_REINIT_MS = 5UL * 60 * 1000;
// Cheap hardware health check (LCD_CAM running, clock on, HUB75 pins still routed to the LCD signals), every
// PANEL_HEALTH_CHECK_MS. PANEL_HEALTH_FAILS failed checks in a row = restart now (not deferred for animations: the
// panel is already dark), at most once per PANEL_HEALTH_MIN_GAP_MS; never during OTA.
constexpr uint32_t PANEL_HEALTH_CHECK_MS = 1000;
constexpr int PANEL_HEALTH_FAILS = 2;
constexpr uint32_t PANEL_HEALTH_MIN_GAP_MS = 60UL * 1000;
// A rebuild frees and re-allocates ~35 KB of internal DMA RAM. Below these (measured before the teardown) the restart
// is done in place instead (no allocation: DMA stop/start, FM6126A init, control bits rebuilt).
constexpr uint32_t PANEL_REBUILD_MIN_FREE = 48UL * 1024;
constexpr uint32_t PANEL_REBUILD_MIN_BLOCK = 16UL * 1024;

// ---- Speaker (SPEC 8.9) ----
// A sound takes about 10 KB of internal RAM while it plays. With less than this free before it starts, it is left out: a
// poll's TLS handshake needs the rest.
constexpr uint32_t SOUND_MIN_FREE = 32UL * 1024;
