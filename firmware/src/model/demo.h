#pragma once
// Demo mode (SPEC section 7): a loop through every screen and animation with built-in sample data
// (render.py's mockup data, so each screen equals its mockup). Portable and network-free.
#include <stdint.h>

#include "../render/anim.h"
#include "../render/frame.h"
#include "../render/screens.h"
#include "bills_state.h"
#include "hockey_state.h"
#include "team_map.h"

struct DemoStep {
  const char *name;
  AnimId anim;       // AnimId::None = a screen step shown for `ms`; otherwise play this animation (of demoStepTeam) to its end
  uint32_t ms;       // screen steps only
  uint8_t sample;    // which built-in BillsState (private to demo.cpp)
};

int demoStepCount();
const DemoStep &demoStep(int index);   // index wraps

// Fills the sample state and selector input for `step` at `elapsedMs` since the step began (drives the
// clock / down-line / red-zone alternation and the countdown ticks). For animation steps this is the state
// the dynamic last frame is drawn from. Render a screen step with renderScreen(chooseScreen(s, in), s, in).
void demoPrepare(const DemoStep &step, uint32_t elapsedMs, BillsState &s, SelectInput &in);

// --- Hockey steps (Sabres / Amerks): the golden-tested stills (4 s each, hockey.py's order) and the four
// animations. Their samples are the inputs of the golden tests, so each equals its mockup. No network.
bool demoStepIsHockey(const DemoStep &step);
Team demoStepTeam(const DemoStep &step);   // Team::Bills for the Bills steps
int demoFindStep(const char *name);        // case-insensitive exact name; -1 if there is none (serial `D <name>`)

// Draws a hockey still step (anim == None) into `f` at `elapsedMs` since the step began (the next-game
// countdown ticks). Leaves `f` untouched for a Bills step.
void demoRenderHockey(Frame &f, const DemoStep &step, uint32_t elapsedMs);
// The state a hockey animation step draws its dynamic tail from (hockey.py goal_anim / win_anim tails).
void demoPrepareHockey(const DemoStep &step, HockeyState &out);

// Hockey sample builders (the golden tests' and the scripted evening's): a live block (state in, detail) and a final
// (state post) against `abbr` / `bg`.
constexpr uint32_t DEMO_SEA_BG = 0x99D9D9, DEMO_HFD_BG = 0x1E5AC8;   // hockey.py's SEA and HFD
HockeyState demoHockeyLive(int us, int opp, const char *abbr, uint32_t bg, const char *per, const char *clock);
HockeyState demoHockeyFinal(int us, int opp, const char *abbr, uint32_t bg, const char *rec, const char *fin);
