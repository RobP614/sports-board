#include "board_merge.h"

#include <string.h>

#include "config.h"
#include "localtime.h"

bool blockEmpty(const BillsState &s) { return s.state == GameState::None && s.nextKickoff == 0; }
bool blockEmpty(const HockeyState &s) { return s.state == GameState::None && !s.hasNext; }

static bool blockEmpty(const TeamBlock &b) { return b.isNfl() ? blockEmpty(b.nfl) : blockEmpty(b.hk); }

static bool keptIsOver(const TeamBlock &kept, int64_t now) {
  if (kept.state() == GameState::In || kept.state() == GameState::Post) return false;
  const int64_t ns = kept.nextStart();
  return ns == 0 || (now > 0 && now - ns > 6 * 3600);
}

static void mergeTeam(TeamBlock &kept, const TeamBlock &fresh, uint32_t &freshMs, uint32_t &emptySince, uint32_t nowMs,
                      int64_t now, bool bodyStale) {
  if (!fresh.valid()) return;
  const uint32_t stamp = nowMs ? nowMs : 1;
  if (fresh.stale() || bodyStale) {   // R2 (a block marked stale, or a body with top-level stale)
    if (!kept.valid()) {
      kept = fresh;
      kept.setStale();
    }
    return;
  }
  if (kept.valid() && blockEmpty(fresh)) {   // R1
    if (emptySince == 0) emptySince = stamp;
    const bool aged = (uint32_t)(stamp - emptySince) >= EMPTY_ACCEPT_MS;
    if (!aged && !keptIsOver(kept, now)) return;
  }
  kept = fresh;
  freshMs = stamp;
  emptySince = 0;
}

void keepTeams(KeptBoard &k, const Team *list, int n) {
  const TeamList want(list, n);
  const auto move = [&k](int to, int from) {
    k.b.blocks[to] = k.b.blocks[from];
    k.freshMs[to] = k.freshMs[from];
    k.emptySinceMs[to] = k.emptySinceMs[from];
  };
  int kept = 0;
  for (int i = 0; i < k.b.n; i++) {   // drop what left the list
    if (!want.has(k.b.blocks[i].team)) continue;
    if (kept != i) move(kept, i);
    kept++;
  }
  k.b.n = kept;
  for (Team t : want) {   // add what is new; the list holds at most MAX_TEAMS, so there is room
    if (k.b.find(t)) continue;
    k.freshMs[k.b.n] = k.emptySinceMs[k.b.n] = 0;
    k.b.add(t);
  }
  for (int i = 0; i < want.n; i++) {   // both now hold the same teams: put them in the list's order
    int j = i;
    while (k.b.blocks[j].team != want.t[i]) j++;
    if (j == i) continue;
    const TeamBlock b = k.b.blocks[i];   // one block (about 400 bytes) on the stack
    const uint32_t fresh = k.freshMs[i], empty = k.emptySinceMs[i];
    move(i, j);
    k.b.blocks[j] = b;
    k.freshMs[j] = fresh;
    k.emptySinceMs[j] = empty;
  }
}

void mergeBoard(KeptBoard &k, const BoardState &fresh, const Team *list, int n, uint32_t nowMs, int64_t now) {
  keepTeams(k, list, n);
  k.b.ts = fresh.ts;
  k.b.poll = fresh.poll;
  k.b.stale = fresh.stale;
  for (int i = 0; i < k.b.n; i++)
    if (const TeamBlock *f = fresh.find(k.b.blocks[i].team))
      mergeTeam(k.b.blocks[i], *f, k.freshMs[i], k.emptySinceMs[i], nowMs, now, fresh.stale);
}

void stampFresh(KeptBoard &k, uint32_t nowMs) {
  for (int i = 0; i < k.b.n; i++) {
    k.freshMs[i] = k.b.blocks[i].valid() ? (nowMs ? nowMs : 1) : 0;
    k.emptySinceMs[i] = 0;
  }
}

// "H:MM AM" / "HH:MM PM", exactly.
static bool isClockText(const char *t) {
  const auto digit = [](char c) { return c >= '0' && c <= '9'; };
  int hour = 0, n = 0;
  while (n < 2 && digit(*t)) {
    hour = hour * 10 + (*t++ - '0');
    n++;
  }
  if (n == 0 || hour < 1 || hour > 12) return false;
  if (t[0] != ':' || t[1] < '0' || t[1] > '5' || !digit(t[2])) return false;
  t += 3;
  return !strcmp(t, " AM") || !strcmp(t, " PM");
}

template <size_t D, size_t T>
static void localizeNext(int64_t start, char (&day)[D], char (&time)[T]) {
  const bool noText = !day[0] && !time[0];
  if (start == 0 || !(noText || isClockText(time))) return;
  formatDay(start, day, D);
  formatTime12(start, time, T);
}

void localizeBoard(BoardState &b) {
  for (int i = 0; i < b.n; i++) {
    TeamBlock &t = b.blocks[i];
    if (t.isNfl()) localizeNext(t.nfl.nextKickoff, t.nfl.nextDay, t.nfl.nextTime);
    else localizeNext(t.hk.nextStart, t.hk.nextDay, t.hk.nextTime);
  }
}
