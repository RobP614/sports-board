#pragma once
// Hockey screens for every hockey team in the catalog, ported pixel-exactly from tools/mockups/hockey.py
// (hk_header, hk_scores, hk_live, hk_intermission, hk_shootout). SPEC sections 5.1-5.2.
// Portable C++: no Arduino headers. Every screen function clears the frame first.
#include <stddef.h>
#include <stdint.h>

#include "../model/hockey_state.h"
#include "../model/team_map.h"
#include "frame.h"

// Status line (y24-31) of the live family.
//   Clock    period (YELLOW, x1) + clock (WHITE, right edge x62); shootout group when s.per is "SO". An AHL team: the
//            period only (the HockeyTech clock moves only at whistles, SPEC 5.2)
//   Alt      `alt` centered in `altColor` (PP/PK text, scorer, "SEA GOAL"); empty alt falls back to Clock
//   End      "END 1ST" YELLOW centered (intermission)
//   IntClock "INT" YELLOW (x1) + intermission clock WHITE right-aligned; empty clock falls back to End
//   Sog      shots on goal by team (hkSogText): our shots WHITE centered on x16 (under our score), the opponent's
//            WHITE centered on x48, "SOG" GRAY centered on x32 ("25 SOG 19"); unknown shots fall back to Clock
enum class HkLine : uint8_t { Clock, Alt, End, IntClock, Sog };

// Full screen: header + piping, big scores, PP/PK rails (s.pp, drawn for Clock, Alt and Sog) and the status line.
void hkLive(Frame &f, Team t, const HockeyState &s, HkLine line, const char *alt, uint32_t altColor);

// Header only (no clear): hk_header(). Left bar = team bar at HEADER_DIM, right bar = opponent bg at oppDim,
// our label at (2,1), opponent abbreviation at (34,1) WHITE, team piping. `oppDim` is a double (not float) so
// dimColor rounds exactly like Python's round(v * 0.35).
void hkHeader(Frame &f, Team t, const char *oppAbbr, uint32_t oppBg, double oppDim);

// "PP 1:32" / "PK 0:48" / "POWER PLAY" / "PEN KILL" and its color (YELLOW for us, RED for them).
// Empty string (color untouched) when s.pp is None. Truncates to n-1 chars.
void hkPpText(const HockeyState &s, char *buf, size_t n, uint32_t &color);

// The two shot counts of the Sog line: `us` and `opp` receive "25" / "19" (truncated to n-1). False with both "" when
// the relay did not send shots (s.sogKnown false): no SOG line, never 0 for missing data.
bool hkSogText(const HockeyState &s, char *us, char *opp, size_t n);

// Intermission period summary (SPEC 5.2): two full-screen frames, each a two-team table on black.
//   y0-9    scope B8 YELLOW at (2,1): s.sumPer ("1ST" / "2ND" / "3RD" / "OT") on the period frame, "GAME" on the game frame;
//           column heads B8 GRAY: "G" right-aligned to x40, "SOG" right-aligned to x62
//   y11-20  us: team bar x0-20 at HEADER_DIM (as the live header), our label centred on the bar in team lettering;
//           numbers B8 WHITE right-aligned under their heads
//   y22-31  opponent: s.oppBg bar (oppBarColor, as the live header), s.oppAbbr WHITE; numbers as above
// Period frame: that period only (s.sumGoals*, s.sumSog*). Game frame: the game score so far and the game shots (s.sog*).
// A column with no data is never drawn and never shows 0: with only one known column it collapses to x62 under its full
// name ("GOALS", or "SOG" for a period frame with shots but no goals), so the header reads "2ND GOALS" / "GAME GOALS".
struct HkSumTable {
  char scope[5];          // "2ND", "GAME"
  bool goalsKnown;
  int goalsUs, goalsOpp;
  bool sogKnown;
  int sogUs, sogOpp;
};
// Fills `out` and returns whether the frame exists: the period frame needs a known period with goals or shots; the
// game frame needs known game shots or a period summary (otherwise the intermission shows just END / INT).
bool hkSumTable(const HockeyState &s, bool gameFrame, HkSumTable &out);
// Draws one frame for team `t` (clears first); an unavailable frame is left black.
void hkPeriodSummary(Frame &f, Team t, const HockeyState &s, bool gameFrame);

// Which line takes the status-line alternate slot: have[] = {power play, scorer, SOG} applicability. Returns the
// index (0 = PP, 1 = scorer, 2 = SOG), or -1 when none apply. A power play takes every turn (the scorer and SOG are
// suspended until it ends); otherwise the (cycle % count)-th applicable line, so the scorer and SOG alternate. `cycle`
// is ms / (HK_ALT_CLOCK_MS + HK_ALT_LINE_MS). The opponent-goal line is the caller's and outranks all of these.
int hkAltPick(const bool have[3], uint32_t cycle);

// Scorer line fit rule (SPEC 5.3): the name when it fits in 62 px; else the part after the last hyphen if
// that fits; else false (the caller shows the period + clock line). buf receives the upper-cased text.
bool hkScorerText(const char *who, char *buf, size_t n);

// The shared scorer line (SPEC 5.2/5.3), used by the goal animation tail and the live alternation: hkScorerText of
// s.who, drawn in the team's lettering color. False (buf empty) when there is no scorer or it does not fit.
bool hkScorerLine(Team t, const HockeyState &s, char *buf, size_t n, uint32_t &color);

// --- Final, next-game, at-game and clock cards (SPEC 5.4-5.5) -----------------------------------------------
// Final status line (y24-31), 4 s / 3 s alternation:
//   Status   "FINAL" / "FINAL OT" / "FINAL SO" (from s.fin) WHITE
//   Record   "W 15-9-3" GREEN / "L 14-10-3" GRAY / "OTL 14-10-4" AMBER; the prefix is dropped when the line is wider
//            than 62 px; an empty usRec shows "WIN" / "LOSS" / "OT LOSS". OTL = a loss with s.fin non-empty.
enum class HkFinalLine : uint8_t { Status, Record };
// Header as live, opponent bar at WIN_OPP_DIM x HEADER_DIM after our win, the loser's score GRAY. Win = usScore > oppScore.
void hkFinal(Frame &f, Team t, const HockeyState &s, HkFinalLine line);

// Next-game bottom line (y24): Day = s.nextDay WHITE, Time = s.nextTime YELLOW, HomeAway = "HOME"/"AWAY" WHITE,
// GameDay = "GAME DAY" YELLOW.
enum class HkNextLine : uint8_t { Day, Time, HomeAway, GameDay };
// Split header (x0-20 team, wider when our abbreviation needs it / the rest the opponent from s.nextAbbr / s.nextBg), "AT"/"VS"
// label centered in the opponent's part (prefix dropped when the label does not fit), the Bills countdown (drawCountdown) from s.nextStart - now at y11-22
// (negative clamps to 0:00:00; nextStart 0 = unknown: no countdown), and the bottom line.
void hkNext(Frame &f, Team t, const HockeyState &s, int64_t now, HkNextLine line);

// Game in progress with no live detail: header like the next card but from the current game (s.oppAbbr, s.oppBg,
// s.home), "HOME GAME" / "AWAY GAME" WHITE y12 and "UNDERWAY" YELLOW y22.
void hkAtGame(Frame &f, Team t, const HockeyState &s);

// Clock card: "GO <NAME>" over the team's stripes and the local 12-hour time. The Bills keep screenOffseason; Team::None
// (a board without teams) gives "SPORTS" over "BOARD" and the time.
void hkClockCard(Frame &f, Team t, int hour24, int minute);
