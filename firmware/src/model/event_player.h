#pragma once
// Event animation helpers (SPEC section 5 / 7): event type -> animation, animation lookup, dynamic tails and
// drawing a position. Portable: no Arduino headers. The multi-team queue that decides what plays lives in
// event_queue.h (EventQueue).
#include <stddef.h>
#include <stdint.h>

#include "../render/anim.h"
#include "../render/screens.h"
#include "bills_state.h"
#include "hockey_state.h"
#include "team_map.h"

// event.type + optional event.kind -> animation. PAT -> ExtraPoint, 2PT -> TwoPoint. TAKEAWAY: kind INT -> "PICKED OFF", FUMBLE -> "FUMBLE",
// missing/unknown kind -> generic "TAKEAWAY". AnimId::None for unknown types.
AnimId animForEvent(const char *type, const char *kind);
// Serial `a <type>`: td | pat | 2pt | fg | safety | int | fumble | take | win. AnimId::None if unknown.
AnimId animForCommand(const char *arg);
// nullptr for None, and for a hockey id without a hockey team. The Bills ids do not need the team.
const Anim *animFor(AnimId id, Team t = Team::None);
// PAT / 2PT event ids are the TD play id + "-pat" / "-2pt" (SPEC 7.1.1). Writes that TD id into `out` and returns true
// for such an id; false (out = "") otherwise.
bool patTdId(const char *id, char *out, size_t n);
// PAT / 2PT clips (ExtraPoint / TwoPoint).
bool isPatAnim(AnimId id);
// How many times the baked frames play before the dynamic tail: 2 for Touchdown / FieldGoal / ExtraPoint / TwoPoint, else 1.
int animRepeats(AnimId id);
// Word on the takeaway screen for a kind ("PICKED OFF" / "FUMBLE" / "TAKEAWAY").
const char *takeawayWord(const char *kind);

// Draws the dynamic last frame (not baked) from the current state: the live screen with the clock line for
// touchdown (the new score), the final screen for bills_win. Falls back to the normal screen choice.
void renderAnimTail(Frame &f, AnimTail tail, const BillsState &s, const SelectInput &in);

// Hockey event.type -> animation: GOAL -> HockeyGoal, WIN -> HockeyWin; None otherwise, and for a team that does not play
// hockey (Bills events go through animForEvent).
AnimId animForHockey(Team t, const char *eventType);

// Draws the dynamic last frame of a hockey animation from the current state. Goal: the live screen with the new
// score and the scorer (hkScorerText) centered in the team lettering color, or the period + clock line when the
// name does not fit or is missing. Win: the final screen with the record line ("W 15-9-3", as win_*.gif).
// Leaves `f` untouched for non-hockey ids.
void renderHockeyAnimTail(Frame &f, AnimId id, Team t, const HockeyState &s);

struct AnimPos {
  bool active = false;
  bool tail = false;        // in the dynamic last frame: renderAnimTail() / renderHockeyAnimTail()
  int frame = -1;           // baked frame index when !tail
  AnimId anim = AnimId::None;
  Team team = Team::None;   // whose animation it is
};

// Draws the current position of an animation into `f`: the baked frame (blank if corrupt), or its dynamic last
// frame. A hockey tail kind (HockeyGoal / HockeyWin) is drawn ONLY by renderHockeyAnimTail from `h` and the
// animation's own team; every other tail by renderAnimTail from `s` / `in`. Blank for an inactive position.
void renderAnimPos(Frame &f, const AnimPos &pos, const BillsState &s, const SelectInput &in, const HockeyState &h);
