#include "relay.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <NetworkClientSecure.h>
#include <string.h>

#include "config.h"
#include "console.h"
#include "net.h"
#include "model/due.h"
#include "model/ota_policy.h"
#include "model/mock_query.h"
#include "model/relay_url.h"
#include "model/sound_policy.h"
#include "ota.h"
#include "watchdog.h"

static SemaphoreHandle_t mtx = nullptr;
static KeptBoard latest;            // guarded by mtx
static NewsGap newsGap;             // guarded by mtx
static bool oldNews = false;        // guarded by mtx: what it said of the last good poll
static KeptBoard realLatest;        // guarded by mtx: real data kept aside while a mock is shown
static RelayStatus status;          // guarded by mtx
static Due nextPoll;                // task-private
static bool mockActive = false;     // guarded by mtx
static uint32_t mockSinceMs = 0;    // guarded by mtx: when the current mock went on screen
static TaskHandle_t pollTaskHandle = nullptr;   // for the stack high-water mark (serial S)

enum class Cmd : uint8_t { None, Force, Mock, List, Live };
static Cmd pending = Cmd::None;     // guarded by mtx
static char pendingArg[280];   // a mock query with six teams and the longest case names is 261 chars
static TeamList teams;              // guarded by mtx: the picked teams (relaySetTeams)
static TeamList polledTeams;        // task-private: the list of the last poll; another one polls at once
static BoardState reply;            // task-private: the reply being parsed (static: about 2.5 KB, off the task stack)
static WxKeeper weather;            // guarded by mtx
static AlertKeeper alerts;          // guarded by mtx

struct Lock {
  Lock() { xSemaphoreTake(mtx, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(mtx); }
};

// One HTTPS GET. Returns the HTTP status (200 = ok) or a negative HTTPClient error. The body is kept for 200, and
// for 400 when `keep400` is set (the relay answers an unknown mock name with 400 and the valid names). A body over
// `maxBody` is refused (-101). `timeoutMs` covers connecting and each read.
static int fetch(const char *url, bool insecure, String &body, bool keep400 = false,
                 uint32_t timeoutMs = HTTP_TIMEOUT_MS, size_t maxBody = 8192) {
  WdtBlocking blocking(WDT_SLOT_POLL);   // DNS + TLS + HTTP can outlast the 30 s feed interval: supervised instead
  NetworkClientSecure client;
  if (insecure) {
    // Only used to bootstrap the clock from the relay's `ts` when NTP is blocked (certificates cannot
    // be validated with the clock at 1970). The body is never displayed.
    client.setInsecure();
  } else {
    client.useBuiltinCACertBundle();   // the Arduino core's embedded Mozilla CA bundle
  }
  client.setTimeout(timeoutMs / 1000);
  if (timeoutMs < HTTP_TIMEOUT_MS) client.setHandshakeTimeout(timeoutMs / 1000);   // else the core's own, 120 s
  HTTPClient http;
  http.setConnectTimeout(timeoutMs);
  http.setTimeout(timeoutMs);
  http.setReuse(false);
  http.setUserAgent("SportsBoard/" FW_VERSION);
  if (!http.begin(client, url)) return -100;
  int code = http.GET();
  if (code == HTTP_CODE_OK || (keep400 && code == HTTP_CODE_BAD_REQUEST)) {
    // Six teams are under 4 KB (relay/test/v2.test.ts). A reply without a length is checked once it is in.
    if (http.getSize() > (int)maxBody) code = -101;
    else body = http.getString();
    if (body.length() > maxBody) code = -101;
  }
  http.end();
  return code;
}

// " nhl.chi=in nfl.buf=post", in the reply's order. Returns buf.
static const char *describeBlocks(const BoardState &b, char *buf, size_t n) {
  buf[0] = 0;
  for (int i = 0; i < b.n; i++) {
    const TeamBlock &t = b.blocks[i];
    const size_t len = strlen(buf);
    snprintf(buf + len, n - len, " %s=%s", catalog(t.team).id, t.valid() ? gameStateName(t.state()) : "-");
  }
  return buf;
}

static void logPoll(const char *what, int code, const BoardState *s, int backoffS) {
  if (s) {
    char blocks[128];
    Con.printf("%s ok http=%d%s poll=%ds stale=%d heap=%u\n", what, code, describeBlocks(*s, blocks, sizeof blocks),
                  s->poll, (int)s->stale, (unsigned)ESP.getFreeHeap());
  } else {
    Con.printf("%s FAIL http=%d (%s) retry=%ds heap=%u\n", what, code,
                  code < 0 ? HTTPClient::errorToString(code).c_str() : "bad status/body", backoffS,
                  (unsigned)ESP.getFreeHeap());
  }
}

// Epoch seconds for the merge's "over" test; 0 (unknown) until the clock is plausible.
static int64_t nowEpoch() { return netClockPlausible() ? (int64_t)time(nullptr) : 0; }

static bool doPollInner() {   // true = a good poll
  String body;
  char url[BOARD_URL_MAX];
  {
    Lock l;
    polledTeams = teams;
  }
  boardUrl(url, sizeof url, RELAY_BASE, polledTeams);
  int code = fetch(url, false, body);
  BoardState &s = reply;
  const bool ok = code == HTTP_CODE_OK && parseBoardV2(body.c_str(), body.length(), s);
  const uint32_t now = millis();
  if (ok) {
    netSetClockFromRelay(s.ts);
    {
      Lock l;
      mergeBoard(latest, s, teams.t, teams.n, now, nowEpoch());   // the list of now, not the one of the request
      oldNews = newsGap.goodReply(now);
      status.everOk = status.lastOk = true;
      status.lastHttp = code;
      status.fails = 0;
      status.polls++;
      status.lastGoodMs = now ? now : 1;
    }
    uint32_t wait = (uint32_t)s.poll;
    if (otaPollProves(s, polledTeams)) otaNoteGoodPoll();   // rollback gate
    else if (otaPendingVerify() && wait > PENDING_VERIFY_BACKOFF_MAX_S) wait = PENDING_VERIFY_BACKOFF_MAX_S;
    nextPoll.after(now, wait * 1000UL);
    logPoll("poll", code, &s, 0);
    return true;
  }

  int fails;
  {
    Lock l;
    fails = ++status.fails;
    status.failsTotal++;
    status.lastOk = false;
    status.lastHttp = code == HTTP_CODE_OK ? -102 : code;   // -102: 200 but unparsable body
    status.polls++;
  }
  const uint32_t backoff = pollBackoffSeconds(fails, otaPendingVerify());   // capped at 60 s while pending verify
  nextPoll.after(now, backoff * 1000UL);
  logPoll("poll", code == HTTP_CODE_OK ? -102 : code, nullptr, (int)backoff);

  // TLS cannot verify certificates while the clock is still 1970: if NTP is blocked, learn the time
  // from the relay (SPEC section 7) over an unverified connection, then retry normally.
  if (code < 0 && !netClockPlausible()) {
    String b2;
    int c2 = fetch(url, true, b2);
    if (c2 == HTTP_CODE_OK && parseBoardV2(b2.c_str(), b2.length(), s)) {
      netSetClockFromRelay(s.ts);
      nextPoll.after(millis(), 2000);
      Con.println("poll: clock bootstrapped from relay ts (insecure fetch, body discarded)");
    }
  }
  return false;
}

static bool doPoll() {
  const uint32_t t0 = millis();
  const bool ok = doPollInner();
  const uint32_t dur = millis() - t0;
  Lock l;
  if (dur > status.longestPollMs) status.longestPollMs = dur;
  return ok;
}

// A picked team's game is being shown live. Call with the mutex held.
static bool anyLiveLocked() {
  for (int i = 0; i < latest.b.n; i++)
    if (latest.b.blocks[i].live()) return true;
  return false;
}

// The weather alerts for the saved place, when they are due: after the score poll and before the weather, with their own
// short timeout; a failure only means asking again in 2 minutes. `polled` = the score poll of this pass succeeded: during
// a game that is the only time to ask, with a shorter timeout.
static void doAlerts(bool polled) {
  int lat, lon;
  uint32_t generation;
  bool live;
  {
    Lock l;
    live = anyLiveLocked();
    if (!alerts.mayFetch(status.lastOk, mockActive, live, polled, millis())) return;
    lat = alerts.lat();
    lon = alerts.lon();
    generation = alerts.generation();
  }
  AlertsReply r;
  int code;
  {
    String body;
    char url[128];
    alertsUrl(url, sizeof url, RELAY_BASE, lat, lon);
    code = fetch(url, false, body, false, live ? ALERT_LIVE_TIMEOUT_MS : ALERT_TIMEOUT_MS, ALERT_BODY_MAX);
    if (code == HTTP_CODE_OK && !parseAlerts(body.c_str(), body.length(), r)) code = -102;
  }
  {
    Lock l;
    alerts.done(generation, code == HTTP_CODE_OK, r, millis());
  }
  // Neither the URL (coordinates) nor the reply (ids, names of the area's alerts) is printed.
  Con.printf("alerts poll %s http=%d heap=%u\n", code == HTTP_CODE_OK ? (r.known ? "ok" : "ok (not known)") : "FAIL",
             code, (unsigned)ESP.getFreeHeap());
}

// The weather for the saved place, when it is due: after the score poll, never in place of one. Its own short timeout;
// a failure only means asking again in 5 minutes.
static void doWeather() {
  int lat, lon;
  uint32_t generation;
  {
    Lock l;
    // status.lastOk: only after a good score poll.
    if (!status.lastOk || !weather.mayFetch(mockActive, anyLiveLocked(), millis())) return;
    lat = weather.lat();
    lon = weather.lon();
    generation = weather.generation();
  }
  LocalReply r;
  int code;
  {
    String body;
    char url[128];
    localUrl(url, sizeof url, RELAY_BASE, lat, lon);
    code = fetch(url, false, body, false, WX_TIMEOUT_MS, WX_BODY_MAX);
    if (code == HTTP_CODE_OK && !parseLocal(body.c_str(), body.length(), r)) code = -102;
  }
  {
    Lock l;
    weather.done(generation, code == HTTP_CODE_OK, r, millis());
  }
  // The URL holds the coordinates: it is never printed.
  Con.printf("weather poll %s http=%d heap=%u\n", code == HTTP_CODE_OK ? (r.wx.have ? "ok" : "ok (none)") : "FAIL", code,
             (unsigned)ESP.getFreeHeap());
}

static void doMock(const char *query) {
  String body;
  char url[BOARD_URL_MAX];
  boardMockUrl(url, sizeof url, RELAY_BASE, query);
  int code = fetch(url, false, body);
  if (code == HTTP_CODE_OK && parseBoardV2(body.c_str(), body.length(), reply)) {
    {
      // R7: a mock replaces the whole board as is, teams included. No merge, never persisted, never primes.
      Lock l;
      if (!mockActive) realLatest = latest;   // restored by "m live"
      latest.b = reply;
      const uint32_t now = millis();
      stampFresh(latest, now);
      mockActive = status.mock = true;
      mockSinceMs = now;   // each new mock restarts the timeout
    }
    char blocks[128];
    Con.printf("mock \"%s\": showing it (%s ). \"m live\", reboot or 10 min to go back\n", query,
                  describeBlocks(reply, blocks, sizeof blocks));
  } else {
    Con.printf("mock \"%s\": failed http=%d (\"m list\" shows the names)\n", query, code);
  }
}

static void doList() {
  String body;
  char url[BOARD_URL_MAX];
  boardListUrl(url, sizeof url, RELAY_BASE);
  int code = fetch(url, false, body, true);   // "list" is not a case name, so the relay answers 400 + the names
  if (code == HTTP_CODE_OK || code == HTTP_CODE_BAD_REQUEST) {
    JsonDocument doc;
    if (deserializeJson(doc, body.c_str(), body.length()) || doc["valid"]["nfl"].isNull()) {
      Con.printf("mock list: unexpected reply http=%d\n", code);
      return;
    }
    static const char *const keys[3] = {"nfl", "nhl", "ahl"};
    for (const char *key : keys) {
      Con.printf("mock cases (%s):", key);
      for (JsonVariantConst n : doc["valid"][key].as<JsonArrayConst>())
        Con.printf(" %s", n.as<const char *>() ? n.as<const char *>() : "?");
      Con.println();
    }
  } else {
    Con.printf("mock list: failed http=%d\n", code);
  }
}

static void pollTask(void *) {
  wdtSubscribeSelf();
  for (;;) {
    wdtFeed();
    vTaskDelay(pdMS_TO_TICKS(100));
    const uint32_t now = millis();
    {
      Lock l;
      status.nextPollInMs = nextPoll.leftMs(now);
    }
    static bool wasConnected = false;
    const bool connected = netConnected();
    if (connected && !wasConnected) {
      nextPoll.now();
      {
        Lock l;
        status.fails = 0;
      }
      Con.println("poll: WiFi back, polling now");
    }
    wasConnected = connected;
    if (!connected) continue;
    // Give NTP a few seconds first: certificate checks need a sane clock.
    if (!netNtpSynced() && netConnectedForMs() < 10000) continue;

    Cmd cmd;
    char arg[sizeof pendingArg];
    {
      Lock l;
      cmd = pending;
      pending = Cmd::None;
      memcpy(arg, pendingArg, sizeof arg);
    }
    switch (cmd) {
      case Cmd::Mock: doMock(arg); continue;
      case Cmd::List: doList(); continue;
      case Cmd::Live: {
        // Restore the real state in the same step that clears the mock flag: otherwise the main loop sees the
        // mock's event as real until the next poll lands, plays it again and saves its id.
        Lock l;
        if (mockActive) latest = realLatest;
        mockActive = status.mock = false;
      }
        nextPoll.now();
        break;
      case Cmd::Force: nextPoll.now(); break;
      case Cmd::None: break;
    }
    bool mock;
    {
      Lock l;
      mock = mockActive;
      if (mock && testScreenExpired(mockSinceMs, now, TEST_SCREEN_TIMEOUT_MS)) {
        latest = realLatest;   // same restore as "m live", in the same step that clears the flag
        mockActive = status.mock = mock = false;
        nextPoll.now();
        Con.println("mock: 10 min up, back to live data");
      }
    }
    if (mock) continue;   // a mock stays on screen until "m live" or the timeout
    {
      Lock l;
      if (teams != polledTeams) nextPoll.now();   // also when the list changed while a poll was under way
    }
    bool polled = false;
    if (nextPoll.due(now)) polled = doPoll();
    // Right after a good poll, and also between polls when they come due: with no game coming up the score polls are
    // hours apart, and alerts and weather that old leave the screen. During a game alerts only right after one. Scores
    // first, then alerts, then weather.
    doAlerts(polled);
    doWeather();
  }
}

void relayBegin(const TeamList &list) {
  mtx = xSemaphoreCreateMutex();
  relaySetTeams(list);
  xTaskCreatePinnedToCore(pollTask, "relay", 16384, nullptr, 1, &pollTaskHandle, 0);
}

bool relayGetBoard(KeptBoard &out, bool *mock, bool *old) {
  Lock l;
  if (mock) *mock = status.mock;
  if (old) *old = oldNews;
  // Without teams there is no block to wait for: show the clock as soon as there is one to show.
  const bool have = latest.b.anyValid() || (!status.mock && teams.n == 0 && (status.everOk || netClockPlausible()));
  if (!have) return false;
  if (status.mock) stampFresh(latest, millis());   // a mock is never re-polled: a live one must not turn stale (M2)
  out = latest;
  return true;
}

void relaySetTeams(const TeamList &list) {
  Lock l;
  teams = list;
  keepTeams(mockActive ? realLatest : latest, list.t, list.n);   // a mock keeps its own teams
}

void relaySetWeather(const Place &p, bool show) {
  Lock l;
  weather.set(p, show);
}

void relayGetWeather(LocalWx &out) {
  Lock l;
  out = weather.wx();
}

void relayWeatherStatus(char *out, size_t n, int64_t now) {
  Lock l;
  wxStatusLine(out, n, weather, now, millis());
}

void relaySetAlerts(const Place &p, bool show) {
  Lock l;
  alerts.set(p, show);
}

void relayGetAlerts(AlertView &out, int64_t now, bool live, bool mock) {
  Lock l;
  alerts.view(out, now, millis(), live, mock);
}

void relayAlertsSeen(const AlertList &shown) {
  Lock l;
  for (int i = 0; i < shown.n; i++) alerts.seen(shown.a[i].id, millis());   // by id: a poll may have changed the list
}

SampleToggle relayToggleAlertSamples(int64_t now, bool live, bool mock) {
  Lock l;
  return alerts.toggleSamples(now, millis(), live, mock);
}

bool relayAlertSampling() {
  Lock l;
  return alerts.sampling();
}

void relayEndAlertSamples() {
  Lock l;
  alerts.endSamples();
}

void relayAlertStatus(char *out, size_t n, int64_t now) {
  Lock l;
  alertStatusLine(out, n, alerts, now, millis());
}

void relayOtaContext(OtaContext &c, bool pollGood, int64_t clock) {
  Lock l;
  otaBoardContext(c, latest.b, teams.n, status.mock, pollGood, clock);
}

uint32_t relayStackHeadroom() { return pollTaskHandle ? (uint32_t)uxTaskGetStackHighWaterMark(pollTaskHandle) : 0; }

RelayStatus relayStatus() {
  Lock l;
  return status;
}

static void post(Cmd c, const char *arg = "") {
  Lock l;
  pending = c;
  strncpy(pendingArg, arg, sizeof pendingArg - 1);
  pendingArg[sizeof pendingArg - 1] = 0;
}

void relayForcePoll() { post(Cmd::Force); }
void relayListMocks() { post(Cmd::List); }

void relayShowMock(const char *name) {
  char query[sizeof pendingArg];
  if (!strcmp(name, "live")) {
    post(Cmd::Live);
  } else if (mockQueryParse(name, query, sizeof query)) {
    post(Cmd::Mock, query);
  } else {
    Con.println("mock: m <id>=<case> ..., e.g. m nhl.chi=live ahl.roc=int_away, or m <bills case>; up to 6 teams (\"m list\" = the cases)");
  }
}
