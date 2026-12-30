#include "cards.h"

#include <stdio.h>
#include <string.h>

#include "../model/localtime.h"
#include "colors.h"
#include "config.h"
#include "hockey.h"
#include "screens.h"

namespace {

bool isAhl(Team t) { return isLeague(t, League::Ahl); }

// Bills Live / Peek / Final / Today / Next. The selector is given inputs that never pick a system screen.
void billsCard(Frame &f, const Card &c, const KeptBoard &k, const TeamView &v, int64_t now, uint32_t ms) {
  const BillsState &s = billsOf(k.b);
  SelectInput in;
  in.now = now;
  in.phaseMs = ms;
  in.liveStale = v.stale;
  in.downPhase = ms % (LIVE_CLOCK_MS + LIVE_DOWN_MS) >= LIVE_CLOCK_MS;
  int64_t remaining = s.nextKickoff - now;
  if (remaining < 0) remaining = 0;
  switch (c.kind) {
    case CardKind::Live:
      renderScreen(f, chooseScreen(s, in), s, in);
      break;
    case CardKind::Peek:
      if (v.brk) screenHalftime(f, s);
      else if (v.stale) screenLiveStale(f, s);
      else screenLive(f, s, false);   // rails on, no red-zone bar, no down line
      break;
    case CardKind::Final: screenFinal(f, s); break;
    case CardKind::Today: screenGameDay(f, s, remaining, gameDayLineAt(ms)); break;
    case CardKind::Next:
      if (now == 0) {
        screenNextGameStatic(f, s);
      } else {
        screenNextGame(f, s, (int)(remaining / 86400), (int)(remaining % 86400 / 3600), (int)(remaining % 3600 / 60),
                       (int)(remaining % 60), nextLineAt(s, ms));
      }
      break;
    default: f.clear(); break;   // the Bills have no AtGame card
  }
}

void hockeyLive(Frame &f, Team t, const HockeyState &kept, const TeamView &v, const AltTracker &alt, uint32_t ms,
                uint32_t slotStartMs) {
  // An AHL power play is inferred from the ppc counts (the relay's pp is always null for them), never with a time.
  HockeyState ahl;
  if (isAhl(t)) {
    ahl = kept;
    ahl.pp = alt.inferredPp(t);
    ahl.ppClock[0] = 0;
  }
  const HockeyState &s = isAhl(t) ? ahl : kept;
  if (v.brk) {
    HockeyState h = s;
    if (v.stale) h.clock[0] = 0;   // a frozen intermission clock is not shown: IntClock falls back to End
    // END 1ST 2 s -> INT + clock 2 s -> period summary 4 s -> game summary 4 s (SPEC 5.2), from the start of this card's
    // slot, so it always opens at END. A summary frame without data drops out of the cycle.
    HkSumTable sum;
    const bool haveP = hkSumTable(s, false, sum);
    const bool haveG = hkSumTable(s, true, sum);
    const uint32_t cycle = HK_INT_END_MS + HK_INT_CLOCK_MS + (haveP ? HK_INT_SUM_MS : 0) + (haveG ? HK_INT_SUM_MS : 0);
    uint32_t ph = (uint32_t)(ms - slotStartMs) % cycle;
    if (ph < HK_INT_END_MS) {
      hkLive(f, t, h, HkLine::End, "", 0);
      return;
    }
    ph -= HK_INT_END_MS;
    if (ph < HK_INT_CLOCK_MS) {
      hkLive(f, t, h, HkLine::IntClock, "", 0);
      return;
    }
    ph -= HK_INT_CLOCK_MS;
    hkPeriodSummary(f, t, s, !(haveP && ph < HK_INT_SUM_MS));
    return;
  }
  if (!strcmp(s.per, "SO")) {
    hkLive(f, t, s, HkLine::Clock, "", 0);
    return;
  }
  if (v.stale) {
    HockeyState h = s;
    h.clock[0] = 0;
    hkLive(f, t, h, HkLine::Clock, "", 0);
    return;
  }
  const uint32_t now = ms;
  if (alt.oppGoal(t, now)) {
    char line[16];
    snprintf(line, sizeof line, "%s GOAL", s.oppAbbr);
    hkLive(f, t, s, HkLine::Alt, line, COLOR_GRAY);
    return;
  }
  // The alternate slot: PP/PK alone while it applies, else our last scorer and SOG in turn (SPEC 5.2).
  char lines[2][24] = {"", ""};
  uint32_t colors[2] = {0, 0};
  hkPpText(s, lines[0], sizeof lines[0], colors[0]);
  if (alt.scorer(t, now)) hkScorerLine(t, s, lines[1], sizeof lines[1], colors[1]);
  // AHL teams show their shots on the status row all the time, so SOG is not in their rotation (SPEC 5.2).
  const bool have[3] = {lines[0][0] != 0, lines[1][0] != 0, s.sogKnown && !isAhl(t)};
  const int pick = hkAltPick(have, ms / (HK_ALT_CLOCK_MS + HK_ALT_LINE_MS));
  if (pick < 0 || ms % (HK_ALT_CLOCK_MS + HK_ALT_LINE_MS) < HK_ALT_CLOCK_MS) hkLive(f, t, s, HkLine::Clock, "", 0);
  else if (pick == 2) hkLive(f, t, s, HkLine::Sog, "", 0);
  else hkLive(f, t, s, HkLine::Alt, lines[pick], colors[pick]);
}

// Final card (SPEC 5.4, 8.5): status / record 4 s / 3 s on the global ms. In the post-game hold with the game's shots
// known: the final card 4 s, then the GAME table (final score + SOG) 4 s, from the slot start; the final card's line
// takes turns per cycle (status, then record). Unknown shots: the final card only (a GOALS-only table would repeat the
// score).
void hockeyFinal(Frame &f, Team t, const HockeyState &s, const TeamView &v, uint32_t ms, uint32_t slotStartMs) {
  if (v.held && s.sogKnown) {
    const uint32_t cycleMs = HK_HOLD_FINAL_MS + HK_HOLD_SUM_MS;
    const uint32_t el = ms - slotStartMs;
    if (el % cycleMs >= HK_HOLD_FINAL_MS) {
      hkPeriodSummary(f, t, s, true);
      return;
    }
    hkFinal(f, t, s, (el / cycleMs) % 2 == 0 ? HkFinalLine::Status : HkFinalLine::Record);
    return;
  }
  hkFinal(f, t, s, ms % (HK_FINAL_STATUS_MS + HK_FINAL_RECORD_MS) < HK_FINAL_STATUS_MS ? HkFinalLine::Status
                                                                                      : HkFinalLine::Record);
}

void hockeyPeek(Frame &f, Team t, const HockeyState &s, const TeamView &v) {
  if (v.brk) {
    hkLive(f, t, s, HkLine::End, "", 0);
  } else if (v.stale) {
    HockeyState h = s;
    h.clock[0] = 0;
    hkLive(f, t, h, HkLine::Clock, "", 0);
  } else {
    hkLive(f, t, s, HkLine::Clock, "", 0);
  }
}

void hockeyNext(Frame &f, Team t, const HockeyState &s, int64_t now, uint32_t ms, bool today) {
  HkNextLine steps[3];
  int n = 0;
  steps[n++] = today ? HkNextLine::GameDay : HkNextLine::Day;
  steps[n++] = HkNextLine::Time;
  if (isAhl(t)) steps[n++] = HkNextLine::HomeAway;
  hkNext(f, t, s, now, steps[(ms / NEXT_LINE_MS) % (uint32_t)n]);
}

}  // namespace

void AltTracker::update(const KeptBoard &k, const EventEnd &e, uint32_t nowMs) {
  const TeamList teams = k.b.list();
  keepOnly(teams.t, teams.n);
  static const HockeyState none;
  const HockeyState *ahl = &none;
  for (int i = 0; i < k.b.n; i++) {
    const Team t = k.b.blocks[i].team;
    if (!isHockey(t)) continue;
    Track &tr = t_.get(t);
    const HockeyState &s = k.b.blocks[i].hk;
    if (isAhl(t)) ahl = &s;
    if (!s.valid || s.state != GameState::In) {
      tr.seen = false;
      continue;
    }
    const bool shootout = s.so || !strcmp(s.per, "SO");
    if (tr.seen && !shootout && !strcmp(tr.prevAbbr, s.oppAbbr) && s.oppScore > tr.prevOpp) {
      tr.goalOn = true;
      tr.goalStartMs = nowMs;
    }
    tr.seen = true;
    snprintf(tr.prevAbbr, sizeof tr.prevAbbr, "%s", s.oppAbbr);
    tr.prevOpp = s.oppScore;
  }
  ahlPp_.step(*ahl, nowMs);
  for (const Team t : teams) {   // over is over: the stamps come round again after 49 days
    Track *tr = t_.find(t);
    if (!tr) continue;
    if (!oppGoal(t, nowMs)) tr->goalOn = false;
    if (!scorer(t, nowMs)) tr->scorerOn = false;
  }
  Track *scored = e.valid && e.anim == AnimId::HockeyGoal ? t_.find(e.team) : nullptr;
  if (scored) {
    scored->scorerOn = true;
    scored->scorerEndMs = e.endMs;
  }
}

bool AltTracker::oppGoal(Team t, uint32_t nowMs) const {
  const Track *tr = t_.find(t);
  return tr && tr->goalOn && (uint32_t)(nowMs - tr->goalStartMs) < HK_OPP_GOAL_MS;
}

bool AltTracker::scorer(Team t, uint32_t nowMs) const {
  const Track *tr = t_.find(t);
  return tr && tr->scorerOn && (uint32_t)(nowMs - tr->scorerEndMs) < HK_SCORER_WINDOW_MS;
}

void SlotClock::update(const Card &c, bool brk, uint32_t nowMs) {
  const bool same = have_ && sameCard(c, cur_) && brk == brk_ && (int32_t)(nowMs - start_) >= 0;
  if (!same) start_ = nowMs;
  cur_ = c;
  brk_ = brk;
  have_ = true;
}

void renderCard(Frame &f, const Card &c, const KeptBoard &k, const PhaseTracker &p, const AltTracker &alt, int64_t now,
                uint32_t ms, uint32_t slotStartMs) {
  if (c.kind == CardKind::None || (c.kind != CardKind::Clock && !isTeam(c.team))) {
    f.clear();
    return;
  }
  if (c.kind == CardKind::Clock) {
    const LocalTime lt = toLocal(now);
    hkClockCard(f, c.team, lt.hour, lt.minute);
    return;
  }
  const TeamView &v = p.view(c.team);
  if (isLeague(c.team, League::Nfl)) {
    billsCard(f, c, k, v, now, ms);
    return;
  }
  const HockeyState &s = hockeyOf(k.b, c.team);
  switch (c.kind) {
    case CardKind::Live: hockeyLive(f, c.team, s, v, alt, ms, slotStartMs); break;
    case CardKind::Peek: hockeyPeek(f, c.team, s, v); break;
    case CardKind::Final: hockeyFinal(f, c.team, s, v, ms, slotStartMs); break;
    case CardKind::Today: hockeyNext(f, c.team, s, now, ms, true); break;
    case CardKind::Next: hockeyNext(f, c.team, s, now, ms, false); break;
    case CardKind::AtGame: hkAtGame(f, c.team, s); break;
    default: f.clear(); break;
  }
}
