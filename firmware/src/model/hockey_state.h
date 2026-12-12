#pragma once
// Parsed hockey block (SPEC section 7.1: "sabres" / "roc") in fixed-size buffers: no heap, safe to copy.
#include <ArduinoJson.h>
#include <stdint.h>

#include "colors.h"
#include "game_state.h"

enum class Team : uint8_t { Bills, Sabres, Amerks };
enum class PpSide : uint8_t { None, Us, Opp };

struct HockeyState {
  bool valid = false;            // true once filled by a successful parse
  GameState state = GameState::None;
  bool detail = false;           // false = no live detail: never show a live screen
  bool home = false;

  int usScore = 0;
  char usRec[16] = "";           // "13-11-5", "" if unknown
  char oppAbbr[6] = "";
  int oppScore = 0;
  uint32_t oppBg = COLOR_GRAY;   // 0xRRGGBB; gray if the relay did not send valid hex

  char per[6] = "";              // 1ST 2ND 3RD OT 2OT SO, raw
  char clock[8] = "";
  bool brk = false;              // intermission
  PpSide pp = PpSide::None;
  char ppClock[8] = "";          // "" if unknown
  bool so = false;               // shootout block present
  int soUs = 0, soOpp = 0;
  bool sogKnown = false;         // "sog" block present with two int fields: never show SOG 0-0 for missing data
  int sogUs = 0, sogOpp = 0;     // shots on goal, ours first

  // Intermission period summary (relay `perSum`, only while brk): the period that just ended. sumPer is "" when
  // unknown (missing, or a label other than 1ST / 2ND / 3RD / OT); each pair is known only with two non-negative ints.
  char sumPer[4] = "";
  bool sumGoalsKnown = false;
  int sumGoalsUs = 0, sumGoalsOpp = 0;   // goals scored in that period, ours first
  bool sumSogKnown = false;
  int sumSogUs = 0, sumSogOpp = 0;       // shots in that period, ours first

  // Amerks power-play counts (relay `ppc`, live away games only): running PP opportunities and PP goals, ours first.
  // Known only with four non-negative ints; the board infers a power play from their changes (model/ahl_pp.h).
  bool ppcKnown = false;
  int ppcUs = 0, ppcOpp = 0, ppcUsGoals = 0, ppcOppGoals = 0;

  char eventId[40] = "";
  char eventType[8] = "";        // GOAL | WIN | ""
  char who[17] = "";             // scorer, max 16 chars
  char fin[4] = "";              // post only: "" | "OT" | "SO"
  int64_t endTs = 0;             // post only: epoch seconds the game ended (relay endTs), 0 = not sent

  bool hasNext = false;
  int64_t nextStart = 0;         // epoch seconds, 0 = unknown
  char nextDay[12] = "";
  char nextTime[10] = "";
  bool nextHome = false;
  char nextAbbr[6] = "";
  uint32_t nextBg = COLOR_GRAY;

  int poll = 30;                 // clamped to 3..21600
  char src[6] = "";              // nhl | espn | ht | web
  bool stale = false;
};

// Reads one hockey block. Returns false (leaving `out` untouched) only when `o` is not an object or "state" is
// not one of none/pre/in/post. Missing or wrongly typed fields get defaults; unknown fields are ignored.
bool parseHockeyObject(JsonObjectConst o, HockeyState &out);
