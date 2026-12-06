#pragma once
// WiFi outage watchdog (portable, no Arduino deps, native-testable).
// The ESP32 auto-reconnect can give up when the access point is gone for a while. While the link is down this asks
// for a fresh WiFi.begin() every WIFI_RETRY_MS, and for a software restart once it has been down WIFI_RESTART_AFTER_MS.
// All times are millis(); unsigned subtraction keeps it correct across the 49-day wrap. 0 = unset (stored as now?now:1).
#include <stdint.h>

#include "config.h"

enum class WifiAction : uint8_t { None, Retry, Restart };

struct WifiWatch {
  uint32_t downSince = 0;
  uint32_t lastRetry = 0;
};

// up: link is connected. allowed: false while the setup portal is open or there are no saved credentials.
inline WifiAction wifiWatchStep(WifiWatch &w, bool up, bool allowed, uint32_t nowMs) {
  if (up || !allowed) {
    w.downSince = 0;
    w.lastRetry = 0;
    return WifiAction::None;
  }
  const uint32_t t = nowMs ? nowMs : 1;
  if (!w.downSince) {
    w.downSince = t;
    w.lastRetry = t;
    return WifiAction::None;
  }
  if ((uint32_t)(nowMs - w.downSince) >= WIFI_RESTART_AFTER_MS) return WifiAction::Restart;
  if ((uint32_t)(nowMs - w.lastRetry) >= WIFI_RETRY_MS) {
    w.lastRetry = t;
    return WifiAction::Retry;
  }
  return WifiAction::None;
}
