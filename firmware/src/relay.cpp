#include "relay.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <NetworkClientSecure.h>
#include <string.h>

#include "config.h"
#include "console.h"
#include "net.h"
#include "model/ota_policy.h"
#include "model/mock_query.h"
#include "model/relay_url.h"
#include "ota.h"
#include "watchdog.h"

static SemaphoreHandle_t mtx = nullptr;
static KeptBoard latest;            // guarded by mtx
static KeptBoard realLatest;        // guarded by mtx: real data kept aside while a mock is shown
static RelayStatus status;          // guarded by mtx
static uint32_t nextPollAt = 0;     // task-private
static bool mockActive = false;     // guarded by mtx
static uint32_t mockSinceMs = 0;    // guarded by mtx: when the current mock went on screen
static TaskHandle_t pollTaskHandle = nullptr;   // for the stack high-water mark (serial S)

enum class Cmd : uint8_t { None, Force, Mock, List, Live };
static Cmd pending = Cmd::None;     // guarded by mtx
static char pendingArg[128];   // a mock query "bills=<32>&sabres=<32>&roc=<32>" is at most 117 chars

struct Lock {
  Lock() { xSemaphoreTake(mtx, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(mtx); }
};

// One HTTPS GET. Returns the HTTP status (200 = ok) or a negative HTTPClient error. The body is kept for 200, and
// for 400 when `keep400` is set (the relay answers an unknown mock name with 400 and the valid names).
static int fetch(const char *url, bool insecure, String &body, bool keep400 = false) {
  WdtBlocking blocking(WDT_SLOT_POLL);   // DNS + TLS + HTTP can outlast the 30 s feed interval: supervised instead
  NetworkClientSecure client;
  if (insecure) {
    // Only used to bootstrap the clock from the relay's `ts` when NTP is blocked (certificates cannot
    // be validated with the clock at 1970). The body is never displayed.
    client.setInsecure();
  } else {
    client.useBuiltinCACertBundle();   // the Arduino core's embedded Mozilla CA bundle
  }
  client.setTimeout(HTTP_TIMEOUT_MS / 1000);
  HTTPClient http;
  http.setConnectTimeout(HTTP_TIMEOUT_MS);
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.setReuse(false);
  http.setUserAgent("SportsBoard/" FW_VERSION);
  if (!http.begin(client, url)) return -100;
  int code = http.GET();
  if (code == HTTP_CODE_OK || (keep400 && code == HTTP_CODE_BAD_REQUEST)) {
    if (http.getSize() > 8192) code = -101;   // /board budget 2 KB
    else body = http.getString();
  }
  http.end();
  return code;
}

// GET /board (or its mock form when `mock` is a case name).
static void boardUrlBuf(char *buf, size_t n, const char *mock) { boardUrl(buf, n, RELAY_BASE, mock); }

static const char *blockName(const BillsState &b) { return b.valid ? gameStateName(b.state) : "-"; }
static const char *blockName(const HockeyState &b) { return b.valid ? gameStateName(b.state) : "-"; }

static void logPoll(const char *what, int code, const BoardState *s, int backoffS) {
  if (s) {
    Con.printf("%s ok http=%d bills=%s sabres=%s roc=%s poll=%ds stale=%d heap=%u\n", what, code,
                  blockName(s->bills), blockName(s->sabres), blockName(s->roc), s->poll, (int)s->stale,
                  (unsigned)ESP.getFreeHeap());
  } else {
    Con.printf("%s FAIL http=%d (%s) retry=%ds heap=%u\n", what, code,
                  code < 0 ? HTTPClient::errorToString(code).c_str() : "bad status/body", backoffS,
                  (unsigned)ESP.getFreeHeap());
  }
}

// Epoch seconds for the merge's "over" test; 0 (unknown) until the clock is plausible.
static int64_t nowEpoch() { return netClockPlausible() ? (int64_t)time(nullptr) : 0; }

static void doPollInner() {
  String body;
  char url[160];
  boardUrlBuf(url, sizeof url, nullptr);
  int code = fetch(url, false, body);
  BoardState s;
  const bool ok = code == HTTP_CODE_OK && parseBoardAll(body.c_str(), body.length(), s);
  const uint32_t now = millis();
  if (ok) {
    netSetClockFromRelay(s.ts);
    {
      Lock l;
      mergeBoard(latest, s, now, nowEpoch());
      status.everOk = status.lastOk = true;
      status.lastHttp = code;
      status.fails = 0;
      status.polls++;
      status.lastGoodMs = now ? now : 1;
    }
    nextPollAt = now + (uint32_t)s.poll * 1000UL;
    otaNoteGoodPoll();   // rollback gate: HTTP 200 and the body parsed (any valid block)
    logPoll("poll", code, &s, 0);
    return;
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
  nextPollAt = now + backoff * 1000UL;
  logPoll("poll", code == HTTP_CODE_OK ? -102 : code, nullptr, (int)backoff);

  // TLS cannot verify certificates while the clock is still 1970: if NTP is blocked, learn the time
  // from the relay (SPEC section 7) over an unverified connection, then retry normally.
  if (code < 0 && !netClockPlausible()) {
    String b2;
    BoardState t;
    int c2 = fetch(url, true, b2);
    if (c2 == HTTP_CODE_OK && parseBoardAll(b2.c_str(), b2.length(), t)) {
      netSetClockFromRelay(t.ts);
      nextPollAt = millis() + 2000;
      Con.println("poll: clock bootstrapped from relay ts (insecure fetch, body discarded)");
    }
  }
}

static void doPoll() {
  const uint32_t t0 = millis();
  doPollInner();
  const uint32_t dur = millis() - t0;
  Lock l;
  if (dur > status.longestPollMs) status.longestPollMs = dur;
}

static void doMock(const char *query) {
  String body;
  char url[200];
  boardMockUrl(url, sizeof url, RELAY_BASE, query);
  int code = fetch(url, false, body);
  BoardState s;
  if (code == HTTP_CODE_OK && parseBoardAll(body.c_str(), body.length(), s)) {
    // R7: a mock replaces the whole board as is. No merge, never persisted, never primes.
    KeptBoard m;
    m.b = s;
    const uint32_t now = millis();
    for (int i = 0; i < 3; i++) m.freshMs[i] = now ? now : 1;
    Lock l;
    if (!mockActive) realLatest = latest;   // restored by "m live"
    latest = m;
    mockActive = status.mock = true;
    mockSinceMs = now;   // each new mock restarts the timeout
    Con.printf("mock \"%s\": showing it (bills=%s sabres=%s roc=%s). \"m live\", reboot or 10 min to go back\n", query,
                  blockName(s.bills), blockName(s.sabres), blockName(s.roc));
  } else {
    Con.printf("mock \"%s\": failed http=%d (\"m list\" shows the names)\n", query, code);
  }
}

static void doList() {
  String body;
  char url[160];
  boardListUrl(url, sizeof url, RELAY_BASE);
  int code = fetch(url, false, body, true);   // "list" is not a case name, so the relay answers 400 + the names
  if (code == HTTP_CODE_OK || code == HTTP_CODE_BAD_REQUEST) {
    JsonDocument doc;
    if (deserializeJson(doc, body.c_str(), body.length()) || doc["valid"]["bills"].isNull()) {
      Con.printf("mock list: unexpected reply http=%d\n", code);
      return;
    }
    static const char *const keys[3] = {"bills", "sabres", "roc"};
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
      status.nextPollInMs = (int32_t)(nextPollAt - now) > 0 ? nextPollAt - now : 0;
    }
    static bool wasConnected = false;
    const bool connected = netConnected();
    if (connected && !wasConnected) {
      nextPollAt = 0;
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
        nextPollAt = 0;
        break;
      case Cmd::Force: nextPollAt = 0; break;
      case Cmd::None: break;
    }
    bool mock;
    {
      Lock l;
      mock = mockActive;
      if (mock && testScreenExpired(mockSinceMs, now, TEST_SCREEN_TIMEOUT_MS)) {
        latest = realLatest;   // same restore as "m live", in the same step that clears the flag
        mockActive = status.mock = mock = false;
        nextPollAt = 0;
        Con.println("mock: 10 min up, back to live data");
      }
    }
    if (mock) continue;   // a mock stays on screen until "m live" or the timeout
    if ((int32_t)(now - nextPollAt) >= 0) doPoll();
  }
}

void relayBegin() {
  mtx = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(pollTask, "relay", 16384, nullptr, 1, &pollTaskHandle, 0);
}

bool relayGetBoard(KeptBoard &out, bool *mock) {
  Lock l;
  if (mock) *mock = status.mock;
  if (!latest.b.bills.valid && !latest.b.sabres.valid && !latest.b.roc.valid) return false;
  if (status.mock) {
    // A mock is never re-polled: keep it fresh on every read so a live mock never turns stale after LIVE_STALE_MS (M2).
    const uint32_t now = millis();
    for (int i = 0; i < 3; i++) latest.freshMs[i] = now ? now : 1;
  }
  out = latest;
  return true;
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
    Con.println("mock: m <bills case> or team=case tokens (bills= sabres= roc=), names are lowercase letters, digits, - and _ (\"m list\")");
  }
}
