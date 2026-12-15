#pragma once
// Parsed relay contract (SPEC section 4) in fixed-size buffers: no heap, safe to copy.
#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>

#include "config.h"
#include "game_state.h"
#include "hockey_state.h"

enum class Poss : uint8_t { None, Buf, Opp };
// Optional relay "brk": the latest ESPN play is a stoppage (SPEC 7.1 Bills block). Unknown / absent = None.
enum class BillsBreak : uint8_t { None, Tv, ToBuf, ToOpp, TwoMin, End1, End3, End4 };

struct BillsState {
  bool valid = false;        // true once filled by a successful parse
  GameState state = GameState::None;

  int bufScore = 0;
  int bufTo = 0;             // timeouts remaining 0..3
  char bufRec[8] = "";       // "10-1"

  char oppAbbr[6] = "";      // "NE"
  char oppName[16] = "";     // "PATRIOTS"
  int oppScore = 0;
  int oppTo = 0;
  uint32_t oppBg = 0x969696; // 0xRRGGBB; neutral gray if the relay did not send it
  uint32_t oppFg = 0xFFFFFF;

  bool home = false;         // BUF is the home team
  char q[8] = "";            // raw contract value: Q1..Q4, OT, HALF, FINAL, ""
  char clock[8] = "";
  Poss poss = Poss::None;
  char dd[16] = "";          // raw: "2ND & 7"
  char spot[8] = "";
  bool redzone = false;
  BillsBreak brk = BillsBreak::None;   // "tv" | "to_buf" | "to_opp" | "2min" | "end1" | "end3" | "end4"

  char eventId[EVENT_ID_LEN] = "";   // 8.4: 40-byte id buffers everywhere
  char eventType[10] = "";   // TD FG SAFETY TAKEAWAY WIN or ""
  char eventKind[8] = "";    // optional (TAKEAWAY only): INT | FUMBLE; "" when missing/null (older relay)
  int64_t endTs = 0;         // post only: epoch seconds the game ended (relay endTs), 0 = not sent (older relay)

  char nextDay[12] = "";     // "SUN 12/6"
  char nextTime[10] = "";    // "4:25 PM"
  char nextOpp[24] = "";     // "AT PATRIOTS"
  char nextTv[8] = "";
  char nextAbbr[6] = "";     // optional next.abbr: the NEXT opponent ("CHI"); "" = older relay, cards fall back to oppAbbr
  uint32_t nextBg = 0x969696; // optional next.bg (0xRRGGBB); neutral gray when absent or bad
  int64_t nextKickoff = 0;   // epoch seconds, 0 = unknown

  int poll = 30;             // seconds until the next poll (clamped to 3..21600)
  int64_t ts = 0;            // relay time, epoch seconds, 0 = unknown
  bool stale = false;
};

// Reads one bills block (a JSON object). Same rules as parseBills; the field reads live here.
bool parseBillsObject(JsonObjectConst o, BillsState &out);

// Parses a relay /board body: requires root["bills"] to be an object and reads it with parseBillsObject. The
// envelope's top-level ts/poll (poll clamped) replace the block's when present. Returns false and leaves `out`
// untouched on any failure.
bool parseBoard(const char *json, size_t len, BillsState &out);

// One /board body, each block parsed independently (SPEC 7.1).
struct BoardState {
  int64_t ts = 0;            // relay time, epoch seconds, 0 = unknown
  int poll = 30;             // clamped to 3..21600
  bool billsOk = false;      // the bills block parsed
  BillsState bills;
  HockeyState sabres, roc;   // valid=false when the block is missing or bad
  // Display order from the relay's "order" (keys "roc", "bills", "sabres"). Unknown entries and duplicates are
  // skipped, missing teams are appended in the default order; a missing or non-array "order" gives the default.
  Team order[3] = {Team::Amerks, Team::Bills, Team::Sabres};
  bool stale = false;        // top-level "stale": the whole body is last-good (SPEC 7.1)
};

// Parses a relay /board body: true when it is a JSON object with at least one valid block (bills, sabres or
// roc). A bad or missing block leaves that block invalid and never affects the others. Top-level ts/poll
// (poll clamped) are used when present; they also replace the bills block's own (the same envelope rule as
// parseBoard, so parseBoardAll(x).bills equals parseBoard(x)). Also reads top-level "order" and "stale".
// Returns false and leaves `out` untouched otherwise.
bool parseBoardAll(const char *json, size_t len, BoardState &out);

// Parses a bare bills block body. Returns false (and leaves `out` untouched) if the body is not a JSON
// object with a recognised "state". Missing/null/wrongly-typed fields get defaults; unknown fields
// are ignored.
bool parseBills(const char *json, size_t len, BillsState &out);

// Helpers used by the renderer (portable, unit-tested).
// "Q1".."Q4" -> "1ST".."4TH", "OT*" -> "OT", anything else is returned unchanged.
const char *quarterText(const char *q);
// "2ND & 7" -> "2ND AND 7". If the result is wider than maxWidth px (B8), " AND" is dropped
// ("4TH & GOAL" -> "4TH GOAL"). Output is NUL-terminated and truncated to outSize.
void downLineText(const char *dd, char *out, size_t outSize, int maxWidth = 62);
// Stoppage label for the live status line ("TV BREAK", "TIMEOUT", "2 MIN WARN", "END 1ST" / "END 3RD" / "END 4TH"); ""
// for None. The relay names the quarter that ended (ESPN's status has already moved on to the next one).
void breakLabel(const BillsState &s, char *out, size_t outSize);
BillsBreak parseBreak(const char *v);
// Clamp the relay's poll hint to 3..21600 s.
int clampPollSeconds(int poll);
// "none" / "pre" / "in" / "post"
const char *gameStateName(GameState s);
