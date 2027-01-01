#include "ota.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Preferences.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_random.h>
#include <mbedtls/sha256.h>
#include <string.h>
#include <time.h>

#include "config.h"
#include "console.h"
#include "model/due.h"
#include "model/localtime.h"
#include "model/ota_policy.h"
#include "model/semver.h"
#include "net.h"
#include "relay.h"
#include "watchdog.h"

#ifndef BB_FAIL_VALIDATION
#define BB_FAIL_VALIDATION 0   // -DBB_FAIL_VALIDATION=1: image never validates itself (rollback test build)
#endif

// The core would mark a pending image valid right at startup; we validate later (see RollbackGate).
extern "C" bool verifyRollbackLater() { return true; }

static RollbackGate gate;
static int jitterS = 0;                 // this boot's random 0..45 min after 03:00
static int lastDoneNight = 0;           // YYYYMMDD of the last night whose check completed
static int64_t lastFailedAttempt = 0;   // epoch of the last failed check tonight (retry gate), 0 = none
static Due nextNowCheck;                // the next update-now check (every 5 min + jitter)
static RelaySilence relaySilence;       // this task only (a word read by "v")
static OtaAttempts nowDlFails;          // RAM only: update-now downloads that failed this boot, per version
static volatile bool checkRequested = false;
static volatile bool checkForce = false;
static volatile bool updating = false;
static volatile bool installing = false;
static volatile int progressPct = 0;

static portMUX_TYPE infoMux = portMUX_INITIALIZER_UNLOCKED;
static char lastResult[120] = "no check yet";
static uint32_t lastResultMs = 0;
static bool otaStatePending = false;

static void setResult(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void setResult(const char *fmt, ...) {
  char tmp[sizeof lastResult];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(tmp, sizeof tmp, fmt, ap);
  va_end(ap);
  portENTER_CRITICAL(&infoMux);
  memcpy(lastResult, tmp, sizeof lastResult);
  const uint32_t now = millis();
  lastResultMs = now ? now : 1;
  portEXIT_CRITICAL(&infoMux);
  Con.printf("ota: %s\n", tmp);
}

// ---------------------------------------------------------------- NVS (namespace "ota")
// night   int   YYYYMMDD of the last completed nightly check
// attv    str   version of the last OTA install attempt, attn int: how many times it was installed without
//               ever validating (cleared when an image validates; a different version restarts at 1)
static String nvsGetString(const char *key) {
  Preferences p;
  p.begin("ota", false);
  String v = p.isKey(key) ? p.getString(key, "") : String();   // isKey first: a missing key logs a noisy NOT_FOUND error
  p.end();
  return v;
}
static OtaAttempts nvsGetAttempts() {
  OtaAttempts a;
  const String v = nvsGetString("attv");
  Preferences p;
  p.begin("ota", false);
  const int n = p.isKey("attn") ? p.getInt("attn", 0) : 0;
  p.end();
  if (v.length() && v.length() < sizeof a.version && n > 0) {
    strcpy(a.version, v.c_str());
    a.count = n;
  }
  return a;
}
static void nvsPutAttempts(const OtaAttempts &a) {
  Preferences p;
  p.begin("ota", false);
  if (a.version[0]) {
    p.putString("attv", a.version);
    p.putInt("attn", a.count);
  } else {
    p.remove("attv");
    p.remove("attn");
  }
  p.end();
}
static int nvsGetNight() {
  Preferences p;
  p.begin("ota", false);
  const int v = p.isKey("night") ? p.getInt("night", 0) : 0;
  p.end();
  return v;
}
static void nvsPutNight(int v) {
  Preferences p;
  p.begin("ota", false);
  p.putInt("night", v);
  p.end();
}

// ---------------------------------------------------------------- rollback
static const char *stateName(esp_ota_img_states_t s) {
  switch (s) {
    case ESP_OTA_IMG_NEW: return "NEW";
    case ESP_OTA_IMG_PENDING_VERIFY: return "PENDING_VERIFY";
    case ESP_OTA_IMG_VALID: return "VALID";
    case ESP_OTA_IMG_INVALID: return "INVALID";
    case ESP_OTA_IMG_ABORTED: return "ABORTED";
    case ESP_OTA_IMG_UNDEFINED: return "UNDEFINED";
  }
  return "?";
}

static void tickRollback() {
  switch (gate.update(millis())) {
    case RollbackGate::Action::Wait: break;
    case RollbackGate::Action::Validate: {
      const esp_err_t e = esp_ota_mark_app_valid_cancel_rollback();
      OtaAttempts none;
      nvsPutAttempts(none);   // validated: forget earlier install attempts
      otaStatePending = false;
      setResult("image %s validated (screen + good poll), rollback cancelled (%s)", FW_VERSION, esp_err_to_name(e));
      break;
    }
    case RollbackGate::Action::Revert:
      setResult("image %s NOT validated within %u s (screen=%d poll=%d): rolling back", FW_VERSION,
                (unsigned)(OTA_VALIDATE_TIMEOUT_MS / 1000), (int)gate.screenSeen(), (int)gate.pollSeen());
      // (the old image already counted this install in NVS before it rebooted into us)
      Serial.flush();
      esp_ota_mark_app_invalid_rollback_and_reboot();
      // Only returns if there is no other valid image to go back to: keep running rather than loop.
      setResult("rollback impossible (no other valid image); keeping this one");
      esp_ota_mark_app_valid_cancel_rollback();
      otaStatePending = false;
      break;
  }
}

void otaNoteScreenPresented() { gate.screenPresented(); }
void otaNoteGoodPoll() { gate.goodPoll(); }

// ---------------------------------------------------------------- manifest + download
// One HTTPS GET of a manifest (core CA bundle). Returns the HTTP status or a negative error.
static int fetchManifest(const char *url, uint32_t timeoutMs, String &body) {
  WdtBlocking blocking(WDT_SLOT_OTA);   // TLS + HTTP: supervised by the loop task instead of the 30 s feed
  NetworkClientSecure client;
  client.useBuiltinCACertBundle();
  client.setTimeout(timeoutMs / 1000);
  HTTPClient http;
  http.setConnectTimeout(timeoutMs);
  http.setTimeout(timeoutMs);
  http.setReuse(false);
  http.setUserAgent("SportsBoard/" FW_VERSION);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  if (!http.begin(client, url)) return -100;
  int code = http.GET();
  if (code == HTTP_CODE_OK) {
    if (http.getSize() > 2048) code = -101;
    else body = http.getString();
  }
  http.end();
  return code;
}

// Fetches and validates one manifest. `why` says what went wrong; `net` = worth asking again tonight.
static bool readManifest(const char *url, uint32_t timeoutMs, OtaManifest &m, char *why, size_t n, bool &net) {
  String body;
  const int code = fetchManifest(url, timeoutMs, body);
  net = code != HTTP_CODE_OK;
  if (net) {
    snprintf(why, n, "HTTP %d (%s)", code, code < 0 ? HTTPClient::errorToString(code).c_str() : "unexpected status");
    return false;
  }
  const ManifestError me = parseOtaManifest(body.c_str(), body.length(), m);
  if (me != ManifestError::None) snprintf(why, n, "rejected: %s", manifestErrorName(me));
  return me == ManifestError::None;
}

enum class DlResult : uint8_t { Ok, NetFail, Rejected };

static void toHex(const uint8_t *d, size_t n, char *out) {
  static const char *H = "0123456789abcdef";
  for (size_t i = 0; i < n; i++) {
    out[i * 2] = H[d[i] >> 4];
    out[i * 2 + 1] = H[d[i] & 15];
  }
  out[n * 2] = 0;
}

// Streams the image over HTTPS (GitHub asset URLs 302 to a CDN host, which is followed) into the next OTA slot,
// hashing as it goes. The hash is compared with the manifest BEFORE Update.end(true) makes the slot bootable.
static DlResult downloadAndFlash(const OtaManifest &m) {
  // The connect, the GET and the flash erase in Update.begin() can each take a while: off the task watchdog (but
  // supervised) until the streaming loop starts, which then feeds the watchdog on every pass.
  WdtBlocking blocking(WDT_SLOT_OTA);
  const esp_partition_t *next = esp_ota_get_next_update_partition(nullptr);
  if (!next) {
    setResult("no OTA slot to write (partition table?)");
    return DlResult::Rejected;
  }

  NetworkClientSecure client;
  client.useBuiltinCACertBundle();
  client.setTimeout(15);
  HTTPClient http;
  http.setConnectTimeout(15000);
  http.setTimeout(15000);
  http.setReuse(false);
  http.setUserAgent("SportsBoard/" FW_VERSION);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setRedirectLimit(5);
  if (!http.begin(client, m.url)) {
    setResult("download: bad url");
    return DlResult::Rejected;
  }
  const int code = http.GET();
  if (code != HTTP_CODE_OK) {
    setResult("download: HTTP %d (%s)", code, code < 0 ? HTTPClient::errorToString(code).c_str() : "unexpected status");
    http.end();
    return DlResult::NetFail;
  }
  const int total = http.getSize();
  if (total < 64 * 1024 || (uint32_t)total > next->size) {
    setResult("download: bad size %d (slot %u bytes)", total, (unsigned)next->size);
    http.end();
    return total < 0 ? DlResult::NetFail : DlResult::Rejected;
  }

  uint8_t *buf = (uint8_t *)malloc(4096);
  if (!buf) {
    http.end();
    setResult("download: out of memory");
    return DlResult::NetFail;
  }
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);

  Con.printf("ota: downloading %d bytes into %s (heap %u)\n", total, next->label, (unsigned)ESP.getFreeHeap());
  DlResult result = DlResult::NetFail;
  bool begun = false;
  if (!Update.begin((size_t)total, U_FLASH)) {
    setResult("Update.begin failed: %s", Update.errorString());
    result = DlResult::Rejected;
  } else {
    begun = true;
    blocking.end();   // back on the task watchdog: the loop below feeds it every pass
    progressPct = 0;
    updating = true;
    auto *stream = http.getStreamPtr();
    int written = 0;
    uint32_t lastData = millis();
    bool failed = false;
    while (written < total && !failed) {
      wdtFeed();   // OTA_STALL_MS (30 s without data) is the real stall guard, so a quiet stream is not a hang
      const int avail = stream->available();
      if (avail <= 0) {
        if (!stream->connected()) {
          setResult("download: connection closed at %d / %d bytes", written, total);
          failed = true;
        } else if (millis() - lastData > OTA_STALL_MS) {
          setResult("download: stalled at %d / %d bytes", written, total);
          failed = true;
        } else {
          vTaskDelay(pdMS_TO_TICKS(10));
        }
        continue;
      }
      size_t want = (size_t)avail < 4096 ? (size_t)avail : 4096;
      if (want > (size_t)(total - written)) want = (size_t)(total - written);
      const size_t n = stream->readBytes(buf, want);
      if (n == 0) continue;
      lastData = millis();
      mbedtls_sha256_update(&sha, buf, n);
      if (Update.write(buf, n) != n) {
        setResult("flash write failed: %s", Update.errorString());
        result = DlResult::Rejected;
        failed = true;
        break;
      }
      written += (int)n;
      progressPct = (int)((int64_t)written * 100 / total);
    }
    if (!failed && written == total) {
      uint8_t digest[32];
      char hex[65];
      mbedtls_sha256_finish(&sha, digest);
      toHex(digest, 32, hex);
      if (strcmp(hex, m.sha256) != 0) {
        setResult("SHA-256 MISMATCH (got %.12s..., manifest %.12s...): update discarded", hex, m.sha256);
        result = DlResult::Rejected;
      } else if (!Update.end(true)) {   // esp_ota_end validates the image, then selects the new slot
        setResult("Update.end failed: %s", Update.errorString());
        result = DlResult::Rejected;
      } else {
        result = DlResult::Ok;
        begun = false;   // finished; nothing to abort
      }
    } else if (result == DlResult::NetFail) {
      // failed mid-stream: result stays NetFail (retry later tonight)
    }
  }
  if (begun) Update.abort();   // never leave a half-written slot selected
  mbedtls_sha256_free(&sha);
  free(buf);
  http.end();
  if (result != DlResult::Ok) updating = false;
  return result;
}

// ---------------------------------------------------------------- one check
enum class CheckResult : uint8_t { UpToDate, Skipped, NetFail, Rejected };

// `updateNow`: the 5-minute check for the owner's switch (manifest now:true). Without the flag it only logs (one line
// with the heap low-water mark, since each check is a TLS handshake); with it the install skips the night window and
// the game / start-time guards (otaDecideNow), like "u!" but never past the attempt limit.
static CheckResult runCheck(bool force, bool manual, bool updateNow = false) {
  if (!netConnected()) {
    setResult("no WiFi: cannot check");
    return CheckResult::NetFail;
  }
  OtaManifest m;
  char why[64];
  bool net = false;
  if (!readManifest(OTA_MANIFEST_URL, HTTP_TIMEOUT_MS, m, why, sizeof why, net)) {
    if (updateNow) {   // log only: keep the nightly result for "v". No backup: this check only follows a good poll.
      Con.printf("ota: update-now check: manifest %s (heap %u, min %u)\n", why, (unsigned)ESP.getFreeHeap(),
                 (unsigned)ESP.getMinFreeHeap());
      return net ? CheckResult::NetFail : CheckResult::Rejected;
    }
    Con.printf("ota: relay manifest %s: asking GitHub\n", why);
    char why2[64];
    bool net2 = false;
    if (!readManifest(OTA_BACKUP_MANIFEST_URL, OTA_BACKUP_TIMEOUT_MS, m, why2, sizeof why2, net2)) {
      setResult("manifest: relay %s; GitHub %s", why, why2);
      return net || net2 ? CheckResult::NetFail : CheckResult::Rejected;
    }
  }
  OtaNowContext nc;
  if (updateNow) {
    nc.currentVersion = FW_VERSION;
    nc.failedAttempts = otaAttemptCount(nvsGetAttempts(), m.version);
    nc.downloadFailures = otaAttemptCount(nowDlFails, m.version);
    nc.pendingVerify = gate.pending();
    nc.lastPollGood = true;   // provisional: judged again after this cycle's poll below
    const OtaVerdict pre = otaDecideNow(m, nc);
    if (pre != OtaVerdict::Update) {   // the common case every 5 min: log only, keep the nightly result for "v"
      Con.printf("ota: update-now check: %s has %s%s: %s (heap %u, min %u)\n", BB_CHANNEL, m.version,
                 m.now ? " (now)" : "", pre == OtaVerdict::UpToDate ? "up to date" : otaVerdictName(pre),
                 (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());
      return pre == OtaVerdict::UpToDate ? CheckResult::UpToDate : CheckResult::Skipped;
    }
  }
  if (!semverIsNewer(m.version, FW_VERSION)) {
    setResult("up to date (running %s, %s channel has %s)", FW_VERSION, BB_CHANNEL, m.version);
    return CheckResult::UpToDate;
  }

  // A download only starts right after a successful /bills poll in this same cycle: poll now and look at the result.
  bool pollGood = false;
  if (!relayStatus().mock) {
    const uint32_t before = relayStatus().polls;
    relayForcePoll();
    for (int i = 0; i < 300; i++) {   // up to 30 s (a poll has a 5 s timeout, plus the clock-bootstrap retry)
      wdtFeed();
      vTaskDelay(pdMS_TO_TICKS(100));
      const RelayStatus rs = relayStatus();
      if (rs.polls != before) {
        pollGood = rs.lastOk;
        break;
      }
    }
  }

  const int64_t clock = netClockPlausible() ? (int64_t)time(nullptr) : 0;
  OtaContext c;
  c.currentVersion = FW_VERSION;
  c.failedAttempts = otaAttemptCount(nvsGetAttempts(), m.version);
  relayOtaContext(c, pollGood, clock);
  c.relayGone = relaySilence.gone();
  c.force = force;
  nc.lastPollGood = pollGood;
  const OtaVerdict v = updateNow ? otaDecideNow(m, nc) : otaDecide(m, c);
  if (v == OtaVerdict::UpToDate) {
    setResult("up to date (running %s, %s channel has %s)", FW_VERSION, BB_CHANNEL, m.version);
    return CheckResult::UpToDate;
  }
  if (v != OtaVerdict::Update) {
    setResult("%s has %s: %s%s", BB_CHANNEL, m.version, otaVerdictName(v), manual ? " (u! forces)" : "");
    return v == OtaVerdict::SkipPollFailed ? CheckResult::NetFail : CheckResult::Skipped;   // poll failed: retry tonight
  }

  setResult("updating %s -> %s%s", FW_VERSION, m.version,
            force ? " (forced)" : updateNow ? " (owner update-now)" : !pollGood ? " (relay gone)" : "");
  installing = true;
  const DlResult r = downloadAndFlash(m);
  if (r != DlResult::Ok) installing = false;   // Ok: the board restarts
  if (r != DlResult::Ok && updateNow) otaAttemptRecord(nowDlFails, m.version);   // 3 strikes: stop until reboot
  if (r == DlResult::Ok) {
    // Count this install BEFORE rebooting into it: if the new image never validates (rollback, crash loop) the
    // old image sees the count and gives up on this version after OTA_MAX_ATTEMPTS.
    OtaAttempts a = nvsGetAttempts();
    otaAttemptRecord(a, m.version);
    nvsPutAttempts(a);
    progressPct = 100;
    setResult("update %s written and verified (install attempt %d of %d); rebooting", m.version, a.count, OTA_MAX_ATTEMPTS);
    Serial.flush();
    vTaskDelay(pdMS_TO_TICKS(1500));   // let the UPDATING screen show 100%
    ESP.restart();
    return CheckResult::UpToDate;
  }
  return r == DlResult::NetFail ? CheckResult::NetFail : CheckResult::Rejected;
}

static void otaTask(void *) {
  wdtSubscribeSelf();
  for (;;) {
    wdtFeed();
    vTaskDelay(pdMS_TO_TICKS(1000));
    tickRollback();
    {
      const RelayStatus rs = relayStatus();
      relaySilence.second(netConnected(), rs.lastOk || rs.mock);
    }
    if (checkRequested) {
      const bool force = checkForce;
      checkRequested = false;
      runCheck(force, true);
      continue;
    }
    if (gate.pending()) continue;   // still proving the image we just booted: no new update yet
    if (!netConnected()) continue;
    if (netClockPlausible()) {
      const int64_t now = (int64_t)time(nullptr);
      if (otaCheckDue(now, jitterS, lastDoneNight, lastFailedAttempt)) {
        Con.printf("ota: nightly check (03:00 + %d min)\n", jitterS / 60);
        const CheckResult r = runCheck(false, false);
        if (r == CheckResult::NetFail) {
          lastFailedAttempt = now;   // try again in 10 min, until 04:30 local, then give up for the night
        } else {
          lastFailedAttempt = 0;
          lastDoneNight = otaNightKey(now);   // done for tonight, whatever the outcome (retry next night)
          nvsPutNight(lastDoneNight);
        }
        continue;
      }
    }
    // Owner's update-now switch: every 5 min + jitter, any time of day, but only once the latest /board poll was good
    // (and not while a ?mock= fixture is shown: that skips the forced poll, so it could never install anyway).
    // Runs on this task only, so never during a download (downloads run here too) and never on the render loop.
    if (nextNowCheck.due(millis()) && !updating) {
      const RelayStatus rs = relayStatus();
      if (rs.lastOk && !rs.mock) {
        nextNowCheck.after(millis(), otaNowCheckDelayMs(esp_random()));
        runCheck(false, false, true);
      }
    }
  }
}

// ---------------------------------------------------------------- public
void otaBegin() {
  jitterS = otaPickJitter(esp_random());
  lastDoneNight = nvsGetNight();
  nextNowCheck.after(millis(), otaNowCheckDelayMs(esp_random()));

  const esp_partition_t *run = esp_ota_get_running_partition();
  esp_ota_img_states_t st = ESP_OTA_IMG_UNDEFINED;
  const bool haveState = run && esp_ota_get_state_partition(run, &st) == ESP_OK;
  otaStatePending = haveState && st == ESP_OTA_IMG_PENDING_VERIFY;
  gate.begin(millis(), otaStatePending, BB_FAIL_VALIDATION != 0);

  if (otaStatePending) {
    Con.printf("ota: running a NEW image (%s), pending verify: needs a screen + one good poll within %u s%s\n",
                  FW_VERSION, (unsigned)(OTA_VALIDATE_TIMEOUT_MS / 1000),
                  BB_FAIL_VALIDATION ? " -- BB_FAIL_VALIDATION build: will NOT validate, expect a rollback" : "");
  }
  xTaskCreatePinnedToCore(otaTask, "ota", 16384, nullptr, 1, nullptr, 0);
}

bool otaUpdating(int *pct) {
  if (pct) *pct = progressPct;
  return updating;
}

bool otaInstalling() { return installing; }

bool otaPendingVerify() { return gate.pending(); }

void otaRequestCheck(bool force) {
  if (updating) {
    Con.println("ota: an update is already running");
    return;
  }
  checkForce = force;
  checkRequested = true;
  Con.printf("ota: checking %s now%s\n", OTA_MANIFEST_URL, force ? " (forced: ignoring game/kickoff guards)" : "");
}

void otaPrintInfo() {
  const esp_partition_t *run = esp_ota_get_running_partition();
  const esp_partition_t *boot = esp_ota_get_boot_partition();
  esp_ota_img_states_t st = ESP_OTA_IMG_UNDEFINED;
  const bool haveState = run && esp_ota_get_state_partition(run, &st) == ESP_OK;
  Con.printf("version %s, channel %s%s\n", FW_VERSION, BB_CHANNEL, BB_FAIL_VALIDATION ? " [BB_FAIL_VALIDATION build]" : "");
  if (run) {
    Con.printf("running partition %s (subtype 0x%02x) at 0x%x, %u KB; boot partition %s\n", run->label, run->subtype,
                  (unsigned)run->address, (unsigned)(run->size / 1024), boot ? boot->label : "?");
  }
  Con.printf("OTA state: %s%s\n", haveState ? stateName(st) : "n/a (USB-flashed / no otadata)",
                gate.pending() ? " (waiting to validate)" : "");
  if (gate.pending() || otaStatePending) {
    Con.printf("rollback gate: screen=%d goodPoll=%d, reverts after %u s\n", (int)gate.screenSeen(), (int)gate.pollSeen(),
                  (unsigned)(OTA_VALIDATE_TIMEOUT_MS / 1000));
  }
  const OtaAttempts att = nvsGetAttempts();
  Con.printf("install attempts without validation: %s\n",
                att.count ? (String(att.version) + " x" + String(att.count) + " (skipped at " + String(OTA_MAX_ATTEMPTS) + ")").c_str() : "(none)");
  char res[sizeof lastResult];
  uint32_t resMs;
  portENTER_CRITICAL(&infoMux);
  memcpy(res, lastResult, sizeof res);
  resMs = lastResultMs;
  portEXIT_CRITICAL(&infoMux);
  Con.printf("last check: %s%s\n", res, resMs ? (String(" (") + String((millis() - resMs) / 1000) + " s ago)").c_str() : "");
  Con.printf("schedule: nightly 03:00 %s + %d min (random this boot), last completed night %d, manifest %s\n",
                boardZone().label, jitterS / 60, lastDoneNight, OTA_MANIFEST_URL);
  Con.printf("backup manifest %s; relay silent for %u s (gone after %u s)\n", OTA_BACKUP_MANIFEST_URL,
             (unsigned)relaySilence.seconds(), (unsigned)OTA_RELAY_GONE_S);
  Con.printf("update-now check: next in %d s (every %u min + jitter, after a good /board)%s\n",
             (int)(nextNowCheck.leftMs(millis()) / 1000), (unsigned)(OTA_NOW_INTERVAL_MS / 60000),
             nowDlFails.count ? (String(", failed downloads: ") + nowDlFails.version + " x" + String(nowDlFails.count)).c_str() : "");
}
