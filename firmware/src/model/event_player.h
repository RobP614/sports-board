#pragma once
// Event animation player (SPEC section 5 / 7). Portable: no Arduino headers, no NVS (the id store is injected),
// time is passed in (millis()), so every decision is unit-tested on the host.
//
// Rules:
//  - A poll with event.id != the last PLAYED id starts the animation for event.type, once.
//  - The last played id is persisted (written only when a real event's animation starts) so a reboot never
//    replays the same event; a new id still plays.
//  - Mock fixtures (`m <name>`) DO play, but never touch the persisted id (they dedupe on their own id).
//  - A newer event arriving mid-animation is queued (at most one, the latest wins) and plays afterwards.
#include <stddef.h>
#include <stdint.h>

#include "../render/anim.h"
#include "../render/screens.h"
#include "bills_state.h"
#include "hockey_state.h"

// Persistence of the last played event id (firmware: NVS Preferences namespace "bb", key "evid").
class EventIdStore {
 public:
  virtual ~EventIdStore() {}
  virtual void load(char *out, size_t outSize) = 0;   // "" if nothing stored
  virtual void save(const char *id) = 0;
};

// event.type + optional event.kind -> animation. TAKEAWAY: kind INT -> "PICKED OFF", FUMBLE -> "FUMBLE",
// missing/unknown kind -> generic "TAKEAWAY". AnimId::None for unknown types.
AnimId animForEvent(const char *type, const char *kind);
// Serial `a <type>`: td | fg | safety | int | fumble | take | win. AnimId::None if unknown.
AnimId animForCommand(const char *arg);
const Anim *animFor(AnimId id);   // nullptr for None
// Word on the takeaway screen for a kind ("PICKED OFF" / "FUMBLE" / "TAKEAWAY").
const char *takeawayWord(const char *kind);

// Draws the dynamic last frame (not baked) from the current state: the live screen with the clock line for
// touchdown (the new score), the final screen for bills_win. Falls back to the normal screen choice.
void renderAnimTail(Frame &f, AnimTail tail, const BillsState &s, const SelectInput &in);

// Hockey event.type -> animation for that team: GOAL -> Goal{Team}, WIN -> Win{Team}; None otherwise (and for
// Team::Bills, whose events go through animForEvent).
AnimId animForHockey(Team t, const char *eventType);

// Draws the dynamic last frame of a hockey animation from the current state. Goal: the live screen with the new
// score and the scorer (hkScorerText) centered in the team lettering color, or the period + clock line when the
// name does not fit or is missing. Win: the final screen with the record line ("W 15-9-3", as win_*.gif).
// Leaves `f` untouched for non-hockey ids.
void renderHockeyAnimTail(Frame &f, AnimId id, Team t, const HockeyState &s);

// The team an animation belongs to: Sabres / Amerks for the hockey ids, Bills for the rest (and None).
Team teamForAnim(AnimId id);

enum class EventDecision : uint8_t { Ignored, Started, Queued };

struct AnimPos {
  bool active = false;
  bool tail = false;        // in the dynamic last frame: renderAnimTail() / renderHockeyAnimTail()
  int frame = -1;           // baked frame index when !tail
  AnimId anim = AnimId::None;
};

// Draws the current position of an animation into `f`: the baked frame (blank if corrupt), or its dynamic last
// frame. A hockey tail kind (HockeyGoal / HockeyWin) is drawn ONLY by renderHockeyAnimTail from `h` and the
// animation's own team; every other tail by renderAnimTail from `s` / `in`. Blank for an inactive position.
void renderAnimPos(Frame &f, const AnimPos &pos, const BillsState &s, const SelectInput &in, const HockeyState &h);

class EventPlayer {
 public:
  explicit EventPlayer(EventIdStore *store = nullptr) : store_(store) {}

  void begin();   // loads the persisted id (call once at boot)

  // Feed the latest state (every loop is fine: unchanged ids are ignored). `mock` = the state comes from a
  // `m <name>` fixture (plays, but is never persisted).
  EventDecision onState(const BillsState &s, uint32_t nowMs, bool mock);
  // Safe mode: mark the state's event as handled WITHOUT playing it (persisted like a played one for a real
  // event), and drop anything playing or queued, so a stale animation never replays when safe mode ends.
  void skip(const BillsState &s, bool mock);
  // Serial `a <type>` / demo: start now, replacing anything playing; never persisted, no dedupe, drops the queue.
  // `tailMs` != 0 replaces the animation's dynamic tail duration (HK_GOAL_TAIL_UNFEATURED_MS for a goal that is
  // not on the featured screen); ignored for animations without a dynamic tail.
  void playDirect(AnimId id, uint32_t nowMs, uint16_t tailMs = 0);
  // Leaving mock mode: forget the mock's event id.
  void clearMock() { mockId_[0] = 0; }
  // Cancel the current animation and the queue (demo mode exit).
  void stop() {
    anim_ = AnimId::None;
    queued_ = false;
  }

  // Call every loop: ends a finished animation and starts the queued one, if any.
  void update(uint32_t nowMs);
  bool active() const { return anim_ != AnimId::None; }
  AnimPos position(uint32_t nowMs) const;

  const char *lastPlayedId() const { return lastId_; }
  const char *queuedId() const { return queued_ ? queuedId_ : ""; }
  AnimId currentAnim() const { return anim_; }

 private:
  void start(AnimId id, uint32_t nowMs);
  uint32_t totalMs(const Anim &a) const;   // baked + tail (tailMs_ when set)
  void startEvent(const char *id, AnimId anim, bool mock, uint32_t nowMs);

  EventIdStore *store_;
  char lastId_[28] = "";    // last REAL event id whose animation started (mirrors the store)
  char mockId_[28] = "";    // last mock event id (memory only)
  AnimId anim_ = AnimId::None;
  uint32_t startMs_ = 0;
  uint16_t tailMs_ = 0;     // dynamic tail override for the current animation (0 = Anim::tailMs)
  bool queued_ = false;
  char queuedId_[28] = "";
  AnimId queuedAnim_ = AnimId::None;
  bool queuedMock_ = false;
};
