#include "net.h"

#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <esp_sntp.h>
#include <esp_wifi.h>
#include <sys/time.h>
#include <time.h>

#include "config.h"
#include "console.h"
#include "model/boot_button.h"
#include "model/localtime.h"
#include "model/wifi_watch.h"
#include "pins.h"
#include "settings_store.h"

static WiFiManager wm;
static bool portalOpen = false;
static bool timeConfigured = false;
static volatile bool ntpSynced = false;
static bool relayClockSet = false;
static uint32_t connectedSince = 0;   // millis() when the current connection started, 0 = not connected
static uint32_t portalSuccessAt = 0;  // millis() when the portal flow got a connection, 0 = no
static BootButton bootButton;
static bool shortPress = false;       // waiting for netTakeShortPress
static bool firstJoinMark = false;    // NVS "showip": the address of a newly joined network has not been shown yet
static bool firstJoinTaken = false;
static uint32_t beginMs = 0;          // millis() at netBegin()
static WifiWatch wifiWatch;
static bool verified = false;         // saved network has connected at least once (wrong-password guard)

static const time_t PLAUSIBLE_EPOCH = 1735689600;   // 2025-01-01

static void onNtpSync(struct timeval *) { ntpSynced = true; }

bool netHasSavedCredentials() {
  wifi_config_t conf;
  if (esp_wifi_get_config(WIFI_IF_STA, &conf) != ESP_OK) return false;
  return conf.sta.ssid[0] != 0;
}

// "Verified" = the saved network has connected successfully at least once. It is stored as the SSID
// that connected (NVS namespace "bb", key "okssid"), so saving a different network un-verifies it
// automatically; erasing WiFi clears it explicitly.
static String savedSsid() {
  wifi_config_t conf;
  if (esp_wifi_get_config(WIFI_IF_STA, &conf) != ESP_OK) return String();
  return String((const char *)conf.sta.ssid);
}

static bool loadVerified() {
  Preferences p;
  p.begin("bb", false);   // read-write: opening a missing namespace read-only logs an error
  const String ok = p.isKey("okssid") ? p.getString("okssid", "") : String();   // isKey: no NOT_FOUND log
  p.end();
  return ok.length() > 0 && ok == savedSsid();
}

static void storeVerified(const String &ssid) {
  Preferences p;
  p.begin("bb", false);
  p.putString("okssid", ssid);
  p.putBool("showip", true);
  p.end();
  firstJoinMark = true;
  firstJoinTaken = false;
}

static void clearVerified() {
  Preferences p;
  p.begin("bb", false);
  p.remove("okssid");
  p.remove("showip");
  p.end();
}

static bool loadFirstJoinMark() {
  Preferences p;
  p.begin("bb", false);
  const bool on = p.isKey("showip") && p.getBool("showip", false);
  p.end();
  return on;
}

static void startPortal() {
  Con.printf("WiFi: no saved network, opening portal \"%s\" (open, no password)\n", WIFI_AP_SSID);
  wm.setDebugOutput(false);
  wm.setConfigPortalBlocking(false);
  wm.setConfigPortalTimeout(0);        // never time out: the board has nothing else to do
  wm.setCaptivePortalEnable(true);     // phones open the setup page by themselves
  wm.setHostname(settings().name);
  wm.setTitle("Sports Board");
  std::vector<const char *> menu = {"wifi"};
  wm.setMenu(menu);
  wm.startConfigPortal(WIFI_AP_SSID);  // no password argument = open AP; returns at once (non-blocking)
  portalOpen = true;
}

// libc's copy of the zone, for the time in netDescribe. Screens and schedules use model/localtime.
void netApplyTimeZone() {
  setenv("TZ", boardZone().posix, 1);
  tzset();
}

void netBegin() {
  pinMode(PIN_BOOT_BUTTON, INPUT_PULLUP);
  netApplyTimeZone();
  sntp_set_time_sync_notification_cb(onNtpSync);

  WiFi.persistent(true);
  WiFi.setHostname(settings().name);   // what the router lists; a new name reaches it at the next restart
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);

  beginMs = millis();
  if (netHasSavedCredentials()) {
    verified = loadVerified();
    firstJoinMark = verified && loadFirstJoinMark();
    Con.printf("WiFi: connecting with saved credentials (background), verified=%d\n", (int)verified);
    WiFi.begin();   // uses the stored network; never opens the portal on its own
  } else {
    startPortal();
  }
}

bool netPortalOpen() { return portalOpen; }
bool netConnected() { return WiFi.status() == WL_CONNECTED; }
uint32_t netConnectedForMs() { return connectedSince ? millis() - connectedSince : 0; }
bool netTakeShortPress() {
  const bool p = shortPress;
  shortPress = false;
  return p;
}

bool netTakeFirstJoin() {
  if (!firstJoinMark || firstJoinTaken || portalOpen || !connectedSince) return false;
  firstJoinTaken = true;
  return true;
}

void netFirstJoinShown() {
  if (!firstJoinMark) return;
  firstJoinMark = false;
  Preferences p;
  p.begin("bb", false);
  p.remove("showip");
  p.end();
}

void netLocalIp(char *out, size_t size) {
  snprintf(out, size, "%s", netConnected() ? WiFi.localIP().toString().c_str() : "");
}

bool netNtpSynced() { return ntpSynced; }
bool netClockPlausible() { return time(nullptr) >= PLAUSIBLE_EPOCH; }

void netSetClockFromRelay(int64_t ts) {
  if (ntpSynced || ts < PLAUSIBLE_EPOCH) return;
  struct timeval tv = {(time_t)ts, 0};
  settimeofday(&tv, nullptr);
  if (!relayClockSet) Con.printf("clock: NTP not synced, set from relay ts=%lld\n", (long long)ts);
  relayClockSet = true;
}

void netEraseAndReboot() {
  Con.println("WiFi: erasing saved credentials, rebooting into the setup portal");
  clearVerified();
  WiFi.disconnect(true, true);   // wifioff + erase stored network
  esp_wifi_restore();            // belt and braces: factory-reset the WiFi NVS settings
  delay(300);
  ESP.restart();
}

void netLoop() {
  const uint32_t now = millis();

  // ---- BOOT: a short press shows the address, held 5 s forgets WiFi and reboots into the portal
  switch (bootButton.update(digitalRead(PIN_BOOT_BUTTON) == LOW, now)) {
    case BootButton::Event::Short: shortPress = true; break;
    case BootButton::Event::Hold: netEraseAndReboot(); break;
    case BootButton::Event::None: break;
  }

  // ---- connection bookkeeping + clock
  const bool up = netConnected();
  if (up && !connectedSince) {
    connectedSince = now ? now : 1;
    if (!verified) {
      verified = true;   // first successful connect with these credentials
      storeVerified(savedSsid());
      Con.println("WiFi: network verified (portal will not reopen on outages)");
    }
    Con.printf("WiFi: connected to \"%s\" ip=%s rssi=%d\n", WiFi.SSID().c_str(),
                  WiFi.localIP().toString().c_str(), WiFi.RSSI());
    if (!timeConfigured) {
      configTzTime(boardZone().posix, NTP_SERVER_1, NTP_SERVER_2);
      timeConfigured = true;
    }
  } else if (!up && connectedSince) {
    connectedSince = 0;
    Con.println("WiFi: connection lost (auto-reconnect is on, will also retry every 30 s)");
  }

  // ---- outage watchdog: auto-reconnect can give up, so re-begin every 30 s and restart after 15 min down
  switch (wifiWatchStep(wifiWatch, up, !portalOpen && netHasSavedCredentials(), now)) {
    case WifiAction::Retry:
      Con.println("WiFi: still down, retrying");
      WiFi.disconnect();   // keeps the saved network
      WiFi.begin();
      break;
    case WifiAction::Restart:
      Con.println("WiFi: down 15 min, restarting");   // software reset: crash_guard does not count it
      delay(100);
      ESP.restart();
      break;
    case WifiAction::None: break;
  }

  // ---- wrong-password recovery: saved credentials that have NEVER connected, 3 min after boot
  if (!portalOpen && !verified && !up && now - beginMs >= UNVERIFIED_PORTAL_MS && netHasSavedCredentials()) {
    Con.println("WiFi: saved network never connected (wrong password?): reopening the setup portal");
    startPortal();
  }

  // ---- captive portal (opened with no saved credentials, or for never-verified ones, see above)
  if (portalOpen) {
    wm.process();
    if (up) {
      // Credentials were entered and worked. Give the phone a few seconds to show WiFiManager's
      // "saved" page, then reboot so everything (hostname, time, TLS) starts from a clean state.
      if (!portalSuccessAt) portalSuccessAt = now ? now : 1;
      else if (now - portalSuccessAt >= 4000) {
        Con.println("WiFi: setup done, rebooting");
        delay(100);
        ESP.restart();
      }
    } else {
      portalSuccessAt = 0;
    }
  }
}

void netDescribe(char *out, size_t size) {
  char tbuf[40] = "unset";
  struct tm tm;
  if (netClockPlausible() && getLocalTime(&tm, 0)) strftime(tbuf, sizeof tbuf, "%Y-%m-%d %H:%M:%S %Z", &tm);
  snprintf(out, size, "wifi=%s%s ssid=\"%s\" ip=%s rssi=%d saved=%d time=%s (%s)",
           netConnected() ? "up" : "down", portalOpen ? "+portal" : "", WiFi.SSID().c_str(),
           WiFi.localIP().toString().c_str(), netConnected() ? WiFi.RSSI() : 0,
           (int)netHasSavedCredentials(), tbuf, ntpSynced ? "ntp" : (relayClockSet ? "relay" : "none"));
}
