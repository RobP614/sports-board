#include "event_player.h"

#include <string.h>

#include "../gen/anims_gen.h"
#include "../render/hockey.h"
#include "team_style.h"

static_assert((int)AnimId::GoalSabres == ANIM_TABLE_COUNT, "hockey AnimIds follow the Bills table");
static_assert((int)AnimId::WinAmerks == ANIM_TABLE_COUNT + HOCKEY_ANIM_TABLE_COUNT - 1, "one AnimId per hockey anim");

static bool eq(const char *a, const char *b) { return a && b && !strcmp(a, b); }

AnimId animForEvent(const char *type, const char *kind) {
  if (!type) return AnimId::None;
  if (eq(type, "TD")) return AnimId::Touchdown;
  if (eq(type, "FG")) return AnimId::FieldGoal;
  if (eq(type, "SAFETY")) return AnimId::Safety;
  if (eq(type, "WIN")) return AnimId::BillsWin;
  if (eq(type, "TAKEAWAY")) {
    if (eq(kind, "INT")) return AnimId::TakeawayInt;
    if (eq(kind, "FUMBLE")) return AnimId::TakeawayFumble;
    return AnimId::TakeawayGeneric;   // kind missing (older relay) or unknown
  }
  return AnimId::None;
}

AnimId animForCommand(const char *arg) {
  if (!arg) return AnimId::None;
  if (eq(arg, "td")) return AnimId::Touchdown;
  if (eq(arg, "fg")) return AnimId::FieldGoal;
  if (eq(arg, "safety")) return AnimId::Safety;
  if (eq(arg, "int")) return AnimId::TakeawayInt;
  if (eq(arg, "fumble")) return AnimId::TakeawayFumble;
  if (eq(arg, "take")) return AnimId::TakeawayGeneric;
  if (eq(arg, "win")) return AnimId::BillsWin;
  return AnimId::None;
}

const Anim *animFor(AnimId id) {
  const int i = (int)id;
  if (id == AnimId::None || i < 0) return nullptr;
  if (i < ANIM_TABLE_COUNT) return ANIM_TABLE[i];
  if (i < ANIM_TABLE_COUNT + HOCKEY_ANIM_TABLE_COUNT) return HOCKEY_ANIM_TABLE[i - ANIM_TABLE_COUNT];
  return nullptr;
}

const char *takeawayWord(const char *kind) {
  if (eq(kind, "INT")) return "PICKED OFF";
  if (eq(kind, "FUMBLE")) return "FUMBLE";
  return "TAKEAWAY";
}

void renderAnimTail(Frame &f, AnimTail tail, const BillsState &s, const SelectInput &in) {
  // Hockey tails belong to renderHockeyAnimTail (a HockeyState and a team): never draw a Bills screen for them.
  if (tail == AnimTail::HockeyGoal || tail == AnimTail::HockeyWin) return;
  const ScreenKind k = chooseScreen(s, in);
  if (tail == AnimTail::Live && (k == ScreenKind::Live || k == ScreenKind::LiveDown || k == ScreenKind::LiveRedZone)) {
    screenLive(f, s, false);   // render.py: the clock line, rails if red zone
  } else if (tail == AnimTail::Final && s.valid && s.state == GameState::Post) {
    screenFinal(f, s);
  } else {
    renderScreen(f, k, s, in);
  }
}

AnimId animForHockey(Team t, const char *eventType) {
  if (t != Team::Sabres && t != Team::Amerks) return AnimId::None;
  const bool sabres = t == Team::Sabres;
  if (eq(eventType, "GOAL")) return sabres ? AnimId::GoalSabres : AnimId::GoalAmerks;
  if (eq(eventType, "WIN")) return sabres ? AnimId::WinSabres : AnimId::WinAmerks;
  return AnimId::None;
}

void renderHockeyAnimTail(Frame &f, AnimId id, Team t, const HockeyState &s) {
  const Anim *a = animFor(id);
  if (!a) return;
  if (a->tail == AnimTail::HockeyGoal) {
    char who[24];
    if (hkScorerText(s.who, who, sizeof who)) hkLive(f, t, s, HkLine::Alt, who, teamStyle(t).lettering);
    else hkLive(f, t, s, HkLine::Clock, "", 0);
  } else if (a->tail == AnimTail::HockeyWin) {
    hkFinal(f, t, s, HkFinalLine::Record);   // win_*.gif ends on the record line ("W 15-9-3")
  }
}

Team teamForAnim(AnimId id) {
  if (id == AnimId::GoalSabres || id == AnimId::WinSabres) return Team::Sabres;
  if (id == AnimId::GoalAmerks || id == AnimId::WinAmerks) return Team::Amerks;
  return Team::Bills;
}

void renderAnimPos(Frame &f, const AnimPos &pos, const BillsState &s, const SelectInput &in, const HockeyState &h) {
  const Anim *a = pos.active ? animFor(pos.anim) : nullptr;
  if (!a) {
    f.clear();
  } else if (pos.tail) {
    if (a->tail == AnimTail::HockeyGoal || a->tail == AnimTail::HockeyWin) {
      renderHockeyAnimTail(f, pos.anim, teamForAnim(pos.anim), h);
    } else {
      renderAnimTail(f, a->tail, s, in);
    }
  } else if (!animDecodeFrame(*a, pos.frame, f)) {
    f.clear();   // corrupt data: never crash, just blank
  }
}

static void copyId(char *dst, size_t n, const char *src) {
  strncpy(dst, src ? src : "", n - 1);
  dst[n - 1] = 0;
}

void EventPlayer::begin() {
  lastId_[0] = 0;
  if (store_) store_->load(lastId_, sizeof lastId_);
  lastId_[sizeof lastId_ - 1] = 0;
}

void EventPlayer::start(AnimId id, uint32_t nowMs) {
  anim_ = id;
  startMs_ = nowMs;
  tailMs_ = 0;   // the animation's own tail unless playDirect overrides it
}

void EventPlayer::startEvent(const char *id, AnimId anim, bool mock, uint32_t nowMs) {
  if (mock) {
    copyId(mockId_, sizeof mockId_, id);
  } else {
    copyId(lastId_, sizeof lastId_, id);
    if (store_) store_->save(lastId_);   // only when an animation starts
  }
  start(anim, nowMs);
}

void EventPlayer::skip(const BillsState &s, bool mock) {
  stop();
  if (!s.valid || !s.eventId[0] || !s.eventType[0] || animForEvent(s.eventType, s.eventKind) == AnimId::None) return;
  if (mock) {
    copyId(mockId_, sizeof mockId_, s.eventId);
  } else if (!eq(s.eventId, lastId_)) {
    copyId(lastId_, sizeof lastId_, s.eventId);
    if (store_) store_->save(lastId_);
  }
}

EventDecision EventPlayer::onState(const BillsState &s, uint32_t nowMs, bool mock) {
  if (!s.valid || !s.eventId[0] || !s.eventType[0]) return EventDecision::Ignored;
  const AnimId anim = animForEvent(s.eventType, s.eventKind);
  if (anim == AnimId::None) return EventDecision::Ignored;
  if (eq(s.eventId, mock ? mockId_ : lastId_)) return EventDecision::Ignored;
  if (queued_ && eq(s.eventId, queuedId_)) return EventDecision::Ignored;
  update(nowMs);
  if (active()) {   // busy: queue (one slot, latest wins)
    queued_ = true;
    copyId(queuedId_, sizeof queuedId_, s.eventId);
    queuedAnim_ = anim;
    queuedMock_ = mock;
    return EventDecision::Queued;
  }
  startEvent(s.eventId, anim, mock, nowMs);
  return EventDecision::Started;
}

void EventPlayer::playDirect(AnimId id, uint32_t nowMs, uint16_t tailMs) {
  if (!animFor(id)) return;
  queued_ = false;
  start(id, nowMs);
  tailMs_ = tailMs;
}

uint32_t EventPlayer::totalMs(const Anim &a) const { return tailMs_ ? animTotalMs(a, tailMs_) : animTotalMs(a); }

void EventPlayer::update(uint32_t nowMs) {
  if (!active()) return;
  const Anim *a = animFor(anim_);
  if ((uint32_t)(nowMs - startMs_) < totalMs(*a)) return;
  anim_ = AnimId::None;
  if (queued_) {
    queued_ = false;
    startEvent(queuedId_, queuedAnim_, queuedMock_, nowMs);
  }
}

AnimPos EventPlayer::position(uint32_t nowMs) const {
  AnimPos p;
  const Anim *a = animFor(anim_);
  if (!a) return p;
  const uint32_t el = (uint32_t)(nowMs - startMs_);
  if (el >= totalMs(*a)) return p;
  p.active = true;
  p.anim = anim_;
  uint32_t t = 0;
  for (int i = 0; i < a->frameCount; i++) {
    t += a->frames[i].ms;
    if (el < t) {
      p.frame = i;
      return p;
    }
  }
  p.tail = true;   // past the baked frames: the dynamic tail
  return p;
}
