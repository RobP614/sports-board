#include "director.h"

#include "config.h"

namespace {

struct Item {
  Team team;
  int64_t key;
};

// Insertion sort by key (ascending), stable: equal keys keep the list order.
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
int collect(const PhaseTracker &p, Phase ph, Key key, Want want, Item out[MAX_TEAMS]) {
  int n = 0;
  for (Team t : p.teams()) {
    const TeamView &v = p.view(t);
    if (v.phase == ph && want(v)) out[n++] = {t, key(v)};
  }
  sortItems(out, n);
  return n;
}

int append(Card out[MAX_CARDS], int n, const Item *it, int m, CardKind kind, uint32_t dwell) {
  for (int i = 0; i < m && n < MAX_CARDS; i++) {
    out[n].kind = kind;
    out[n].team = it[i].team;
    out[n].dwellMs = dwell;
    n++;
  }
  return n;
}

// A live break list's "other" card: a Final outside its peek window, Today or Next (a Final in its peek window is a
// participant, never "other"), or the alerts.
bool isBreakOther(const Card &c, const PhaseTracker &p) {
  if (c.kind == CardKind::Today || c.kind == CardKind::Next || c.kind == CardKind::Alert) return true;
  return c.kind == CardKind::Final && !p.view(c.team).peek;
}

// A live game in play: not in a break, and fresh (stale counts as a break, 8.1).
bool inPlay(const PhaseTracker &p, Team t) {
  const TeamView &v = p.view(t);
  return v.phase == Phase::Live && !v.brk && !v.stale;
}

// The team after `t` in the list; the first one when `t` is not in it, None when the list is empty.
Team nextTeam(const TeamList &l, Team t) { return l.n ? l.t[(l.indexOf(t) + 1) % l.n] : Team::None; }

}  // namespace

int buildIdlePlaylist(const PhaseTracker &p, int64_t now, Team clockTeam, Card out[MAX_CARDS], IdleExtras x) {
  auto all = [](const TeamView &) { return true; };
  auto byStart = [](const TeamView &v) { return v.start; };
  auto newestFirst = [](const TeamView &v) { return -v.postSince; };
  Item it[MAX_TEAMS];

  // 0. A new alert and nothing live: its card alone, over everything else.
  if (x.alertsNew && !p.anyLive()) {
    out[0] = {CardKind::AlertNew, Team::None, x.alertNewMs};
    return 1;
  }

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

  // 2. Pre-game focus: only the game-day cards of games starting within PREGAME_FOCUS_S, and the alerts after them.
  const Card alerts = {CardKind::Alert, Team::None, x.alerts * IDLE_ALERT_MS};
  if (now != 0) {
    auto soon = [now](const TeamView &v) { return v.start > now && v.start - now <= PREGAME_FOCUS_S; };
    const int m = collect(p, Phase::Today, byStart, soon, it);
    if (m) {
      int n = append(out, 0, it, m, CardKind::Today, IDLE_TODAY_MS);
      if (x.alerts && n < MAX_CARDS) out[n++] = alerts;
      return n;
    }
  }

  int n = 0;
  n = append(out, n, it, collect(p, Phase::Final, newestFirst, all, it), CardKind::Final, IDLE_FINAL_MS);
  n = append(out, n, it, collect(p, Phase::Today, byStart, all, it), CardKind::Today, IDLE_TODAY_MS);
  n = append(out, n, it, collect(p, Phase::AtGame, byStart, all, it), CardKind::AtGame, IDLE_ATGAME_MS);
  n = append(out, n, it, collect(p, Phase::Next, byStart, all, it), CardKind::Next, IDLE_NEXT_MS);
  if (x.alerts) out[n++] = alerts;
  if (x.weather) out[n++] = {CardKind::Weather, Team::None, IDLE_WEATHER_MS};
  if (x.forecast) out[n++] = {CardKind::Forecast, Team::None, IDLE_WEATHER_MS};
  if (x.sky) out[n++] = {CardKind::Sky, Team::None, IDLE_SKY_MS};
  out[n].kind = CardKind::Clock;
  out[n].team = clockTeam;
  out[n].dwellMs = n == 0 ? CLOCK_ONLY_MS : IDLE_CLOCK_MS;
  return n + 1;
}

int buildLivePlaylist(const PhaseTracker &p, const TeamList &order, uint32_t nowMs, int &othersCursor, Team &featured,
                      Card out[MAX_CARDS], IdleExtras x) {
  (void)nowMs;   // the peek window comes from the tracker's latest update
  auto playing = [&p](Team t) { return inPlay(p, t); };
  auto isLive = [&p](Team t) { return p.view(t).phase == Phase::Live; };
  auto first = [&order](auto want) {
    for (Team t : order)
      if (want(t)) return t;
    return Team::None;
  };
  // F: first live in play in order, else first live in order. ATGAME is not LIVE (R5), so it never qualifies.
  Team F = first(playing);
  if (F == Team::None) F = first(isLive);
  if (F == Team::None) return 0;
  featured = F;

  // Participants after F: the other live teams in order, then finals in their peek window (8.3 final in the peek slot).
  Team rest[MAX_TEAMS];
  bool restFinal[MAX_TEAMS];
  int nr = 0;
  for (Team t : order)
    if (t != F && isLive(t)) {
      rest[nr] = t;
      restFinal[nr++] = false;
    }
  for (Team t : order) {
    const TeamView &v = p.view(t);
    if (v.phase == Phase::Final && v.peek) {
      rest[nr] = t;
      restFinal[nr++] = true;
    }
  }

  out[0] = Card();
  out[0].kind = CardKind::Live;
  out[0].team = F;
  if (nr == 0) {
    out[0].dwellMs = LIVE_HOLD_MS;
    if (playing(F)) return 1;
    // F in a break: one other card per cycle - other teams' Finals (newest first), Today, Next (soonest first).
    // F itself is LIVE, so it is never among them; AtGame and the clock are never "other" cards. The alerts come last.
    auto all = [](const TeamView &) { return true; };
    Item it[MAX_TEAMS];
    Item others[MAX_TEAMS + 1];
    CardKind kinds[MAX_TEAMS + 1];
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
    if (x.alerts) {
      others[m] = {Team::None, 0};
      kinds[m++] = CardKind::Alert;
    }
    if (m == 0) return 1;   // nothing else to show: F holds as in play
    if (othersCursor < 0) othersCursor = 0;
    othersCursor %= m;
    out[0].dwellMs = LIVE_BREAK_F_MS;
    out[1] = Card();
    out[1].kind = kinds[othersCursor];
    out[1].team = others[othersCursor].team;
    out[1].dwellMs = kinds[othersCursor] == CardKind::Alert ? x.alerts * IDLE_ALERT_MS : LIVE_BREAK_OTHER_MS;
    return 2;
  }

  out[0].dwellMs = nr == 1 ? LIVE2_F_MS : nr == 2 ? LIVE3_F_MS : LIVE4_F_MS;
  for (int i = 0; i < nr; i++) {
    Card &c = out[1 + i];
    c = Card();
    c.team = rest[i];
    c.kind = restFinal[i] ? CardKind::Final : CardKind::Peek;
    if (restFinal[i] || nr == 1) c.dwellMs = LIVE2_PEEK_MS;   // a final in the peek slot is always 8 s
    else if (nr > 2) c.dwellMs = LIVE4_OTHER_MS;
    else c.dwellMs = i == 0 ? LIVE3_SECOND_MS : LIVE3_THIRD_MS;
  }
  int n = 1 + nr;
  if (x.alerts && !playing(F)) out[n++] = {CardKind::Alert, Team::None, x.alerts * IDLE_ALERT_MS};
  return n;
}

bool cardFits(const Card &c, const PhaseTracker &p, IdleExtras x) {
  const Phase ph = p.view(c.team).phase;
  switch (c.kind) {
    case CardKind::Live:
    case CardKind::Peek: return ph == Phase::Live;
    case CardKind::Final: return ph == Phase::Final;
    case CardKind::Today: return ph == Phase::Today;
    case CardKind::AtGame: return ph == Phase::AtGame;
    case CardKind::Next: return ph == Phase::Next;
    case CardKind::Clock: return p.teams().n ? p.teams().has(c.team) : c.team == Team::None;
    case CardKind::Weather: return x.weather && !p.anyLive();
    case CardKind::Forecast: return x.forecast && !p.anyLive();
    case CardKind::Sky: return x.sky && !p.anyLive();
    case CardKind::Alert: {
      if (!x.alerts || x.alertOver) return false;
      for (Team t : p.teams())
        if (inPlay(p, t)) return false;
      return true;
    }
    case CardKind::AlertNew: return x.alertsNew && !x.alertOver;
    case CardKind::None: break;
  }
  return false;
}

int Director::buildPlaylist(bool live, const PhaseTracker &p, const TeamList &order, int64_t now, uint32_t nowMs,
                            Card out[MAX_CARDS], IdleExtras x) {
  if (live) {
    int unmoved = othersCursor_;   // the takeover is no step of the break cycle
    const int n = buildLivePlaylist(p, order, nowMs, x.alertsNew ? unmoved : othersCursor_, featured_, out, x);
    if (n > 0) {
      if (!x.alertsNew) return n;
      out[0] = {CardKind::AlertNew, Team::None, x.alertNewMs};
      return 1;
    }
  }
  return buildIdlePlaylist(p, now, clockTeam_, out, x);
}

const Card &Director::tick(const PhaseTracker &p, const TeamList &order, int64_t now, uint32_t nowMs, IdleExtras x) {
  // A hold ends early when a game goes live (live wins; the hold resumes for what is left once nothing is live) or
  // when its window closed sooner than the dwell set at its start (e.g. the clock was set meanwhile).
  const bool holdOver = holding_ && (p.anyLive() || !p.view(cur_.team).held);
  // A new alert takes the screen from any card at once, a held final included.
  const bool takeover = x.alertsNew && cur_.kind != CardKind::AlertNew;
  const bool boundary = !started_ || restart_ || holdOver || takeover || !cardFits(cur_, p, x) ||
                        (uint32_t)(nowMs - cardStartMs_) >= cur_.dwellMs;
  if (!boundary) return cur_;

  const bool modeChange = live_ != p.anyLive();
  live_ = p.anyLive();
  if (!p.teams().has(clockTeam_)) clockTeam_ = nextTeam(p.teams(), Team::None);   // first card, or the list changed
  n_ = buildPlaylist(live_, p, order, now, nowMs, list_, x);

  int next = 0;
  bool wrapped = false;
  // A live hold card (F alone in play) is not a step in a cycle: what follows it starts at index 0, so a break shows
  // F's break screen first and a new peek game waits for F's full slot.
  const bool afterLiveHold = cur_.kind == CardKind::Live && cur_.dwellMs == LIVE_HOLD_MS;
  // After the new-alert card the list starts from its top (again not a wrap: the clock team stays), and so it does after
  // an alert card that the start or the end of the games took off.
  const bool afterNew = cur_.kind == CardKind::AlertNew;
  const bool alertModeEnd = cur_.kind == CardKind::Alert && modeChange;
  if (started_ && !restart_ && !holding_ && !afterLiveHold && !afterNew && !alertModeEnd) {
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
    n_ = buildPlaylist(live_, p, order, now, nowMs, list_, x);
  }
  const bool onlyClock = n_ == 1 && list_[0].kind == CardKind::Clock;
  if (!live_ && started_ && !afterNew && (wrapped || onlyClock)) {
    clockTeam_ = nextTeam(p.teams(), clockTeam_);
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
  return cur_.kind != CardKind::None && cur_.kind != CardKind::Clock && isTeam(t) && t == cur_.team;
}
