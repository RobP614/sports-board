// Sports Board firmware (copied from the Bills Board firmware): WiFi (captive portal), NTP, relay polling, the Director
// (SPEC 8: which team's card is on screen), the multi-team event queue, demo mode. Drawing is portable (src/render):
// cards and screens draw into a Frame, display.cpp shows it.
#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "colors.h"
#include "config.h"
#include "model/mock_query.h"
#include "console.h"
#include "display.h"
#include "health.h"
#include "model/address_timer.h"
#include "model/alerts.h"
#include "model/bills_state.h"
#include "model/brightness.h"
#include "model/demo.h"
#include "model/director.h"
#include "model/due.h"
#include "model/localtime.h"
#include "model/evening.h"
#include "model/event_player.h"
#include "model/event_queue.h"
#include "model/mock_session.h"
#include "model/panel_reinit.h"
#include "model/phase.h"
#include "model/relay_url.h"
#include "model/sky.h"
#include "model/sound_policy.h"
#include "model/unfeatured_restart.h"
#include "model/upgrade.h"
#include "net.h"
#include "ota.h"
#include "pins.h"
#include "relay.h"
#include "render/cards.h"
#include "render/frame.h"
#include "render/screens.h"
#include "settings_store.h"
#include "sound.h"
#include "teams.h"
#include "watchdog.h"
#include "webctl.h"

#ifndef BB_DEMO
#define BB_DEMO 0   // -DBB_DEMO=1 boots straight into demo mode (pio env "demo")
#endif

static Frame frame;
static Frame shown;            // what is on the panel now (present only on change)
static bool haveShown = false;

// Serial-driven overrides for hardware checks.
enum class Override : uint8_t { None, Calibration, TestOrientation, TestBars };
static Override override_ = Override::None;
static uint8_t calLevel = CAL_START;
static uint32_t lastOnlineMs = 0;

// Night dimming (SPEC 8.7): the target comes from a "use this now" hold, else the clock and the phase tracker
// (liveEarly); the fader walks the panel there over ~2 s. `+` / `-` outside calibration take manual control until `x`.
static BrightnessFader fader;
static bool faderStarted = false;
static bool manualBrightness = false;
// What the schedule last ran on (scene time during the evening, a mock's frozen time during `m`).
static int64_t scheduleEpoch = 0;
static bool scheduleLive = false;

// Address screen: a short BOOT press, or the first join of a WiFi network.
static AddressTimer addressTimer;
static bool joinAddress = false;   // up or waiting because of a first join, which is not marked as shown yet

// Once per loop pass, whatever is on the panel. true = the address was drawn into `frame` instead of the normal screen.
static bool drawAddress(bool blocked) {
  if (netTakeShortPress()) addressTimer.press();
  if (netTakeFirstJoin()) {
    addressTimer.joined();
    joinAddress = true;
  }
  if (!addressTimer.update(blocked, millis())) return false;
  if (joinAddress) {
    joinAddress = false;
    netFirstJoinShown();
  }
  char ip[16];
  netLocalIp(ip, sizeof ip);
  screenAddress(frame, ip);
  return true;
}

// Last played event id per team in NVS (namespace "evt", key = team id), so a reboot never replays the same event.
class NvsEventIdStore : public TeamEventIdStore {
 public:
  void load(Team t, char *out, size_t n) override {
    out[0] = 0;
    if (!isTeam(t)) return;
    const char *key = catalog(t).id;
    Preferences p;
    p.begin(EVENT_ID_NS, false);   // read-write: opening a missing namespace read-only logs an error
    const String v = p.isKey(key) ? p.getString(key, "") : String();   // isKey: a missing key logs NOT_FOUND
    p.end();
    strncpy(out, v.c_str(), n - 1);
    out[n - 1] = 0;
  }
  void save(Team t, const char *id) override {
    if (!isTeam(t)) return;
    Preferences p;
    p.begin(EVENT_ID_NS, false);
    p.putString(catalog(t).id, id);
    p.end();
  }
};
static NvsEventIdStore evStore;
static EventQueue player(&evStore);
static constexpr uint64_t BILLS_FEATURED = teamBit(Team::Bills);   // demo steps are Bills-featured

// The Director (SPEC 8): per-team phases from the kept board, which card is on screen, and the hockey status-line
// facts. One millis clock (`ms` in drawNormal) drives all of them, the event queue and the card renderer.
static KeptBoard board;        // the loop's copy of the relay's kept board (static: off the stack)
static LocalWx wx;             // and of its weather
static SkyKeeper sky;          // sun and moon for the saved place, worked out in this task
static AlertView alertView;    // the loop's copy of the weather alerts that are on
static AlertShow alertShow;    // which of them the alert card on screen lists, and when a new one counts as shown
// Of the pass before: a new-alert card would be seen (no animation or hold after one, no address, system or test screen;
// during a game also not just after an animation, model/alerts.h).
static AlertScreen alertScreen;
static bool alertScreenFree = false;
static PhaseTracker tracker;
static Director director;
static AltTracker alt;
static SlotClock slotClock;    // when the card on screen began its slot (the hockey intermission cycle opens at END)
static MockSession mockSession;   // R7: the tracker and director are snapshotted for a mock and restored by m live
static UnfeaturedRestart restartGate;   // an unfeatured animation ended: restart at F once the queue is idle (R6)
static Card loggedCard;        // last card written to the serial card log
static bool haveLoggedCard = false;
static bool logMock = false;   // the board fed to the queue this loop is a mock (for the event log line)

// Scripted overlap evening (serial `E`, SPEC 8.8): ten scenes on synthetic time (ruling P2, evening.h). The scene
// board replaces the relay board as a mock; the live tracker, director and alt tracker are saved on entry and put back
// on exit, the queue's mock ids are cleared, nothing is written to NVS.
static bool eveningOn = false;
static int eveningIdx = 0;
static uint32_t eveningStart = 0;   // millis() when the scene began
static KeptBoard eveningKept;       // the scene's board (static: off the stack)
static MockSession eveningSession;  // own snapshot: a relay mock's snapshot (mockSession) stays untouched
static AltTracker savedAlt;
static void stopEvening(const char *why);   // below (startDemo ends the evening)
static const KeptBoard *curBoard = &board;   // the board the queue saw this loop (event log)

// Demo mode (serial `d`, or -DBB_DEMO=1): loops every screen and animation with built-in sample data.
static bool demoOn = false;
static uint32_t demoStartedAt = 0;   // for TEST_SCREEN_TIMEOUT_MS
static int demoIdx = 0;
static uint32_t demoStepStart = 0;
static bool demoAnimStarted = false;

// Panel self-heal (SPEC section 9): full display restart every PANEL_REINIT_MS, and at once when the register health
// check fails PANEL_HEALTH_FAILS times in a row (model/panel_reinit.*).
static uint32_t lastPanelRestartMs = 0;
static uint32_t lastHealthCheckMs = 0;
static uint32_t lastHealthRestartMs = 0;
static int healthBad = 0;
constexpr int PANEL_STRESS_DEFAULT = 100;
constexpr int PANEL_STRESS_MAX = 500;   // a rebuild takes tens of ms; the task watchdog is fed every iteration anyway

static int pct(uint8_t b) { return (b * 100 + 127) / 255; }
static unsigned dayLevel() { return pctToLevel(settings().dayPct); }

// Epoch seconds by the real clock (not a mock's or the evening's), 0 = not set yet.
static int64_t realEpoch() { return netClockPlausible() ? (int64_t)time(nullptr) : 0; }

static const char *teamName(Team t) { return isTeam(t) ? catalog(t).id : "-"; }

static const char *cardKindName(CardKind k) {
  switch (k) {
    case CardKind::Live: return "live";
    case CardKind::Peek: return "peek";
    case CardKind::Final: return "final";
    case CardKind::Today: return "today";
    case CardKind::AtGame: return "atgame";
    case CardKind::Next: return "next";
    case CardKind::Clock: return "clock";
    case CardKind::Weather: return "weather";
    case CardKind::Forecast: return "forecast";
    case CardKind::Sky: return "sky";
    case CardKind::Alert: return "alert";
    case CardKind::AlertNew: return "alert-new";
    default: return "none";
  }
}

static const char *phaseName(Phase p) {
  switch (p) {
    case Phase::Next: return "next";
    case Phase::Today: return "today";
    case Phase::Live: return "live";
    case Phase::AtGame: return "atgame";
    case Phase::Final: return "final";
    default: return "none";
  }
}

// ---------------------------------------------------------------- hardware test screens
static void drawOrientation(Frame &f) {
  f.clear();
  const uint32_t g = COLOR_DGRAY;
  f.rect(0, 0, FRAME_W - 1, 0, g);
  f.rect(0, FRAME_H - 1, FRAME_W - 1, FRAME_H - 1, g);
  f.rect(0, 0, 0, FRAME_H - 1, g);
  f.rect(FRAME_W - 1, 0, FRAME_W - 1, FRAME_H - 1, g);
  drawText(f, "TOP", 2, 2, COLOR_WHITE);
  const int ax = 57;   // up arrow, top-right
  f.rect(ax, 2, ax + 1, 3, COLOR_WHITE);
  f.rect(ax - 2, 4, ax + 3, 5, COLOR_WHITE);
  f.rect(ax, 6, ax + 1, 10, COLOR_WHITE);
  drawTextCentered(f, "BOTTOM", 22, COLOR_WHITE);
  f.set(0, 0, COLOR_GREEN);                          // top-left
  f.set(FRAME_W - 1, FRAME_H - 1, COLOR_RED);        // bottom-right
}

static void drawColorBars(Frame &f) {
  static const uint32_t bars[8] = {COLOR_BLUE,  COLOR_RED,  COLOR_WHITE, COLOR_YELLOW,
                                   COLOR_AMBER, COLOR_GRAY, COLOR_GREEN, COLOR_BROWN};
  for (int i = 0; i < 8; i++) f.rect(i * 8, 0, i * 8 + 7, FRAME_H - 1, bars[i]);
}

// ---------------------------------------------------------------- serial
static void printHelp() {
  Con.println("Commands:");
  Con.println("  h          help");
  Con.println("  s          status: one line per team, current card, featured team, mode, WiFi, last poll");
  Con.println("  S          soak stats: uptime, reset reason, min heap, max loop gap, polls, safe mode, stack headroom");
  Con.println("  r          poll the relay now");
  Con.println("  m <id>=<case> ...  show a relay mock board with these teams (up to 6), whatever is picked,");
  Con.println("             e.g. m ahl.roc=live_away nhl.chi=live; m <case> = the Bills alone;");
  Con.println("             m list = the cases per league, m live = back to real data");
  Con.println("  a <type>   play an animation now: td | pat | 2pt | fg | safety | int | fumble | take | win");
  Con.println("  N <type>   hear a sound now: td | fg | goal | win; N stop = stop it; N = the sound settings and state");
  Con.println("  N on | off | vol <10..100>   save that sound setting");
  Con.println("  d          toggle demo mode: loop every screen and animation (no network needed)");
  Con.println("  n / p      in demo: next / previous step; in the evening (E): next / previous scene");
  Con.println("  A          sample weather alerts for 3 min, also in a game or a mock (other samples); A again ends them");
  Con.println("  E          scripted overlap evening (SPEC 8.8, ten scenes, ~5 min, mock: nothing saved);");
  Con.println("             E again (or the last scene ending) = back to live data and automatic brightness");
  Con.println("  D <name>   jump the demo to a named step (D list = names; starts the demo if it is off)");
  Con.println("  W          erase saved WiFi and reboot into the setup portal (same as BOOT held 5 s)");
  Con.println("  Y          offer the Rochester Americans on the settings page; Y again = stop (USB only)");
  Con.println("  t          hardware test screens: orientation -> color bars -> off");
  Con.println("  w          calibration: full-screen white, up to BRIGHTNESS_CAP");
  Con.println("  + / -      brightness up / down (step 8, max = cap); pauses night dimming until x");
  Con.println("  c          show the current cap");
  Con.println("  C          print the saved settings");
  Con.println("  x          exit calibration / test screen; resume automatic day/night brightness");
  Con.println("  v          version, channel, running partition, OTA state");
  Con.println("  u          check for a firmware update now (Enter); respects the in-game guard");
  Con.println("  u!         same, but forces the update even during a game (Enter)");
#ifdef BB_DEV_TOOLS
  Con.println("  K          dev: steal the OE pin (dark panel; the health check should restart it within ~2 s)");
  Con.println("  J          dev: FM6126A output-enable off (dark panel; only the 5-min timer or i fixes it)");
#endif
  Con.println("  i          restart the display now (self-heal: also every 5 min, and when the health check fails)");
  Con.println("  I <n>      stress: n display restarts back to back (default 100, max 500), heap before/after (Enter)");
  Con.println("  k          panel health check now (LCD_CAM running, pins routed)");
}

static void printBanner() {
  Con.println();
  Con.println("=== Sports Board ===");
  Con.printf("firmware %s, channel %s\n", FW_VERSION, BB_CHANNEL);
  Con.printf("flash %u MB, PSRAM %u MB, free heap %u\n", (unsigned)(ESP.getFlashChipSize() / (1024 * 1024)),
                (unsigned)(ESP.getPsramSize() / (1024 * 1024)), (unsigned)ESP.getFreeHeap());
  const Settings &cfg = settings();
  Con.printf("panel %dx%d, ROTATE_180=%d, BRIGHTNESS_CAP=%u (%d%%), day=%u from %02d:%02d, night=%u from %02d:%02d, %s time%s\n",
                PANEL_W, PANEL_H, (int)ROTATE_180, (unsigned)BRIGHTNESS_CAP, pct(BRIGHTNESS_CAP), dayLevel(),
                cfg.dayStartMin / 60, cfg.dayStartMin % 60, (unsigned)pctToLevel(cfg.nightPct), cfg.nightStartMin / 60,
                cfg.nightStartMin % 60, boardZone().label,
                cfg.stayBright ? "; day while a game that started before 21:30 is live" : "");
  Con.printf("relay %s\n", RELAY_BASE);
  printHelp();
}

// One status line per team: "nfl.buf pre next=SUN 12/6 4:25 PM", "nhl.buf in 2ND 8:42 2-1 fresh=12s".
static void printTeamLine(const KeptBoard &k, int i, uint32_t nowMs) {
  const TeamBlock &tb = k.b.blocks[i];
  const Team t = tb.team;
  const TeamView &v = tracker.view(t);
  char line[120];
  int n;
  const bool bills = tb.isNfl();
  const BillsState &b = billsOf(k.b);
  const HockeyState *h = bills ? nullptr : &tb.hk;
  if (!tb.valid()) {
    Con.printf("%s (no data)\n", teamName(t));
    return;
  }
  const GameState st = bills ? b.state : h->state;
  n = snprintf(line, sizeof line, "%s %s", teamName(t), gameStateName(st));
  if (st == GameState::In || st == GameState::Post) {
    const int us = bills ? b.bufScore : h->usScore, opp = bills ? b.oppScore : h->oppScore;
    if (st == GameState::In)
      n += snprintf(line + n, sizeof line - n, " %s %s", bills ? b.q : h->per, bills ? b.clock : h->clock);
    if (!bills && h->brk) n += snprintf(line + n, sizeof line - n, " INT");
    n += snprintf(line + n, sizeof line - n, " %d-%d", us, opp);
    const uint32_t f = k.freshMs[i];
    if (f) n += snprintf(line + n, sizeof line - n, " fresh=%us", (unsigned)((nowMs - f) / 1000));
    else n += snprintf(line + n, sizeof line - n, " fresh=never");
  } else if (bills ? b.nextKickoff != 0 : h->hasNext) {
    n += snprintf(line + n, sizeof line - n, " next=%s %s", bills ? b.nextDay : h->nextDay,
                  bills ? b.nextTime : h->nextTime);
  }
  if (n < (int)sizeof line)
    n += snprintf(line + n, sizeof line - n, " phase=%s%s", phaseName(v.phase), v.stale ? " (stale)" : "");
  if (v.held && n < (int)sizeof line) snprintf(line + n, sizeof line - n, " hold=%us", (unsigned)(v.holdLeftMs / 1000));
  Con.println(line);
}

static void printStatus() {
  const RelayStatus st = relayStatus();
  const uint32_t now = millis();
  const uint32_t modelMs = eveningOn ? eveningMs(eveningIdx, now - eveningStart) : now;   // synthetic during E
  // The evening's scene board while E runs (the tracker is the evening's too), a mock's teams during a mock.
  if (curBoard->b.n == 0) Con.println("no teams");
  for (int i = 0; i < curBoard->b.n; i++) printTeamLine(*curBoard, i, modelMs);
  const Card &c = loggedCard;
  Con.printf("card=%s %s for %us of %us F=%s mode=%s anim=%s\n", cardKindName(c.kind), teamName(c.team),
                (unsigned)((modelMs - director.cardStartMs()) / 1000),
                (unsigned)(c.dwellMs / 1000),
                teamName(director.featured()), director.liveMode() ? "live" : "idle",
                player.active() ? teamName(player.currentTeam()) : "-");
  char weatherLine[100];
  relayWeatherStatus(weatherLine, sizeof weatherLine, netClockPlausible() ? (int64_t)time(nullptr) : 0);
  Con.printf("%s\n", weatherLine);
  char skyLine[64];
  skyStatusLine(skyLine, sizeof skyLine, sky, netClockPlausible() ? (int64_t)time(nullptr) : 0);
  Con.printf("%s\n", skyLine);
  char alertLine[100];
  relayAlertStatus(alertLine, sizeof alertLine, netClockPlausible() ? (int64_t)time(nullptr) : 0);
  Con.printf("%s\n", alertLine);
  char net[200];
  netDescribe(net, sizeof net);
  Con.printf("%s\n", net);
  if (eveningOn)
    Con.printf("evening: scene %s (%d/%d), %us in (E stops, n / p step)\n", eveningScene(eveningIdx).name,
                  eveningIdx + 1, eveningSceneCount(), (unsigned)((now - eveningStart) / 1000));
  Con.printf("safe mode=%s brightness=%u%s\n", healthSafeMode() ? "ACTIVE" : "off", currentBrightness(),
                manualBrightness ? " (manual, x resumes auto)" : "");
  Con.printf("polls=%u last=%s http=%d fails=%d lastGood=%s next=%us mock=%s uptime=%us heap=%u\n",
                (unsigned)st.polls, st.polls ? (st.lastOk ? "ok" : "FAIL") : "-", st.lastHttp, st.fails,
                st.lastGoodMs ? (String((now - st.lastGoodMs) / 1000) + "s ago").c_str() : "never",
                (unsigned)(st.nextPollInMs / 1000), st.mock ? "on" : "off", (unsigned)(now / 1000),
                (unsigned)ESP.getFreeHeap());
}

static void showCalibration() {
  setBrightnessRaw(calLevel);
  frame.clear(rgb(255, 255, 255));
  displayPresent(frame);
  haveShown = false;
  Con.printf("brightness=%u (%d%%)\n", calLevel, pct(calLevel));
}

static void leaveOverride() {
  if (override_ == Override::Calibration) {
    setBrightnessCapped(dayLevel());
    Con.printf("calibration off; brightness restored to day level %u, automatic day/night resumes\n", dayLevel());
  }
  fader.jumpTo(currentBrightness());   // whatever is on the panel now: auto dimming fades on from there
  manualBrightness = false;
  override_ = Override::None;
  haveShown = false;   // redraw the normal screen
}

static void cycleTest() {
  if (override_ == Override::Calibration) {
    setBrightnessCapped(dayLevel());
    fader.jumpTo(dayLevel());
  }
  if (override_ == Override::None) override_ = Override::TestOrientation;
  else if (override_ == Override::TestOrientation) override_ = Override::TestBars;
  else {
    leaveOverride();
    Con.println("test screens off");
    return;
  }
  frame.clear();
  if (override_ == Override::TestOrientation) drawOrientation(frame);
  else drawColorBars(frame);
  displayPresent(frame);
  haveShown = false;
  Con.println(override_ == Override::TestOrientation ? "test: ORIENTATION" : "test: COLOR BARS");
}

static void calStep(int delta) {
  if (override_ != Override::Calibration) {
    int v = (int)currentBrightness() + delta;
    if (v < CAL_MIN) v = CAL_MIN;
    setBrightnessCapped((uint8_t)v);
    fader.jumpTo(currentBrightness());
    manualBrightness = true;   // auto dimming would fight this: paused until x
    Con.printf("screen brightness=%u (%d%%), cap %u (automatic day/night paused; x resumes)\n", currentBrightness(),
                  pct(currentBrightness()), BRIGHTNESS_CAP);
    return;
  }
  int v = (int)calLevel + delta;
  if (v < CAL_MIN) v = CAL_MIN;
  if (v > CAL_MAX) v = CAL_MAX;
  calLevel = (uint8_t)v;
  showCalibration();
}

// Jump to demo step `index` (wraps): drop any animation in flight, restart the step clock, log its name.
static void demoGoto(int index) {
  const int n = demoStepCount();
  demoIdx = ((index % n) + n) % n;
  player.stop();
  demoStepStart = millis();
  demoAnimStarted = false;
  haveShown = false;
  Con.printf("demo: %s\n", demoStep(demoIdx).name);
}

static void stopDemo() {
  if (!demoOn) return;
  demoOn = false;
  player.stop();
  haveShown = false;
  Con.println("demo off");
}

static void startDemo() {
  if (healthSafeMode()) {
    Con.println("safe mode: demo is disabled (animations are off)");
    return;
  }
  leaveOverride();
  stopEvening("demo");
  relayEndAlertSamples();
  player.stop();
  demoOn = true;
  demoIdx = 0;
  demoStepStart = demoStartedAt = millis();
  demoAnimStarted = false;
  haveShown = false;
  Con.println("demo on (d again to stop)");
  Con.printf("demo: %s\n", demoStep(0).name);
}

// ---------------------------------------------------------------- scripted evening (serial E)
static void eveningEnter(int i, uint32_t realMs) {
  eveningIdx = i;
  eveningStart = realMs;
  eveningBoard(i, eveningKept);
  localizeBoard(eveningKept.b);
  haveShown = false;
  Con.printf("evening: %s\n", eveningScene(i).name);
}

// A clean evening model started at scene i, primed with the earlier scenes (their transitions seen, their event ids
// handled), so the scene plays as it does in the full run (`p`, and the start at scene 0).
static void eveningRestartAt(int i) {
  tracker = PhaseTracker();
  director = Director();
  alt = AltTracker();
  player.stop();
  player.clearMock();
  eveningPrime(i, tracker, player, alt, eveningKept);
  restartGate.reset();
  haveLoggedCard = false;
  eveningEnter(i, millis());
}

static void stopEvening(const char *why) {
  if (!eveningOn) return;
  eveningOn = false;
  player.stop();
  player.clearMock();
  eveningSession.update(false, tracker, director);   // the live tracker and director as they were at E
  alt = savedAlt;
  restartGate.reset(player.lastEnd());
  haveLoggedCard = false;
  fader.jumpTo(currentBrightness());   // synthetic ms are gone: the fader restarts on real millis
  curBoard = &board;
  haveShown = false;
  Con.printf("evening off (%s): live data, automatic brightness\n", why);
}

static void startEvening() {
  if (healthSafeMode()) {
    Con.println("safe mode: the evening is disabled (animations are off)");
    return;
  }
  leaveOverride();
  stopDemo();
  relayEndAlertSamples();
  eveningSession.update(true, tracker, director);   // saved; restored by stopEvening
  savedAlt = alt;
  fader.jumpTo(currentBrightness());
  eveningOn = true;
  Con.println("evening on: Sat 12/12, Sabres 7:00 PM vs SEA, Amerks 7:05 PM at HFD (E stops, n / p step)");
  eveningRestartAt(0);
}

// Next scene when the current one has run its length; the end of the last scene ends the evening.
static void eveningAdvance(uint32_t realMs) {
  if (!eveningOn || realMs - eveningStart < eveningScene(eveningIdx).ms) return;
  if (eveningIdx + 1 >= eveningSceneCount()) stopEvening("last scene ended");
  else eveningEnter(eveningIdx + 1, realMs);   // synthetic time only moves forward: the model keeps running
}

// Serial `A`: the sample weather alerts, on or off. Not over a test screen that stands in for the games; a mock and a live
// game are fine, and whether a game is shown live picks the samples.
static void toggleAlertSamples() {
  if (!relayAlertSampling()) {
    const char *why = healthSafeMode() ? "safe mode: the alert samples are off"
                      : eveningOn      ? "the evening is running: E stops it"
                      : demoOn         ? "the demo is running: d stops it"
                                       : nullptr;
    if (why) {
      Con.println(why);
      return;
    }
    leaveOverride();
  }
  switch (relayToggleAlertSamples(netClockPlausible() ? (int64_t)time(nullptr) : 0, tracker.anyLive(),
                                  relayStatus().mock)) {
    case SampleToggle::Started:
      Con.println("alert samples on for 3 min: first as new, then in turn (A again ends them)");
      break;
    case SampleToggle::Ended: Con.println("alert samples off"); break;
    case SampleToggle::NoClock: Con.println("alert samples: the clock is not set yet"); break;
    case SampleToggle::RealAlert: Con.println("alert samples: a real new alert is waiting to be shown"); break;
  }
}

static void printRestart(const char *what, const PanelRestartResult &r) {
  Con.printf("panel: %s #%u: %s, dark %u us, with redraw %u us\n", what, (unsigned)displayRestartStats().restarts,
                !r.ok ? "FAILED (no panel)" : r.rebuilt ? "rebuilt" : "in place (low memory)", (unsigned)r.darkUs,
                (unsigned)r.totalUs);
}

static void forcePanelRestart() {
  if (otaUpdating(nullptr)) {
    Con.println("panel: an OTA update is running; restart refused");
    return;
  }
  const PanelRestartResult r = displayRestart();
  lastPanelRestartMs = millis();   // the periodic one counts from here
  printRestart("restart", r);
}

static void printPanelHealth() {
  char why[96];
  if (displayHealthy(why, sizeof why)) Con.println("panel health: ok");
  else Con.printf("panel health: FAIL: %s\n", why);
}

// Serial `I <n>`: n full restarts back to back. Each frees and re-allocates the panel's frame buffers, DMA descriptors
// and GDMA channel, so a leak shows as a falling free heap (other tasks, e.g. a relay poll, can move it by a few
// hundred bytes either way). The DMA-capable figure is where the frame buffers live.
static void stressPanelRestart(const char *arg) {
  if (otaUpdating(nullptr)) {
    Con.println("panel: an OTA update is running; stress refused");
    return;
  }
  int n = PANEL_STRESS_DEFAULT;
  if (*arg) {
    char *end = nullptr;
    const long v = strtol(arg, &end, 10);
    if (!end || *end || v < 1) {
      Con.printf("usage: I <n>   (1..%d)\n", PANEL_STRESS_MAX);
      return;
    }
    n = v > PANEL_STRESS_MAX ? PANEL_STRESS_MAX : (int)v;
  }
  const uint32_t heap0 = ESP.getFreeHeap();
  const uint32_t dma0 = heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  const uint32_t blk0 = heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  Con.printf("panel stress: %d restarts; before: heap %u, DMA heap %u (largest block %u)\n", n, (unsigned)heap0,
                (unsigned)dma0, (unsigned)blk0);
  Serial.flush();
  const uint32_t t0 = millis();
  uint32_t maxDark = 0, maxTotal = 0;
  int rebuilt = 0, failed = 0;
  for (int i = 0; i < n; i++) {
    wdtFeed();
    const PanelRestartResult r = displayRestart();
    if (r.darkUs > maxDark) maxDark = r.darkUs;
    if (r.totalUs > maxTotal) maxTotal = r.totalUs;
    rebuilt += r.rebuilt;
    failed += !r.ok;
  }
  const uint32_t ms = millis() - t0;
  lastPanelRestartMs = millis();
  const uint32_t heap1 = ESP.getFreeHeap();
  const uint32_t dma1 = heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  const uint32_t blk1 = heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  Con.printf("panel stress: done in %u ms (%d rebuilt, %d in place, %d failed); max dark %u us, max with redraw %u us\n",
                (unsigned)ms, rebuilt, n - rebuilt - failed, failed, (unsigned)maxDark, (unsigned)maxTotal);
  Con.printf("panel stress: after:  heap %u (%+d), DMA heap %u (%+d), largest block %u (%+d)\n", (unsigned)heap1,
                (int)(heap1 - heap0), (unsigned)dma1, (int)(dma1 - dma0), (unsigned)blk1, (int)(blk1 - blk0));
  printPanelHealth();
}

// Every PANEL_HEALTH_CHECK_MS: register health check; then the 5-minute timer. Runs after this pass's frame is on the
// panel, so a restart redraws the current screen.
static void panelSelfHeal(bool otaBusy) {
  const uint32_t now = millis();
  if (now - lastHealthCheckMs >= PANEL_HEALTH_CHECK_MS) {
    lastHealthCheckMs = now;
    char why[96];
    if (displayHealthy(why, sizeof why)) {
      healthBad = 0;
    } else if (++healthBad == 1) {
      Con.printf("panel health: FAIL: %s\n", why);
    }
    if (panelHealthRestartDue(now, lastHealthRestartMs, healthBad, otaBusy)) {
      Con.printf("panel health: %d failed checks in a row, restarting the display\n", healthBad);
      const PanelRestartResult r = displayRestart(true);
      lastHealthRestartMs = lastPanelRestartMs = millis();
      healthBad = 0;
      printRestart("health restart", r);
      return;
    }
  }
  // A playing sound also defers the timer: its buffers would sit in the hole the panel's must go back into.
  if (panelReinitDue(now, lastPanelRestartMs, player.active() || soundPlaying() != Sound::None, otaBusy)) {
    const PanelRestartResult r = displayRestart();
    lastPanelRestartMs = millis();
    if (!r.ok || !r.rebuilt) printRestart("timer restart", r);   // the normal case stays quiet (counted in S)
  }
}

static Sound ownSoundOfPicked(Sound s);   // below, with the team list

// `N on | off | vol <n>`: the same settings as on the page, for a board that is on no network. False: not one of these.
static bool soundSetting(const char *arg) {
  char json[40];
  if (!strcmp(arg, "on") || !strcmp(arg, "off")) {
    snprintf(json, sizeof json, "{\"sound\":{\"on\":%s}}", strcmp(arg, "on") ? "false" : "true");
  } else if (!strncmp(arg, "vol ", 4)) {
    snprintf(json, sizeof json, "{\"sound\":{\"vol\":%d}}", atoi(arg + 4));   // 10..100 is checked by the settings
  } else {
    return false;
  }
  SettingsError err;
  if (settingsPatch(json, strlen(json), err) == ApplyResult::Ok) soundSetVolume(settings().soundVol);
  return true;
}

// Serial / web `N <type>`: a test, so neither the switch nor quiet hours count.
static void soundCommand(const char *arg) {
  if (!*arg) {
    const Settings &cfg = settings();
    Con.printf("sound: %s, volume %u%%, quiet %02d:%02d-%02d:%02d%s\n", cfg.soundOn ? "on" : "off", cfg.soundVol,
               cfg.quietStartMin / 60, cfg.quietStartMin % 60, cfg.quietEndMin / 60, cfg.quietEndMin % 60,
               soundQuiet(cfg.quietStartMin, cfg.quietEndMin, realEpoch()) ? " (quiet now)" : "");
    soundPrintHardware();
  } else if (!strcmp(arg, "stop")) {
    soundStop();
  } else if (soundSetting(arg)) {
    soundCommand("");   // shows what is saved now
  } else if (soundForCommand(arg) == Sound::None) {
    Con.println("usage: N <td|fg|goal|win> | N stop | N on | N off | N vol <10..100> | N");
  } else if (healthSafeMode()) {
    Con.println("safe mode: sounds are off");
  } else {
    Sound s = soundForCommand(arg);
    s = ownSoundOfPicked(s);
    soundPlay(s, "test");
  }
}

static void handleLine(char *line) {   // "m <name>", "a <type>", "N <type>", "u", "u!", "D <name>" or "I <n>"
  char *arg = line + 1;
  while (*arg == ' ') arg++;
  char *end = arg + strlen(arg);
  while (end > arg && (end[-1] == ' ' || end[-1] == '\r')) *--end = 0;
  if (line[0] == 'I') {
    stressPanelRestart(arg);
    return;
  }
  if (line[0] == 'N') {
    soundCommand(arg);
    return;
  }
  if (line[0] == 'u') {
    if (!*arg) otaRequestCheck(false);
    else if (!strcmp(arg, "!")) otaRequestCheck(true);
    else Con.println("usage: u | u!");
    return;
  }
  if (line[0] == 'D') {
    if (!*arg || !strcmp(arg, "list")) {
      for (int i = 0; i < demoStepCount(); i++) Con.printf("  %s\n", demoStep(i).name);
      return;
    }
    const int idx = demoFindStep(arg);
    if (idx < 0) {
      Con.printf("no demo step \"%s\" (D list = names)\n", arg);
    } else {
      if (!demoOn) startDemo();
      if (demoOn) demoGoto(idx);   // startDemo refuses in safe mode
      demoStartedAt = millis();   // stepping by hand restarts the timeout
    }
    return;
  }
  if (line[0] == 'a') {
    const AnimId id = animForCommand(arg);
    if (id == AnimId::None) {
      Con.println("usage: a <td|pat|2pt|fg|safety|int|fumble|take|win>");
    } else if (healthSafeMode()) {
      Con.println("safe mode: animations are off");
    } else if (eveningOn) {
      Con.println("the evening is running (its queue is on scene time): E stops it");
    } else {
      leaveOverride();
      player.playDirect(id, millis());
      Con.printf("animation: %s\n", animFor(id)->name);
    }
    return;
  }
  if (!*arg) {
    Con.println("usage: m <id>=<case> ... | m <bills case> | m list | m live");
  } else if (!strcmp(arg, "list")) {
    relayListMocks();
  } else {
    relayShowMock(arg);
  }
}

static void handleChar(char c) {
  switch (c) {
    case 'h': case '?': printHelp(); break;
    case 's': printStatus(); break;
    case 'S': healthPrintSummary(); break;
#ifdef BB_DEV_TOOLS
    // Dev-board-only fault injection for testing the watchdog and the crash fallback (not in mom builds).
    case 'P':
      Con.println("dev: abort() -> panic reset (counts as a crash)");
      Serial.flush();
      abort();
      break;
    case 'K':
      Con.println("dev: OE pin taken from LCD_CAM and held high (panel dark); the health check should restart it");
      displayInjectFault(1);
      break;
    case 'J':
      Con.println("dev: FM6126A registers rewritten with output enable OFF; expect dark until the timer or i");
      displayInjectFault(2);
      break;
    case 'H':
      Con.println("dev: hanging the loop task for 40 s (task watchdog should reset at 30 s)");
      Serial.flush();
      { const uint32_t t0 = millis(); while (millis() - t0 < 40000) { } }
      Con.println("dev: hang ended WITHOUT a watchdog reset (unexpected)");
      break;
#endif
    case 'r':
      if (eveningOn) Con.println("the evening is running: E stops it");
      else if (relayStatus().mock) Con.println("a mock is showing: use \"m live\" to go back to real data");
      else {
        relayForcePoll();
        Con.println("polling now");
      }
      break;
    case 'n': case 'p':
      if (eveningOn) {
        if (c == 'p') eveningRestartAt(eveningIdx > 0 ? eveningIdx - 1 : 0);
        else if (eveningIdx + 1 >= eveningSceneCount()) stopEvening("n after the last scene");
        else eveningEnter(eveningIdx + 1, millis());
      } else if (demoOn) {
        demoGoto(demoIdx + (c == 'n' ? 1 : -1));
        demoStartedAt = millis();   // stepping by hand restarts the timeout
      } else {
        Con.println("n / p step the demo (d) or the evening (E): start one first");
      }
      break;
    case 'A': toggleAlertSamples(); break;
    case 'E':
      if (eveningOn) stopEvening("E");
      else startEvening();
      break;
    case 'd':
      if (demoOn) stopDemo();
      else startDemo();
      break;
    case 'W': netEraseAndReboot(); break;
    case 'Y': settingsToggleAhl(); break;
    case 't': cycleTest(); break;
    case 'w':
      if (override_ != Override::Calibration) {
        override_ = Override::Calibration;
        calLevel = CAL_START;
        Con.println("Calibration: full white, max = BRIGHTNESS_CAP (raise only with a USB meter, < 2.5 A)");
      }
      showCalibration();
      break;
    case '+': case '=': calStep(CAL_STEP); break;
    case '-': case '_': calStep(-(int)CAL_STEP); break;
    case 'c':
      Con.printf("BRIGHTNESS_CAP=%u (%d%%), day=%u night=%u, current=%u (%d%%)\n", BRIGHTNESS_CAP, pct(BRIGHTNESS_CAP),
                    dayLevel(), (unsigned)pctToLevel(settings().nightPct), currentBrightness(), pct(currentBrightness()));
      break;
    case 'C': settingsPrint(); break;
    case 'x': leaveOverride(); break;
    case 'v': otaPrintInfo(); break;
    case 'i': forcePanelRestart(); break;
    case 'k': printPanelHealth(); break;
    case '\r': case '\n': case ' ': break;
    default: Con.printf("unknown command '%c' (h for help)\n", c); break;
  }
}

// The one command entry for serial and the web page: "m …", "a …", "N …", "u", "u!", "D …" and "I …" are line commands, any other
// single character is a key command.
void runCommand(const char *line) {
  if (!line || !*line) return;
  if (strchr("mauDIN", line[0])) {
    char copy[256];   // handleLine trims in place
    strncpy(copy, line, sizeof copy - 1);
    copy[sizeof copy - 1] = 0;
    handleLine(copy);
  } else if (!line[1]) {
    handleChar(line[0]);
  } else {
    Con.printf("unknown command \"%s\" (h for help)\n", line);
  }
}

// Single keys act immediately (the monitor sends each keystroke); 'm' starts a line that ends at Enter.
static void pollSerial() {
  static char line[256];   // m with six teams and the relay's case names fits
  static size_t len = 0;
  static bool lineMode = false;
  while (Serial.available()) {
    const char c = (char)Serial.read();
    if (!lineMode) {
      if (c == 'm' || c == 'a' || c == 'u' || c == 'D' || c == 'I' || c == 'N') {
        lineMode = true;
        len = 0;
        line[len++] = c;
        Con.print(c);
      } else {
        const char key[2] = {c, 0};
        runCommand(key);
      }
      continue;
    }
    if (c == '\n' || c == '\r') {
      Con.println();
      line[len] = 0;
      lineMode = false;
      runCommand(line);
    } else if ((c == 8 || c == 127) && len > 1) {
      len--;
      Con.print("\b \b");
    } else if (c >= 32 && len < sizeof line - 1) {
      line[len++] = c;
      Con.print(c);
    }
  }
}

// ---------------------------------------------------------------- normal screens + animations
// Show `frame` on the panel only when it changed (the countdown/clock change every second).
static void presentIfChanged() {
  if (!haveShown || memcmp(frame.rgb, shown.rgb, sizeof frame.rgb) != 0) {
    displayPresent(frame);
    memcpy(shown.rgb, frame.rgb, sizeof frame.rgb);
    haveShown = true;
  }
  otaNoteScreenPresented();   // rollback gate: this image has drawn a real screen
}

// Draws the current animation position into `frame` (baked frame, or the dynamic live/final last frame).
// A hockey tail is drawn from `h` for the animation's own team (renderAnimPos); Bills tails from `s`.
static void drawAnimation(const AnimPos &pos, const BillsState &s, const SelectInput &in, const HockeyState &h) {
  renderAnimPos(frame, pos, s, in, h);
}

static void runDemo(uint32_t now) {
  const DemoStep &step = demoStep(demoIdx);
  BillsState s;
  SelectInput in;
  demoPrepare(step, now - demoStepStart, s, in);
  HockeyState h;
  if (demoStepIsHockey(step)) demoPrepareHockey(step, h);   // tail state of a hockey animation step
  bool done = false;
  if (step.anim == AnimId::None) {
    if (demoStepIsHockey(step)) demoRenderHockey(frame, step, now - demoStepStart);
    else renderScreen(frame, chooseScreen(s, in), s, in);
    done = now - demoStepStart >= step.ms;
  } else {
    if (!demoAnimStarted) {
      player.playDirect(step.anim, now, 0, demoStepTeam(step));
      demoAnimStarted = true;
    }
    player.update(BILLS_FEATURED, now);
    const AnimPos pos = player.position(now);
    if (pos.active) drawAnimation(pos, s, in, h);
    else done = true;
  }
  drawAddress(step.anim != AnimId::None);
  presentIfChanged();
  if (done) demoGoto(demoIdx + 1);
}

// A hold, else the schedule. The hold runs on the real clock, never on the evening's or a mock's time.
static BrightnessNow brightnessInUse() {
  const int64_t realNow = netClockPlausible() ? (int64_t)time(nullptr) : 0;
  return brightnessNow(settings(), scheduleEpoch, scheduleLive, brightnessHold(), realNow);
}

BrightnessNow boardBrightness() {
  BrightnessNow b = brightnessInUse();
  if (override_ != Override::None || manualBrightness) {
    b.why = BrightnessWhy::Manual;
    b.pct = (uint8_t)((currentBrightness() * 100 + BRIGHTNESS_CAP / 2) / BRIGHTNESS_CAP);
  }
  return b;
}

// Brightness target (SPEC 8.7), faded in over ~2 s. A slider being dragged on the settings page comes first (on the real
// clock: `nowMs` is scene time during the evening), then a hold, then the schedule; calibration and + / - beat them all.
static void applyAutoBrightness(uint32_t nowMs, int64_t epoch, bool liveEarly) {
  scheduleEpoch = epoch;
  scheduleLive = liveEarly;
  const uint8_t target = pctToLevel(brightnessInUse().pct);   // every pass, so a hold ends on time
  uint8_t level = 0;
  const bool previewing = brightnessPreviewActive(millis(), level);
  if (override_ != Override::None || manualBrightness) return;
  if (previewing) {
    fader.jumpTo(level);   // at once; the fade back to the schedule starts from here
    faderStarted = true;
    if (level != currentBrightness()) setBrightnessCapped(level);
    return;
  }
  if (!faderStarted) {   // first pass: no fade
    fader.begin(target);
    faderStarted = true;
  }
  const uint8_t v = fader.update(target, nowMs);
  if (v != currentBrightness()) setBrightnessCapped(v);
}

// The event queue started an animation: its sound, if it has one and may be heard now.
static void onEventStart(const EventStart &e) {
  static SoundPolicy policy;
  const Settings &cfg = settings();
  SoundScene s;
  s.on = cfg.soundOn;
  s.quietStartMin = cfg.quietStartMin;
  s.quietEndMin = cfg.quietEndMin;
  s.now = realEpoch();
  s.safeMode = healthSafeMode();
  s.updating = otaInstalling();
  s.playing = soundPlaying();
  s.nowMs = millis();   // not the queue's clock, which is the scene's during the evening
  Sound sound = Sound::None;
  const SoundSkip skip = policy.decide(e, s, sound);
  if (skip == SoundSkip::Play) {
    if (cfg.soundOwn) sound = soundOwn(sound, e.team);
    if (soundPlay(sound, teamName(e.team))) policy.started(s.nowMs);
  } else if (skip != SoundSkip::Silent && skip != SoundSkip::Off) {
    Con.printf("sound: %s not played: %s\n", soundName(soundFor(e.anim)), soundSkipText(skip));
  }
}

// Event queue log (one line per non-ignored team decision).
static void logEvent(Team t, const char *type, const char *id, EventDecision d) {
  const char *kind = isLeague(t, League::Nfl) ? billsOf(curBoard->b).eventKind : "";
  Con.printf("event %s %s%s%s id=%s -> %s%s\n", teamName(t), type, kind[0] ? "/" : "", kind, id,
                d == EventDecision::Started  ? "playing"
                : d == EventDecision::Queued ? "queued"
                                             : "recorded (not played)",
                logMock ? " (mock, not saved)" : "");
}

// The picked teams, once per loop pass. A change reaches the relay task (which drops, keeps and polls), and stops what the
// event queue still holds of a team that left, even while no board can be shown. Everything else follows the teams of the
// board it is given.
static TeamList picked;

// What a test of `s` plays: the board's own sound if a picked team has one, as its next score would.
static Sound ownSoundOfPicked(Sound s) {
  if (settings().soundOwn)
    for (Team t : picked)
      if (soundOwn(s, t) != s) return soundOwn(s, t);
  return s;
}
// The settings of the weather, the sun and moon and the alerts, once per loop pass: the relay task drops and refetches,
// and the sun is worked out again, by themselves when they change.
static void syncWeather() {
  const Settings &cfg = settings();   // safe mode: no place
  relaySetWeather(cfg.place, cfg.weatherShow);
  relaySetAlerts(cfg.place, cfg.alertsShow);
  sky.set(cfg.place, cfg.skyShow);
}
static void syncTeams() {
  Team t[MAX_TEAMS];
  const int n = activeTeams(t);
  const TeamList now(t, n);
  if (now == picked) return;
  picked = now;
  relaySetTeams(picked);
  if (!relayStatus().mock && !eveningOn && !demoOn) player.keepOnly(picked.t, picked.n);
  char url[BOARD_URL_MAX];
  boardUrl(url, sizeof url, "", picked);
  Con.printf("teams changed: %s\n", strchr(url, '=') + 1);
}

static void drawNormal() {
  const uint32_t realMs = millis();
  if (demoOn && testScreenExpired(demoStartedAt, realMs, TEST_SCREEN_TIMEOUT_MS)) {
    Con.println("demo: 10 min up, back to live data");
    stopDemo();
  }
  if (demoOn) {
    alertScreenFree = false;
    runDemo(realMs);
    return;
  }
  eveningAdvance(realMs);
  // `ms` / `now`: the one clock for the tracker, director, queue, alt tracker, cards and brightness. Real millis and
  // NTP normally; synthetic scene time while the evening runs (ruling P2).
  uint32_t ms = realMs;
  int64_t now = 0;
  bool mock = false;
  bool have = true;
  bool oldNews = false;   // the board came after a long silence: its events play without a sound
  const RelayStatus st = relayStatus();
  if (eveningOn) {
    const uint32_t el = realMs - eveningStart;
    ms = eveningMs(eveningIdx, el);
    now = eveningEpoch(eveningIdx, el);
    eveningStamp(eveningKept, ms, now);   // every block fresh each loop; the relay board is not read
    mock = true;
    lastOnlineMs = realMs;
  } else {
    have = relayGetBoard(board, &mock, &oldNews);   // false (board untouched) until any block was ever valid
    if (have) localizeBoard(board.b);      // our own copy: game days and times in the board's zone
    // Entering a mock saves the tracker and director; leaving it ("m live") restores them, so the mock's states and
    // frozen ts never leak into the real view (R7).
    if (mockSession.update(mock, tracker, director) == MockSession::Edge::Left) player.clearMock();
    if ((netConnected() && st.fails == 0) || st.mock) lastOnlineMs = realMs;
    // Board clock (NTP, else 0 = unknown). A mock shows its own frozen time so fixtures stay reproducible.
    now = (mock && board.b.ts) ? board.b.ts : (netClockPlausible() ? (int64_t)time(nullptr) : 0);
  }
  // System screens keep chooseScreen's priority: portal, safe mode, offline > 2 min, then Splash while no team block
  // was ever valid. An invalid Bills block never reaches chooseScreen's game rules, so it returns Splash otherwise.
  static const BillsState noBlock;
  const bool safe = healthSafeMode();
  SelectInput sys;
  sys.portalOpen = netPortalOpen();
  sys.offlineLong = olderThan(lastOnlineMs, realMs, OFFLINE_SCREEN_MS);
  sys.safeMode = safe;
  sys.phaseMs = ms;
  const ScreenKind sk = chooseScreen(noBlock, sys);
  if (!have) {
    // No board yet: the tracker, director, queue and alt tracker wait for the first one. Ticking the director on an
    // empty board would start the 60 s clock-only card and hold it after data lands (I1); `board` may still hold a
    // mock left by "m live" before the first good poll, which must never reach the queue or NVS (M4).
    alertScreenFree = false;
    applyAutoBrightness(ms, now, false);
    slotClock.update(Card(), false, ms);   // no card on screen
    if (!drawAddress(false)) renderScreen(frame, sk, noBlock, sys);
    presentIfChanged();
    return;
  }
  const KeptBoard &kb = eveningOn ? eveningKept : board;
  curBoard = &kb;

  // Phases, then the director (the held-final dwell is read from the tracker's latest update). The weather and sky cards
  // are only for the real board (no mock, no evening), the weather ones only while the weather is fresh.
  tracker.update(kb, now, ms);
  relayGetWeather(wx);
  IdleExtras extras;
  extras.weather = !mock && wxFresh(wx, now);
  extras.forecast = extras.weather && wx.days > 0;
  // Nothing is worked out for a mock or a live game, when the card cannot show.
  const SkyView *skyView = !mock && !tracker.anyLive() ? &sky.view(now) : nullptr;
  extras.sky = skyView && skyView->have;
  // Weather alerts. An alert card that ran its whole time on a free screen is marked shown before the alerts are read
  // again (model/alerts.h). They go by the real clock, also in a mock, where only samples show; none in the evening.
  const bool live = tracker.anyLive();
  const int64_t alertNow = netClockPlausible() ? (int64_t)time(nullptr) : 0;
  // Not on the evening's synthetic ms: a card left up at E would seem to have run its time.
  if (alertShow.finished(ms, live, alertScreenFree && !eveningOn)) relayAlertsSeen(alertShow.listed());
  if (eveningOn) alertView = AlertView();
  else relayGetAlerts(alertView, alertNow, live, mock);
  alertShow.update(alertView);
  alertShow.offer(extras, alertView, live, alertScreenFree);
  const Card card = director.tick(tracker, kb.b.list(), now, ms, extras);
  alertShow.card(card, director.cardStartMs(), alertView);
  if (!haveLoggedCard || !sameCard(card, loggedCard) || card.dwellMs != loggedCard.dwellMs) {
    // A held card restarting (same card) is not logged and resets nothing.
    Con.printf("[%lu.%lus] card %s %s %us (%s, F=%s)\n", (unsigned long)(realMs / 1000),
                  (unsigned long)(realMs % 1000 / 100),
                  cardKindName(card.kind), teamName(card.team), (unsigned)(card.dwellMs / 1000),
                  director.liveMode() ? "live" : "idle", teamName(director.featured()));
    haveLoggedCard = true;
  }
  loggedCard = card;
  uint64_t featuredMask = 0;
  for (int i = 0; i < kb.b.n; i++)
    if (director.isFeatured(kb.b.blocks[i].team)) featuredMask |= teamBit(kb.b.blocks[i].team);

  // Events. Safe mode (crash fallback): no animations; events are marked handled without playing, so a stale one
  // never replays when safe mode ends. Otherwise a new id plays once (mocks play but never persist) and the first
  // good block of each team after boot only records its id (SPEC 9 boot priming).
  if (safe) {
    player.skipAll(kb, mock, ms);
  } else {
    logMock = mock;
    player.onBoard(kb, featuredMask, ms, mock, oldNews);
    player.update(featuredMask, ms);
  }
  // A newly finished animation of an unfeatured team: the director goes back to the featured game (8.4), but only
  // once the queue is idle: R6's hold first (FG / SAFETY / TAKEAWAY), then any waiting event. A TD or goal has no
  // hold, so it restarts as soon as nothing plays or waits.
  const EventEnd &end = player.lastEnd();
  Team holdTeam = Team::Bills;
  const bool holding = player.holdActive(ms, holdTeam);
  if (restartGate.update(end, player.active(), holding, player.queuedCount()))
    director.restartAtFeatured();   // takes effect at the next tick
  alt.update(kb, end, ms);

  applyAutoBrightness(ms, now, tracker.liveEarly(now));

  const AnimPos pos = player.position(ms);
  const bool address = drawAddress(pos.active);
  // The card drawn this loop (None under a system screen, the address or an animation): its slot start drives the
  // intermission cycle.
  Card drawn;
  if (sk == ScreenKind::Splash && !pos.active && !address) {
    if (holding) {
      drawn.kind = CardKind::Peek;
      drawn.team = holdTeam;
    } else {
      drawn = card;
    }
  }
  // An alert card's slot is the director's: one new-alert card right after another starts again from its first page.
  const bool alertCard = drawn.kind == CardKind::Alert || drawn.kind == CardKind::AlertNew;
  slotClock.update(drawn, drawn.kind != CardKind::None && tracker.view(drawn.team).brk, ms,
                   alertCard ? director.cardStartMs() : 0);
  alertScreenFree = alertScreen.free(sk != ScreenKind::Splash || holding || address, pos.active, live, ms);
  if (address) {
    // already in `frame`
  } else if (sk != ScreenKind::Splash) {
    renderScreen(frame, sk, noBlock, sys);
  } else if (pos.active) {
    // Bills tails are drawn from the Bills block; a hockey tail from its own team's real block (review I4).
    const TeamView &bv = tracker.view(Team::Bills);
    SelectInput in;
    in.now = now;
    in.phaseMs = ms;
    in.liveStale = bv.stale;
    in.downPhase = (ms % (LIVE_CLOCK_MS + LIVE_DOWN_MS)) >= LIVE_CLOCK_MS;
    in.postSince = bv.postSince;
    renderAnimPos(frame, pos, billsOf(kb.b), in, hockeyOf(kb.b, pos.team));
  } else if (holding) {
    // R6: after an unfeatured FG / SAFETY / TAKEAWAY, that team's Peek card holds briefly.
    renderCard(frame, drawn, kb, tracker, alt, now, ms, slotClock.startMs());
  } else {
    renderCard(frame, card, kb, tracker, alt, alertCard ? alertNow : now, ms, slotClock.startMs(), &wx, skyView,
               &alertShow);
  }
  presentIfChanged();
}

// ---------------------------------------------------------------- Arduino
void setup() {
  Serial.begin(115200);
  soundBegin();    // the amplifier stays off
  healthBegin();   // classify this boot's reset reason and update the crash record (RTC memory) right away
  wdtBegin();      // 30 s task watchdog; this (loop) task is subscribed, relay/OTA tasks subscribe themselves
  delay(1500);  // give the USB-CDC host a moment to attach so the banner is seen
  settingsBegin();   // before anything that depends on the brightness, the time zone or the name
  printBanner();
  healthLogBoot();

  if (!displayBegin()) {
    Con.println("ERROR: display init failed (DMA buffer allocation?)");
    while (true) delay(1000);
  }
  setBrightnessCapped(dayLevel());   // the clock is not set yet
  screenSplash(frame);
  displayPresent(frame);

  Team t[MAX_TEAMS];
  const int nTeams = activeTeams(t);
  picked = TeamList(t, nTeams);
  player.begin(picked);   // loads the last played event id of each team from NVS
  player.setLog(logEvent);
  player.setOnStart(onEventStart);
  for (Team x : picked) Con.printf("%s: last played event \"%s\"\n", teamName(x), player.lastPlayedId(x));
  netBegin();
  relayBegin(picked);
  syncWeather();
  otaBegin();   // rollback gate + nightly update task
  lastOnlineMs = millis();
  lastPanelRestartMs = millis();
  lastHealthRestartMs = millis() - PANEL_HEALTH_MIN_GAP_MS;   // a broken panel may be restarted at once
  printPanelHealth();   // also proves the health check reads "ok" on a good panel
  if (BB_DEMO && !healthSafeMode()) startDemo();
}

void loop() {
  wdtFeed();
  wdtSupervise();   // aborts if the relay/OTA task has been stuck in a network call too long
  healthLoop(millis());
  pollSerial();
  webctlLoop();
  netLoop();
  syncTeams();
  syncWeather();
  soundSetVolume(settings().soundVol);
  int otaPct = 0;
  const bool otaBusy = otaUpdating(&otaPct);
  if (otaBusy) {   // download in progress (own task): show the UPDATING screen
    alertScreenFree = false;
    drawAddress(true);   // waits until this is over
    screenUpdating(frame, otaPct);
    presentIfChanged();
  } else if (override_ == Override::None) {
    drawNormal();
  } else {
    alertScreenFree = false;
    drawAddress(true);   // a test screen is up
  }
  // Loop task only: serial and web commands run in this task too, so nothing can draw during a rebuild.
  panelSelfHeal(otaBusy || otaUpdating(nullptr));
  delay(player.active() ? 5 : 20);
}
