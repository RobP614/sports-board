#include "director.h"

#include "config.h"

namespace {

struct Item {
  Team team;
  int64_t key;
};

// Insertion sort by key (ascending), stable: equal keys keep Team order.
void sortItems(Item *it, int n) {
  for (int i = 1; i < n; i++) {
    const Item x = it[i];
    int j = i - 1;
    while (j >= 0 && it[j].key > x.key) {
      it[j + 1] = it[j];
      j--;
    }
    it[j + 1] = x;
  }
}

// Teams in phase `ph` (and passing `want`, if given), sorted by key.
template <typename Key, typename Want>
int collect(const PhaseTracker &p, Phase ph, Key key, Want want, Item out[3]) {
  int n = 0;
  for (int i = 0; i < 3; i++) {
    const TeamView &v = p.view((Team)i);
    if (v.phase == ph && want(v)) out[n++] = {(Team)i, key(v)};
  }
  sortItems(out, n);
  return n;
}

int append(Card out[8], int n, const Item *it, int m, CardKind kind, uint32_t dwell) {
  for (int i = 0; i < m && n < 8; i++) {
    out[n].kind = kind;
    out[n].team = it[i].team;
    out[n].dwellMs = dwell;
    n++;
  }
  return n;
}

Team nextTeam(Team t) { return (Team)(((int)t + 1) % 3); }

}  // namespace

int buildIdlePlaylist(const PhaseTracker &p, int64_t now, Team clockTeam, Card out[8]) {
  auto all = [](const TeamView &) { return true; };
  auto byStart = [](const TeamView &v) { return v.start; };
  auto newestFirst = [](const TeamView &v) { return -v.postSince; };
  Item it[3];

  // 1. Fresh final, nothing live: that card alone for the fresh time left.
  if (!p.anyLive()) {
    const int m = collect(p, Phase::Final, newestFirst, [](const TeamView &v) { return v.fresh && v.freshLeftMs; }, it);
    if (m) {
      out[0] = Card();
      out[0].kind = CardKind::Final;
      out[0].team = it[0].team;
      out[0].dwellMs = p.view(it[0].team).freshLeftMs;
      return 1;
    }
  }

  // 2. Pre-game focus: only the game-day cards of games starting within PREGAME_FOCUS_S.
  if (now != 0) {
    auto soon = [now](const TeamView &v) { return v.start > now && v.start - now <= PREGAME_FOCUS_S; };
    const int m = collect(p, Phase::Today, byStart, soon, it);
    if (m) return append(out, 0, it, m, CardKind::Today, IDLE_TODAY_MS);
  }

  int n = 0;
  n = append(out, n, it, collect(p, Phase::Final, newestFirst, all, it), CardKind::Final, IDLE_FINAL_MS);
  n = append(out, n, it, collect(p, Phase::Today, byStart, all, it), CardKind::Today, IDLE_TODAY_MS);
  n = append(out, n, it, collect(p, Phase::AtGame, byStart, all, it), CardKind::AtGame, IDLE_ATGAME_MS);
  n = append(out, n, it, collect(p, Phase::Next, byStart, all, it), CardKind::Next, IDLE_NEXT_MS);
  out[n].kind = CardKind::Clock;
  out[n].team = clockTeam;
  out[n].dwellMs = n == 0 ? CLOCK_ONLY_MS : IDLE_CLOCK_MS;
  return n + 1;
}

bool cardFits(const Card &c, const PhaseTracker &p) {
  const Phase ph = p.view(c.team).phase;
  switch (c.kind) {
    case CardKind::Live:
    case CardKind::Peek: return ph == Phase::Live;
    case CardKind::Final: return ph == Phase::Final;
    case CardKind::Today: return ph == Phase::Today;
    case CardKind::AtGame: return ph == Phase::AtGame;
    case CardKind::Next: return ph == Phase::Next;
    case CardKind::Clock: return true;
    case CardKind::None: break;
  }
  return false;
}

int Director::buildPlaylist(bool live, const PhaseTracker &p, const Team order[3], int64_t now, uint32_t nowMs,
                            Card out[8]) {
  (void)order;
  (void)nowMs;
  if (live) {
    // Task 5.4: return buildLivePlaylist(...). Until then live mode shows the idle playlist.
    return buildIdlePlaylist(p, now, clockTeam_, out);
  }
  return buildIdlePlaylist(p, now, clockTeam_, out);
}

const Card &Director::tick(const PhaseTracker &p, const Team order[3], int64_t now, uint32_t nowMs) {
  const bool boundary =
      !started_ || restart_ || !cardFits(cur_, p) || (uint32_t)(nowMs - cardStartMs_) >= cur_.dwellMs;
  if (!boundary) return cur_;

  live_ = p.anyLive();
  n_ = buildPlaylist(live_, p, order, now, nowMs, list_);

  int next = 0;
  bool wrapped = false;
  if (started_ && !restart_ && !holding_) {
    for (int i = 0; i < n_; i++) {
      if (sameCard(list_[i], cur_)) {
        next = i + 1;
        break;
      }
    }
    if (next >= n_) {
      next = 0;
      wrapped = true;
    }
  }
  const bool onlyClock = n_ == 1 && list_[0].kind == CardKind::Clock;
  if (!live_ && started_ && (wrapped || onlyClock)) {
    clockTeam_ = nextTeam(clockTeam_);
    for (int i = 0; i < n_; i++)
      if (list_[i].kind == CardKind::Clock) list_[i].team = clockTeam_;
  }

  holding_ = n_ == 1 && list_[0].kind == CardKind::Final;   // only the fresh-final case gives a lone Final card
  cur_ = list_[next];
  cardStartMs_ = nowMs;
  started_ = true;
  restart_ = false;
  featured_ = cur_.team;   // Task 5.4: live mode takes F from buildLivePlaylist
  return cur_;
}

bool Director::isFeatured(Team t) const {
  if (live_) return t == featured_;
  return cur_.kind != CardKind::None && cur_.kind != CardKind::Clock && t == cur_.team;
}
