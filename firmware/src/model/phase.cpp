#include "phase.h"

#include <string.h>

#include "config.h"
#include "eastern.h"
#include "final_hold.h"
#include "../render/screens.h"

namespace {

// Next-game rules (SPEC 8.1 NONE / NEXT / TODAY).
Phase nextPhase(int64_t start, int64_t now) {
  if (now == 0) return start ? Phase::Next : Phase::None;
  if (start == 0 || start - now > (int64_t)NEXT_GAME_HORIZON_DAYS * 86400) return Phase::None;
  const LocalTime ln = toEastern(now), ls = toEastern(start);
  const bool today = ln.year == ls.year && ln.month == ls.month && ln.day == ls.day;
  return (today && ln.hour >= GAMEDAY_START_HOUR) ? Phase::Today : Phase::Next;
}

}  // namespace

void PhaseTracker::update(const KeptBoard &k, int64_t now, uint32_t nowMs) {
  for (int i = 0; i < 3; i++) {
    const Team t = (Team)i;
    TeamView &v = views_[i];
    Track &tr = track_[i];
    v = TeamView();

    bool valid, live = false, atGame = false, brk = false, noFinalCard = false, win = false;
    GameState st;
    int64_t next, endTs = 0;
    if (t == Team::Bills) {
      const BillsState &b = k.b.bills;
      valid = b.valid;
      st = b.state;
      next = b.nextKickoff;
      live = st == GameState::In;
      brk = live && !strcmp(b.q, "HALF");
      win = b.bufScore > b.oppScore;
      endTs = b.endTs;
    } else {
      const HockeyState &h = hockeyOf(k.b, t);
      valid = h.valid;
      st = h.state;
      next = h.hasNext ? h.nextStart : 0;
      live = st == GameState::In && h.detail;
      atGame = st == GameState::In && !h.detail;
      brk = live && h.brk;
      noFinalCard = st == GameState::Post && !h.detail && h.usScore == 0 && h.oppScore == 0;   // R8
      win = h.usScore > h.oppScore;
      endTs = h.endTs;
    }
    if (!valid) continue;   // view stays invalid / None; tracking untouched

    // Transitions against the previous update.
    if (st == GameState::Post) {
      if (tr.seen && tr.prev != GameState::Post) {   // R3: change seen in this boot
        tr.postSince = now;
        tr.seenEndMs = nowMs ? nowMs : 1;
      } else if (!tr.seen) {                         // already post at the first update: no fallback hold
        tr.postSince = now;
        tr.seenEndMs = 0;
      } else if (tr.postSince == 0) {                // first seen without a clock
        tr.postSince = now;
      }
    } else {
      tr.postSince = 0;
      tr.seenEndMs = 0;
    }
    if (st == GameState::Pre || st == GameState::None) tr.curStart = next;   // R4
    else if (st == GameState::In && (!tr.seen || tr.prev == GameState::Post)) tr.curStart = 0;   // unknown start
    tr.seen = true;
    tr.prev = st;

    v.valid = true;
    // The final's 06:00 cutoff runs from when the game ENDED (relay endTs) when known, so a reboot or OTA during the
    // final's day does not restart it (beta.12 2026-12-14: a Monday-night OTA kept Sunday's final up until Tuesday 06:00).
    // Without endTs (older relay): when this boot first saw "post".
    v.postSince = (st == GameState::Post && endTs > 0) ? endTs : tr.postSince;
    if (live || atGame) {
      v.phase = live ? Phase::Live : Phase::AtGame;
      v.brk = brk;
      v.start = tr.curStart;
      if (live) {
        const uint32_t f = k.freshMs[i];
        v.stale = f == 0 || (uint32_t)(nowMs - f) > LIVE_STALE_MS;
      }
      continue;
    }
    v.start = next;
    if (st == GameState::Post && !noFinalCard && finalShownAt(v.postSince, now)) {
      v.phase = Phase::Final;
      v.holdLeftMs = finalWindowLeftMs(endTs, now, tr.seenEndMs, nowMs, finalHoldS(win));
      v.held = v.holdLeftMs > 0;
      v.peek = finalWindowLeftMs(endTs, now, tr.seenEndMs, nowMs, FINAL_PEEK_S) > 0;
      continue;
    }
    v.phase = nextPhase(next, now);
  }
}

bool PhaseTracker::anyLive() const {
  for (const TeamView &v : views_)
    if (v.phase == Phase::Live) return true;
  return false;
}

bool PhaseTracker::liveEarly(int64_t now) const {
  (void)now;   // the rule depends only on each live game's start
  for (const TeamView &v : views_) {
    if (v.phase != Phase::Live || v.stale) continue;   // a stale live game does not keep day brightness (M1)
    if (v.start == 0) return true;
    const LocalTime ls = toEastern(v.start);
    if (ls.hour * 60 + ls.minute < LATE_START_MIN) return true;
  }
  return false;
}
