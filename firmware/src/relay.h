#pragma once
// Background poller for the relay's /v2/board endpoint (own FreeRTOS task, so the display loop never
// blocks on TLS). The board keeps the last good block of each team (KeptBoard, SPEC 7.5); errors never clear it.
#include <stdint.h>

#include "model/board_merge.h"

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
// Copy of the kept board; false until any block was ever valid (a board without teams: until the time is known). `mock` (optional) says, atomically with the copy,
// whether it came from a ?mock= fixture (a mock replaces the whole board as is: no merge, never persisted).
bool relayGetBoard(KeptBoard &out, bool *mock = nullptr);
RelayStatus relayStatus();
// What the updater needs to know about the games (otaBoardSummary), without a copy of the board.
struct RelayGate {
  bool have = false;   // there is board data (or no team to have data about)
  bool mock = false;
  int64_t ts = 0;      // relay time of the board, 0 = none
  GameState state = GameState::None;
  int64_t nextStart = 0;
};
RelayGate relayGate(int64_t now);   // `now` = epoch seconds, 0 = clock unknown (the board's ts is used)
// Minimum free stack of the relay task since boot, in bytes (uxTaskGetStackHighWaterMark); 0 before relayBegin.
uint32_t relayStackHeadroom();
void relayForcePoll();                   // poll as soon as possible (serial 'r')
void relayShowMock(const char *name);    // fetch ?mock=<name> once and hold it ("live" = back to real data)
void relayListMocks();                   // print ?mock=list to Serial
