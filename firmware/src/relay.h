#pragma once
// Background poller for the relay's /v2/board endpoint (own FreeRTOS task, so the display loop never
// blocks on TLS). The board keeps the last good block of each team (KeptBoard, SPEC 7.5); errors never clear it.
#include <stdint.h>

#include "model/alerts.h"
#include "model/board_merge.h"
#include "model/local_wx.h"
#include "model/ota_policy.h"

struct RelayStatus {
  bool everOk = false;
  bool lastOk = false;
  int lastHttp = 0;            // HTTP status, or a negative HTTPClient error
  int fails = 0;               // consecutive failures
  uint32_t polls = 0;
  uint32_t failsTotal = 0;     // failed polls since boot (soak stats)
  uint32_t longestPollMs = 0;  // longest single poll (fetch + parse, incl. a clock-bootstrap retry)
  uint32_t lastGoodMs = 0;     // millis() of the last good poll (0 = never)
  uint32_t nextPollInMs = 0;
  bool mock = false;           // a ?mock= fixture is being shown
};

void relayBegin(const TeamList &list);   // starts polling for these teams
// The picked teams changed (or their order): data of teams that left is dropped, the others keep theirs, and the new list is polled at once.
void relaySetTeams(const TeamList &list);
// The weather's settings: the saved place and weather.show. Another place or switching off drops the kept weather at
// once; another place or switching on is fetched at once. Asked for in the poll task, only while no game is live and no
// mock is shown; a failure never touches the score polling.
void relaySetWeather(const Place &p, bool show);
void relayGetWeather(LocalWx &out);                    // have = false: none
void relayWeatherStatus(char *out, size_t n, int64_t now);   // the `s` line; no ZIP, town or coordinates
// Weather alerts, the same way (the saved place and alerts.show), with their own pace, and asked during games too, right
// after a good score poll. `now` = real epoch seconds, 0 = unknown (nothing is on). `live` = a game is shown live;
// `mock` = a mock board is shown (only samples then).
void relaySetAlerts(const Place &p, bool show);
void relayGetAlerts(AlertView &out, int64_t now, bool live, bool mock);   // what is on, new and due again; or samples
void relayAlertsSeen(const AlertList &shown);          // their card was shown to its end
SampleToggle relayToggleAlertSamples(int64_t now, bool live, bool mock);   // serial `A`
bool relayAlertSampling();
void relayEndAlertSamples();
void relayAlertStatus(char *out, size_t n, int64_t now);   // the `s` line; no ids, no event names
// Copy of the kept board; false until any block was ever valid (a board without teams: until the time is known). `mock` (optional) says, atomically with the copy,
// whether it came from a ?mock= fixture (a mock replaces the whole board as is: no merge, never persisted).
// `oldNews` (optional, the same way): the last good poll was the first after LIVE_STALE_MS or longer without one.
bool relayGetBoard(KeptBoard &out, bool *mock = nullptr, bool *oldNews = nullptr);
RelayStatus relayStatus();
// What the updater needs to know about the games (otaBoardContext), without a copy of the board.
void relayOtaContext(OtaContext &c, bool pollGood, int64_t clock);   // `clock` = epoch seconds, 0 = unknown
// Minimum free stack of the relay task since boot, in bytes (uxTaskGetStackHighWaterMark); 0 before relayBegin.
uint32_t relayStackHeadroom();
void relayForcePoll();                   // poll as soon as possible (serial 'r')
void relayShowMock(const char *name);    // fetch ?mock=<name> once and hold it ("live" = back to real data)
void relayListMocks();                   // print ?mock=list to Serial
