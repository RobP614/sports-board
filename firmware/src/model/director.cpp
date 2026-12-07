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

// A live break list's "other" card: a Final outside its peek window, Today or Next (a Final in its peek window is a
// participant, never "other").
bool isBreakOther(const Card &c, const PhaseTracker &p) {
  if (c.kind == CardKind::Today || c.kind == CardKind::Next) return true;
  return c.kind == CardKind::Final && !p.view(c.team).peek;
}

Team nextTeam(Team t) { return (Team)(((int)t + 1) % 3); }

}  // namespace

int buildIdlePlaylist(const PhaseTracker &p, int64_t now, Team clockTeam, Card out[8]) {
  auto all = [](const TeamView &) { return true; };
  auto byStart = [](const TeamView &v) { return v.start; };
  auto newestFirst = [](const TeamView &v) { return -v.postSince; };
  Item it[3];

  // 1. Held final, nothing live: that card alone for the hold time left (8.5).
  if (!p.anyLive()) {
    const int m = collect(p, Phase::Final, newestFirst, [](const TeamView &v) { return v.held && v.holdLeftMs; }, it);
    if (m) {
      out[0] = Card();
      out[0].kind = CardKind::Final;
      out[0].team = it[0].team;
      out[0].dwellMs = p.view(it[0].team).holdLeftMs;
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

int buildLivePlaylist(const PhaseTracker &p, const Team order[3], uint32_t nowMs, int &othersCursor, Team &featured,
                      Card out[8]) {
  (void)nowMs;   // the peek window comes from the tracker's latest update
  // The relay order, made a full permutation (a missing or repeated team is filled in Team order).
  Team ord[3];
  int no = 0;
  bool seen[3] = {false, false, false};
  for (int i = 0; i < 3; i++) {
    const int t = (int)order[i];
    if (t >= 0 && t < 3 && !seen[t]) {
      seen[t] = true;
      ord[no++] = (Team)t;
    }
  }
  for (int t = 0; t < 3; t++)
    if (!seen[t]) ord[no++] = (Team)t;

  auto inPlay = [&p](Team t) {
    const TeamView &v = p.view(t);
    return v.phase == Phase::Live && !v.brk && !v.stale;   // stale counts as a break (8.1)
  };
  // F: first live in play in order, else first live in order. ATGAME is not LIVE (R5), so it never qualifies.
  int fi = -1;
  for (int i = 0; i < 3 && fi < 0; i++)
    if (inPlay(ord[i])) fi = i;
  for (int i = 0; i < 3 && fi < 0; i++)
    if (p.view(ord[i]).phase == Phase::Live) fi = i;
  if (fi < 0) return 0;
  const Team F = ord[fi];
  featured = F;

  // Participants after F: the other live teams in order, then finals in their peek window (8.3 final in the peek slot).
  Team rest[2];
  bool restFinal[2];
  int nr = 0;
  for (int i = 0; i < 3; i++)
    if (ord[i] != F && p.view(ord[i]).phase == Phase::Live) {
      rest[nr] = ord[i];
      restFinal[nr++] = false;
    }
  for (int i = 0; i < 3; i++) {
    const TeamView &v = p.view(ord[i]);
    if (v.phase == Phase::Final && v.peek) {
      rest[nr] = ord[i];
      restFinal[nr++] = true;
    }
  }

  out[0] = Card();
  out[0].kind = CardKind::Live;
  out[0].team = F;
  if (nr == 0) {
    out[0].dwellMs = LIVE_HOLD_MS;
    if (inPlay(F)) return 1;
    // F in a break: one other card per cycle - other teams' Finals (newest first), Today, Next (soonest first).
    // F itself is LIVE, so it is never among them; AtGame and the clock are never "other" cards.
    auto all = [](const TeamView &) { return true; };
    Item it[3];
    Item others[3];
    CardKind kinds[3];
    int m = 0;
    auto add = [&](int cnt, CardKind kind) {
      for (int i = 0; i < cnt; i++) {
        others[m] = it[i];
        kinds[m++] = kind;
      }
    };
    add(collect(p, Phase::Final, [](const TeamView &v) { return -v.postSince; }, all, it), CardKind::Final);
    add(collect(p, Phase::Today, [](const TeamView &v) { return v.start; }, all, it), CardKind::Today);
    add(collect(p, Phase::Next, [](const TeamView &v) { return v.start; }, all, it), CardKind::Next);
    if (m == 0) return 1;   // nothing else to show: F holds as in play
    if (othersCursor < 0) othersCursor = 0;
    othersCursor %= m;
    out[0].dwellMs = LIVE_BREAK_F_MS;
    out[1] = Card();
    out[1].kind = kinds[othersCursor];
    out[1].team = others[othersCursor].team;
    out[1].dwellMs = LIVE_BREAK_OTHER_MS;
    return 2;
  }

  out[0].dwellMs = nr == 1 ? LIVE2_F_MS : LIVE3_F_MS;
  for (int i = 0; i < nr; i++) {
    Card &c = out[1 + i];
    c = Card();
    c.team = rest[i];
    c.kind = restFinal[i] ? CardKind::Final : CardKind::Peek;
    if (restFinal[i] || nr == 1) c.dwellMs = LIVE2_PEEK_MS;   // a final in the peek slot is always 8 s
    else c.dwellMs = i == 0 ? LIVE3_SECOND_MS : LIVE3_THIRD_MS;
  }
  return 1 + nr;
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
  if (live) {
    const int n = buildLivePlaylist(p, order, nowMs, othersCursor_, featured_, out);
    if (n > 0) return n;
  }
  return buildIdlePlaylist(p, now, clockTeam_, out);
}

const Card &Director::tick(const PhaseTracker &p, const Team order[3], int64_t now, uint32_t nowMs) {
  // A hold ends early when a game goes live (live wins; the hold resumes for what is left once nothing is live) or
  // when its window closed sooner than the dwell set at its start (e.g. the clock was set meanwhile).
  const bool holdOver = holding_ && (p.anyLive() || !p.view(cur_.team).held);
  const bool boundary =
      !started_ || restart_ || holdOver || !cardFits(cur_, p) || (uint32_t)(nowMs - cardStartMs_) >= cur_.dwellMs;
  if (!boundary) return cur_;

  live_ = p.anyLive();
  n_ = buildPlaylist(live_, p, order, now, nowMs, list_);

  int next = 0;
  bool wrapped = false;
  // A live hold card (F alone in play) is not a step in a cycle: what follows it starts at index 0, so a break shows
  // F's break screen first and a new peek game waits for F's full slot.
  const bool afterLiveHold = cur_.kind == CardKind::Live && cur_.dwellMs == LIVE_HOLD_MS;
  if (started_ && !restart_ && !holding_ && !afterLiveHold) {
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
  // Live break list [F, other]: wrapping to F starts a new cycle, so the next other card comes up.
  if (live_ && started_ && wrapped && n_ == 2 && isBreakOther(list_[1], p)) {
    othersCursor_++;
    n_ = buildPlaylist(live_, p, order, now, nowMs, list_);
  }
  const bool onlyClock = n_ == 1 && list_[0].kind == CardKind::Clock;
  if (!live_ && started_ && (wrapped || onlyClock)) {
    clockTeam_ = nextTeam(clockTeam_);
    for (int i = 0; i < n_; i++)
      if (list_[i].kind == CardKind::Clock) list_[i].team = clockTeam_;
  }

  holding_ = n_ == 1 && list_[0].kind == CardKind::Final;   // only the held-final case gives a lone Final card
  cur_ = list_[next];
  cardStartMs_ = nowMs;
  started_ = true;
  restart_ = false;
  if (!live_) featured_ = cur_.team;   // live mode: F was set by buildLivePlaylist
  return cur_;
}

bool Director::isFeatured(Team t) const {
  if (live_) return t == featured_;
  return cur_.kind != CardKind::None && cur_.kind != CardKind::Clock && t == cur_.team;
}
