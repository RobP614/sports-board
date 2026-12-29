#pragma once
// WiFi (WiFiManager captive portal), NTP time and the BOOT-button reset. Main-loop task only,
// except the const getters, which are safe from any task.
#include <stddef.h>
#include <stdint.h>

void netBegin();                 // call once from setup()
void netLoop();                  // call every loop(): portal, button, clock

bool netPortalOpen();            // captive portal AP "SPORTS-BOARD" is up (wifi_setup screen)
bool netConnected();             // STA is associated and has an IP
uint32_t netConnectedForMs();    // 0 if not connected
bool netHasSavedCredentials();
bool netNtpSynced();             // true once SNTP set the clock at least once
bool netClockPlausible();        // clock is not at 1970 (NTP or relay time)
void netApplyTimeZone();         // after setBoardZone: log lines follow the new zone
void netSetClockFromRelay(int64_t ts);   // only used when NTP has not synced (SPEC section 7)
bool netTakeShortPress();        // BOOT was pressed briefly since the last call
// The first join of a WiFi network. The setup portal restarts the board right after it, so the mark is kept in NVS:
// netTakeFirstJoin is true once per boot, on the first connection with the portal closed, until netFirstJoinShown.
bool netTakeFirstJoin();
void netFirstJoinShown();
void netLocalIp(char *out, size_t size);   // "192.168.1.20", "" while not connected
void netEraseAndReboot();        // erase saved WiFi, reboot into the portal (BOOT 5 s / serial 'W')
void netDescribe(char *out, size_t size);   // one-line WiFi/RSSI/time summary for serial 's'
