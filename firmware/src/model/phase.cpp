#include "phase.h"

#include <string.h>

#include "config.h"
#include "due.h"
#include "localtime.h"
#include "final_hold.h"
#include "same_game.h"
#include "../render/screens.h"

namespace {

// Next-game rules (SPEC 8.1 NONE / NEXT / TODAY).
Phase nextPhase(int64_t start, int64_t now) {
  if (now == 0) return start ? Phase::Next : Phase::None;
  if (start == 0 || start - now > (int64_t)NEXT_GAME_HORIZON_DAYS * 86400) return Phase::None;
  const LocalTime ln = toLocal(now), ls = toLocal(start);
  const bool today = ln.year == ls.year && ln.month == ls.month && ln.day == ls.day;
  return (today && ln.hour >= GAMEDAY_START_HOUR) ? Phase::Today : Phase::Next;
}

}  // namespace

const TeamView &PhaseTracker::view(Team t) const {
  static const TeamView none;
  const TeamView *v = views_.find(t);
  return v ? *v : none;
}

void PhaseTracker::keepOnly(const Team *list, int n) {
  track_.keepOnly(list, n);
  views_.keepOnly(list, n);
  const TeamList want(list, n), was = teams_;
  teams_ = TeamList();
  for (Team t : was)
    if (want.has(t)) teams_.add(t);
}

void PhaseTracker::update(const KeptBoard &k, int64_t now, uint32_t nowMs) {
  teams_ = k.b.list();
  track_.keepOnly(teams_.t, teams_.n);
  views_.keepOnly(teams_.t, teams_.n);
  for (int i = 0; i < k.b.n; i++) {
    const TeamBlock &blk = k.b.blocks[i];
    TeamView &v = views_.get(blk.team);
    Track &tr = track_.get(blk.team);
    v = TeamView();
    if (!blk.valid()) continue;   // view stays invalid / None; tracking untouched

    const GameState st = blk.state();
    const bool live = blk.live(), atGame = st == GameState::In && !live;
    int64_t next = blk.nextStart(), endTs;
    bool brk, win, noFinalCard = false;
    if (blk.isNfl()) {
      const BillsState &b = blk.nfl;
      brk = live && !strcmp(b.q, "HALF");
      win = b.bufScore > b.oppScore;
      endTs = b.endTs;
    } else {
      const HockeyState &h = blk.hk;
      brk = live && h.brk;
      noFinalCard = st == GameState::Post && !h.detail && h.usScore == 0 && h.oppScore == 0;   // R8
      win = h.usScore > h.oppScore;
      endTs = h.endTs;
    }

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
    const SharedGames shared = sharedGames(k.b, i);   // games a higher team already shows
    if (shared.next) next = 0;
    // The final's 06:00 cutoff runs from when the game ENDED (relay endTs) when known, so a reboot or OTA during the
    // final's day does not restart it (beta.12 2026-12-14: a Monday-night OTA kept Sunday's final up until Tuesday 06:00).
    // Without endTs (older relay): when this boot first saw "post".
    v.postSince = (st == GameState::Post && endTs > 0) ? endTs : tr.postSince;
    if ((live || atGame) && !shared.current) {
      v.phase = live ? Phase::Live : Phase::AtGame;
      v.brk = brk;
      v.start = blk.start > 0 ? blk.start : tr.curStart;
      if (live) {
        const uint32_t f = k.freshMs[i];
        if (f != tr.staleFrom && elapsedMs(nowMs, f) > LIVE_STALE_MS) tr.staleFrom = f;
        v.stale = f == 0 || f == tr.staleFrom;   // until a new block comes, however long that takes
      }
      continue;
    }
    v.start = next;
    if (st == GameState::Post && !shared.current && !noFinalCard && finalShownAt(v.postSince, now)) {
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
  for (Team t : teams_)
    if (view(t).phase == Phase::Live) return true;
  return false;
}

bool PhaseTracker::liveEarly(int64_t now) const {
  (void)now;   // the rule depends only on each live game's start
  for (Team t : teams_) {
    const TeamView &v = view(t);
    if (v.phase != Phase::Live || v.stale) continue;   // a stale live game does not keep day brightness (M1)
    if (v.start == 0) return true;
    const LocalTime ls = toLocal(v.start);
    if (ls.hour * 60 + ls.minute < LATE_START_MIN) return true;
  }
  return false;
}
