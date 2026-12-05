#pragma once
// Hockey live-family screens (Sabres / Amerks), ported pixel-exactly from tools/mockups/hockey.py
// (hk_header, hk_scores, hk_live, hk_intermission, hk_shootout). SPEC sections 5.1-5.2.
// Portable C++: no Arduino headers. Every screen function clears the frame first.
#include <stddef.h>
#include <stdint.h>

#include "../model/hockey_state.h"
#include "../model/team_style.h"
#include "frame.h"

// Status line (y24-31) of the live family.
//   Clock    period (YELLOW, x1) + clock (WHITE, right edge x62); shootout group when s.per is "SO"
//   Alt      `alt` centered in `altColor` (PP/PK text, scorer, "SEA GOAL"); empty alt falls back to Clock
//   End      "END 1ST" YELLOW centered (intermission)
//   IntClock "INT" YELLOW (x1) + intermission clock WHITE right-aligned; empty clock falls back to End
enum class HkLine : uint8_t { Clock, Alt, End, IntClock };

// Full screen: header + piping, big scores, PP/PK rails (s.pp, drawn for Clock and Alt) and the status line.
void hkLive(Frame &f, Team t, const HockeyState &s, HkLine line, const char *alt, uint32_t altColor);

// Header only (no clear): hk_header(). Left bar = team bar at HEADER_DIM, right bar = opponent bg at oppDim,
// our label at (2,1), opponent abbreviation at (34,1) WHITE, team piping. `oppDim` is a double (not float) so
// dimColor rounds exactly like Python's round(v * 0.35).
void hkHeader(Frame &f, Team t, const char *oppAbbr, uint32_t oppBg, double oppDim);

// "PP 1:32" / "PK 0:48" / "POWER PLAY" / "PEN KILL" and its color (YELLOW for us, RED for them).
// Empty string (color untouched) when s.pp is None. Truncates to n-1 chars.
void hkPpText(const HockeyState &s, char *buf, size_t n, uint32_t &color);

// Scorer line fit rule (SPEC 5.3): the name when it fits in 62 px; else the part after the last hyphen if
// that fits; else false (the caller shows the period + clock line). buf receives the upper-cased text.
bool hkScorerText(const char *who, char *buf, size_t n);
