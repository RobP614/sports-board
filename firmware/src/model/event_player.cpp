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
  if (eq(type, "PAT")) return AnimId::ExtraPoint;
  if (eq(type, "2PT")) return AnimId::TwoPoint;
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
  if (eq(arg, "pat")) return AnimId::ExtraPoint;
  if (eq(arg, "2pt")) return AnimId::TwoPoint;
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

bool patTdId(const char *id, char *out, size_t n) {
  if (out && n) out[0] = 0;
  if (!id || !out || n == 0) return false;
  const size_t len = strlen(id);
  if (len <= 4 || (strcmp(id + len - 4, "-pat") && strcmp(id + len - 4, "-2pt"))) return false;
  const size_t k = len - 4 < n - 1 ? len - 4 : n - 1;
  memcpy(out, id, k);
  out[k] = 0;
  return true;
}

bool isPatAnim(AnimId id) { return id == AnimId::ExtraPoint || id == AnimId::TwoPoint; }

int animRepeats(AnimId id) {
  return (id == AnimId::Touchdown || id == AnimId::FieldGoal || isPatAnim(id)) ? 2 : 1;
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
  if (tail == AnimTail::Live && (k == ScreenKind::Live || k == ScreenKind::LiveDown || k == ScreenKind::LiveRedZone ||
                                  k == ScreenKind::LiveBreak)) {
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
    uint32_t color = 0;
    if (hkScorerLine(t, s, who, sizeof who, color)) hkLive(f, t, s, HkLine::Alt, who, color);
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
