#include "board_merge.h"

#include <assert.h>

#include "config.h"

HockeyState &hockeyOf(BoardState &b, Team t) {
  assert(t != Team::Bills);
  return t == Team::Sabres ? b.sabres : b.roc;
}

const HockeyState &hockeyOf(const BoardState &b, Team t) {
  assert(t != Team::Bills);
  return t == Team::Sabres ? b.sabres : b.roc;
}

bool blockEmpty(const BillsState &s) { return s.state == GameState::None && s.nextKickoff == 0; }
bool blockEmpty(const HockeyState &s) { return s.state == GameState::None && !s.hasNext; }

static int64_t nextStartOf(const BillsState &s) { return s.nextKickoff; }
static int64_t nextStartOf(const HockeyState &s) { return s.nextStart; }

template <typename B>
static bool keptIsOver(const B &kept, int64_t now) {
  if (kept.state == GameState::In || kept.state == GameState::Post) return false;
  const int64_t ns = nextStartOf(kept);
  return ns == 0 || (now > 0 && now - ns > 6 * 3600);
}

template <typename B>
static void mergeTeam(B &kept, const B &fresh, uint32_t &freshMs, uint32_t &emptySince, uint32_t nowMs,
                      int64_t now, bool bodyStale) {
  if (!fresh.valid) return;
  const uint32_t stamp = nowMs ? nowMs : 1;
  if (fresh.stale || bodyStale) {   // R2 (a block marked stale, or a body with top-level stale)
    if (!kept.valid) kept = fresh;
    return;
  }
  if (kept.valid && blockEmpty(fresh)) {   // R1
    if (emptySince == 0) emptySince = stamp;
    const bool aged = (uint32_t)(stamp - emptySince) >= EMPTY_ACCEPT_MS;
    if (!aged && !keptIsOver(kept, now)) return;
  }
  kept = fresh;
  freshMs = stamp;
  emptySince = 0;
}

void mergeBoard(KeptBoard &k, const BoardState &fresh, uint32_t nowMs, int64_t now) {
  k.b.ts = fresh.ts;
  k.b.poll = fresh.poll;
  for (int i = 0; i < 3; i++) k.b.order[i] = fresh.order[i];
  k.b.stale = fresh.stale;
  mergeTeam(k.b.bills, fresh.bills, k.freshMs[(int)Team::Bills], k.emptySinceMs[(int)Team::Bills], nowMs, now, fresh.stale);
  mergeTeam(k.b.sabres, fresh.sabres, k.freshMs[(int)Team::Sabres], k.emptySinceMs[(int)Team::Sabres], nowMs, now, fresh.stale);
  mergeTeam(k.b.roc, fresh.roc, k.freshMs[(int)Team::Amerks], k.emptySinceMs[(int)Team::Amerks], nowMs, now, fresh.stale);
  k.b.billsOk = k.b.bills.valid;
}
