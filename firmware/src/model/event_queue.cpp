#include "event_queue.h"

#include <stdlib.h>
#include <string.h>

#include "final_hold.h"
#include "same_game.h"

static bool eq(const char *a, const char *b) { return a && b && !strcmp(a, b); }

static void copyId(char *dst, size_t n, const char *src) {
  strncpy(dst, src ? src : "", n - 1);
  dst[n - 1] = 0;
}

// Ranking for onBoard's return value: Started > Queued > Recorded > Ignored.
static int strength(EventDecision d) {
  switch (d) {
    case EventDecision::Started: return 3;
    case EventDecision::Queued: return 2;
    case EventDecision::Recorded: return 1;
    default: return 0;
  }
}

// FG / SAFETY / TAKEAWAY: no dynamic tail; unfeatured they get R6's hold instead.
static bool holdsWhenUnfeatured(AnimId id) {
  return id == AnimId::FieldGoal || id == AnimId::Safety || id == AnimId::TakeawayInt ||
         id == AnimId::TakeawayFumble || id == AnimId::TakeawayGeneric;
}

// One team's event fields from the board (football or hockey).
struct TeamEvent {
  const char *id;
  const char *type;
  const char *src;   // "" for football (no src)
  AnimId anim;
  bool noPlay;       // hockey detail:false
  int score;         // hockey: ours
};

static TeamEvent teamEvent(const TeamBlock &b) {
  if (b.isNfl()) return {b.nfl.eventId, b.nfl.eventType, "", animForEvent(b.nfl.eventType, b.nfl.eventKind), false, 0};
  const HockeyState &h = b.hk;
  return {h.eventId, h.eventType, h.src, animForHockey(b.team, h.eventType), !h.detail, h.usScore};
}

// A block the queue looks at: not missing, and not stale (a mock is shown as it is).
static bool hasNews(const TeamBlock &b, bool mock) { return b.valid() && (mock || !b.stale()); }

static bool hasEvent(const TeamEvent &e) { return e.id[0] && e.type[0] && e.anim != AnimId::None; }

// "<game>-g<n>" (the relay's ids for the ESPN fallback): n, else -1.
static int scoreId(const char *id) {
  const char *p = strrchr(id, '-');
  if (!p || p[1] != 'g' || p[2] < '0' || p[2] > '9') return -1;
  char *end = nullptr;
  const long n = strtol(p + 2, &end, 10);
  return *end ? -1 : (int)n;
}

bool TakenBack::step(const TeamBlock &b, bool known, uint32_t nowMs, bool &sameGame, bool &dropped) {
  sameGame = dropped = false;
  if (b.isNfl() || b.state() != GameState::In) {
    inGame = false;
    return false;
  }
  const HockeyState &h = b.hk;
  const bool flipped = h.src[0] && src[0] && !eq(h.src, src);
  // The same game as at the last block: by id within a source (ids differ between sources), else by the opponent.
  const bool byId = !flipped && gid[0] && b.gid[0];
  const int64_t apart = start && b.start ? llabs(start - b.start) : 0;
  sameGame = inGame && (byId ? eq(gid, b.gid) : eq(opp, h.oppAbbr) && apart < SAME_GAME_S);
  bool hold = false;
  const bool newId = !eq(id, h.eventId);
  if (!sameGame) {
    lagScore = 0;
    idScore = h.usScore;
  } else {
    dropped = h.usScore < score;
    if (flipped || dropped) {
      lagScore = flipped && dropped ? score : 0;
      lagSinceMs = nowMs;
    }
    if (lagScore && (h.usScore > lagScore || (uint32_t)(nowMs - lagSinceMs) >= SOURCE_LAG_MS)) lagScore = 0;
    if (newId) {
      const bool fellBack = h.usScore < idScore && h.usScore <= score;
      hold = fellBack || lagScore;
      idScore = h.usScore;
    } else if (idBack && h.usScore < idScore) {
      idScore = h.usScore;   // it came back a poll before our score did
    }
  }
  inGame = true;
  if (h.src[0]) copyId(src, sizeof src, h.src);
  copyId(gid, sizeof gid, b.gid);
  copyId(opp, sizeof opp, h.oppAbbr);
  start = b.start;
  score = h.usScore;
  if (newId) {
    copyId(id, sizeof id, h.eventId);
    idBack = sameGame && (known || !h.eventId[0]);
  }
  return hold;
}

bool EventQueue::Known::has(const char *id) const {
  for (const auto &x : ids)
    if (x.id[0] && eq(x.id, id)) return true;
  return false;
}

void EventQueue::Known::remember(const char *id) {
  if (!id[0] || has(id)) return;
  ids[nextSlot] = Id();
  copyId(ids[nextSlot].id, sizeof ids[nextSlot].id, id);
  nextSlot = (uint8_t)((nextSlot + 1) % EVENT_MEMORY);
}

void EventQueue::Known::loseScoreIdsAbove(int score, uint32_t nowMs) {
  for (auto &x : ids) {
    if (x.lost || scoreId(x.id) <= score) continue;
    x.lost = true;
    x.lostMs = nowMs;
  }
}

void EventQueue::Known::settleLost(const char *id, int score, uint32_t nowMs) {
  for (auto &x : ids) {
    if (!x.lost) continue;
    if (elapsedMs(nowMs, x.lostMs) >= SCORE_ID_LOST_MS) x = Id();
    else if (eq(x.id, id) && scoreId(id) <= score) x.lost = false;
  }
}

bool EventQueue::Known::owes(const TeamEvent &e, uint32_t nowMs) const {
  if (!owedId[0] || e.anim != AnimId::HockeyGoal) return false;
  return e.score >= owedScore || (eq(e.id, owedId) && elapsedMs(nowMs, owedMs) >= SCORE_ID_LOST_MS);
}

void EventQueue::oweWaiting(Known &k, Team t, int score, uint32_t nowMs) {
  for (int i = 0; i < qLen_; i++) {
    const Pending &p = q_[i];
    if (p.team != t || p.mock || p.anim != AnimId::HockeyGoal || p.score <= score) continue;
    copyId(k.owedId, sizeof k.owedId, p.id);
    k.owedScore = p.score;
    k.owedMs = nowMs;
    dropQueued(t);
    return;
  }
}

EventQueue::Known &EventQueue::known(Team t) {
  if (Known *k = known_.find(t)) return *k;
  Known &k = known_.get(t);
  if (store_) store_->load(t, k.lastId, sizeof k.lastId);
  k.lastId[sizeof k.lastId - 1] = 0;
  k.remember(k.lastId);
  return k;
}

const char *EventQueue::lastPlayedId(Team t) const {
  const Known *k = known_.find(t);
  return k ? k->lastId : "";
}

// Played or recorded before, as far as the queue remembers.
bool EventQueue::handled(Team t, const char *id, bool mock) const {
  if (mock) {
    const MockId *m = mock_.find(t);
    return m && eq(m->id, id);
  }
  const Known *k = known_.find(t);
  return k && k->has(id);
}

// A valid real block was seen: true when it may only record (8.4 priming, 7.2 source flip). A missing src ("") neither
// counts as a flip nor replaces the remembered source. `takenBack`: see TakenBack::step.
bool EventQueue::noteRealBlock(Known &k, const TeamBlock &b, const TeamEvent &e, uint32_t nowMs, bool &takenBack) {
  bool recordOnly = !k.primed;
  k.primed = true;
  if (e.src[0]) {
    if (k.src[0] && !eq(e.src, k.src)) recordOnly = true;
    copyId(k.src, sizeof k.src, e.src);
  }
  bool sameGame, dropped;
  takenBack = k.takenBack.step(b, k.has(e.id), nowMs, sameGame, dropped) && e.anim == AnimId::HockeyGoal;
  if (!sameGame) k.owedId[0] = 0;
  if (dropped) {
    oweWaiting(k, b.team, e.score, nowMs);
    k.loseScoreIdsAbove(e.score, nowMs);
  }
  k.settleLost(e.id, e.score, nowMs);
  return recordOnly;
}

void EventQueue::begin(const TeamList &list) {
  known_.clear();
  for (Team t : list) known(t);
}

void EventQueue::keepOnly(const Team *list, int n) {
  known_.keepOnly(list, n);
  const TeamList want(list, n);
  for (int i = qLen_ - 1; i >= 0; i--)
    if (!want.has(q_[i].team)) dropQueued(q_[i].team);
  if (active() && !direct_ && !want.has(team_)) anim_ = next_ = AnimId::None;   // update() starts the next waiting one
  if (lastEnd_.valid && !want.has(lastEnd_.team)) lastEnd_ = EventEnd();
}

const char *EventQueue::queuedId(Team t) const {
  for (int i = 0; i < qLen_; i++)
    if (q_[i].team == t) return q_[i].id;
  return "";
}

void EventQueue::dropQueued(Team t) {
  for (int i = 0; i < qLen_; i++) {
    if (q_[i].team != t) continue;
    for (int j = i + 1; j < qLen_; j++) q_[j - 1] = q_[j];
    qLen_--;
    return;
  }
}

// Marks `id` handled without playing it. A newer id recorded for a team drops that team's waiting event.
void EventQueue::record(Team t, const char *id, bool mock) {
  dropQueued(t);
  if (mock) {
    MockId &m = mock_.get(t);
    copyId(m.id, sizeof m.id, id);
    return;
  }
  Known &k = known(t);
  k.remember(id);
  if (eq(id, k.lastId)) return;
  copyId(k.lastId, sizeof k.lastId, id);
  if (store_) store_->save(t, k.lastId);
}

void EventQueue::startAnim(AnimId id, Team t, bool featured, uint32_t nowMs, uint16_t tailMs) {
  anim_ = id;
  team_ = t;
  featured_ = featured;
  direct_ = false;
  startMs_ = nowMs;
  tailMs_ = tailMs;
}

void EventQueue::tellStart(Team t, const char *id, bool mock, bool direct, bool oldNews) {
  if (onStart_) onStart_({t, anim_, id, mock, direct, oldNews});
}

// Starts a waiting / new event. The tail is decided here, from the featured mask at start time (8.4).
void EventQueue::startPending(const Pending &p, uint64_t featuredMask, uint32_t nowMs) {
  if (p.mock) {
    MockId &m = mock_.get(p.team);
    copyId(m.id, sizeof m.id, p.id);
  } else {
    Known &k = known(p.team);
    k.remember(p.id);
    copyId(k.lastId, sizeof k.lastId, p.id);
    if (store_) store_->save(p.team, k.lastId);   // persisted when the animation starts
  }
  const bool featured = featuredMask & teamBit(p.team);
  uint16_t tail = 0;   // 0 = the animation's own tail (WIN always; FG / SAFETY / TAKEAWAY have none)
  if (p.anim == AnimId::HockeyGoal) tail = featured ? HK_GOAL_TAIL_MS : HK_GOAL_TAIL_UNFEATURED_MS;
  else if ((p.anim == AnimId::Touchdown || isPatAnim(p.anim)) && !featured) tail = TD_TAIL_UNFEATURED_MS;
  if (p.tdFirst) {   // the TD was never seen: touchdown (own tail), then the PAT clip with the tail decided here
    next_ = p.anim;
    nextTail_ = tail;
    startAnim(AnimId::Touchdown, p.team, featured, nowMs, 0);
  } else {
    startAnim(p.anim, p.team, featured, nowMs, tail);
  }
  tellStart(p.team, p.id, p.mock, false, p.oldNews);
}

EventDecision EventQueue::feedTeam(const TeamBlock &b, const TeamEvent &e, bool shared, uint64_t featuredMask,
                                   uint32_t nowMs, bool mock, bool anyLive, bool oldNews) {
  const Team t = b.team;
  bool recordOnly = e.noPlay || shared;
  if (anyLive && isWinReplayId(e.id)) recordOnly = true;   // 8.4: a WIN replay never interrupts a live game
  bool takenBack = false;
  if (!mock && noteRealBlock(known(t), b, e, nowMs, takenBack)) recordOnly = true;   // R7: mocks never prime
  if (!hasEvent(e)) return EventDecision::Ignored;
  const char *id = e.id;
  if (!mock) {
    Known &k = known(t);
    if (k.owes(e, nowMs)) {   // not celebrated yet, so neither a source change nor TakenBack stops it
      recordOnly = e.noPlay || shared;
      takenBack = false;
    } else if (eq(id, k.owedId)) {
      return EventDecision::Ignored;   // the id outlasts the score by a poll
    }
  }
  if (recordOnly && !mock) {
    if (eq(id, lastPlayedId(t))) {
      known(t).remember(id);   // may have been forgotten (settleLost)
      return EventDecision::Ignored;
    }
  } else if (handled(t, id, mock)) {
    return EventDecision::Ignored;
  }
  if (recordOnly || takenBack) {
    record(t, id, mock);
    return EventDecision::Recorded;
  }
  bool tdFirst = false;
  char td[EVENT_ID_LEN];
  if (b.isNfl() && isPatAnim(e.anim) && patTdId(id, td, sizeof td)) tdFirst = !handled(t, td, mock);
  // Already waiting with this id: nothing. A newer id for a waiting team replaces it in place.
  Pending *slot = nullptr;
  for (int j = 0; j < qLen_; j++)
    if (q_[j].team == t) slot = &q_[j];
  if (slot && eq(slot->id, id) && slot->mock == mock) return EventDecision::Ignored;
  Pending p;
  p.team = t;
  p.anim = e.anim;
  p.mock = mock;
  p.tdFirst = tdFirst;   // a waiting TD replaced by its own PAT: still played first
  p.oldNews = oldNews || (slot && tdFirst && slot->oldNews && eq(slot->id, td));   // that TD is as old as it was
  p.score = e.score;
  copyId(p.id, sizeof p.id, id);
  if (!mock) {   // it pays what the team was owed; the owed goal itself is no goal any more when it shows up later
    Known &k = known(t);
    if (!eq(id, k.owedId)) k.remember(k.owedId);
    k.owedId[0] = 0;
  }
  if (slot) {
    *slot = p;
    return EventDecision::Queued;
  }
  if (active() || qLen_ > 0) {
    if (qLen_ < MAX_TEAMS) q_[qLen_++] = p;   // at most one per team, so MAX_TEAMS slots always suffice
    return EventDecision::Queued;
  }
  startPending(p, featuredMask, nowMs);
  return EventDecision::Started;
}

EventDecision EventQueue::onBoard(const KeptBoard &k, uint64_t featuredMask, uint32_t nowMs, bool mock,
                                  bool oldNews) {
  const TeamList l = k.b.list();
  if (mock) mock_.keepOnly(l.t, l.n);
  else keepOnly(l.t, l.n);
  update(featuredMask, nowMs);
  EventDecision best = EventDecision::Ignored;
  const bool anyLive = boardHasLiveGame(k);
  for (int i = 0; i < k.b.n; i++) {   // list order: events arriving in the same poll queue in display priority
    const TeamBlock &b = k.b.blocks[i];
    if (!hasNews(b, mock)) continue;   // does not prime either
    const TeamEvent e = teamEvent(b);
    const EventDecision d = feedTeam(b, e, sharedGames(k.b, i).current, featuredMask, nowMs, mock, anyLive,
                                     oldNews);
    if (d != EventDecision::Ignored && log_) log_(b.team, e.type, e.id, d);
    if (strength(d) > strength(best)) best = d;
  }
  return best;
}

void EventQueue::skipAll(const KeptBoard &k, bool mock, uint32_t nowMs) {
  stop();
  if (!mock) {
    const TeamList l = k.b.list();
    keepOnly(l.t, l.n);
  }
  for (int i = 0; i < k.b.n; i++) {
    const TeamBlock &b = k.b.blocks[i];
    if (!hasNews(b, mock)) continue;
    const TeamEvent e = teamEvent(b);
    bool takenBack;
    if (!mock) noteRealBlock(known(b.team), b, e, nowMs, takenBack);   // safe mode counts as this team's priming
    if (hasEvent(e)) record(b.team, e.id, mock);
  }
}

void EventQueue::playDirect(AnimId id, uint32_t nowMs, uint16_t tailMs, Team t) {
  if (!animFor(id, t)) return;
  qLen_ = 0;
  next_ = AnimId::None;
  startAnim(id, t, true, nowMs, tailMs);
  direct_ = true;
  tellStart(t, "", false, true, false);
}

void EventQueue::stop() {
  anim_ = AnimId::None;
  next_ = AnimId::None;
  qLen_ = 0;
  lastEnd_ = EventEnd();
}

void EventQueue::clearMock() { mock_.clear(); }

// Dynamic tail only (the override when set, else the animation's own; 0 for tail-less animations).
uint32_t EventQueue::tailOnlyMs(const Anim &a) const {
  return (tailMs_ ? animTotalMs(a, tailMs_) : animTotalMs(a)) - animBakedMs(a);
}

// Bills scoring clips play their baked frames animRepeats() times, then the tail once.
uint32_t EventQueue::totalMs(const Anim &a) const {
  return animBakedMs(a) * (uint32_t)animRepeats(anim_) + tailOnlyMs(a);
}

// FIFO: the oldest waiting team starts now, with the current featured mask.
void EventQueue::startNext(uint64_t featuredMask, uint32_t nowMs) {
  if (qLen_ == 0) return;
  const Pending p = q_[0];
  dropQueued(p.team);
  startPending(p, featuredMask, nowMs);
}

void EventQueue::update(uint64_t featuredMask, uint32_t nowMs) {
  if (lastEnd_.valid && elapsedMs(nowMs, lastEnd_.endMs) > EVENT_END_KEEP_MS) lastEnd_ = EventEnd();
  if (!active()) {   // events only wait behind an animation, unless keepOnly stopped it
    startNext(featuredMask, nowMs);
    return;
  }
  const Anim *a = animFor(anim_, team_);
  const uint32_t total = totalMs(*a);
  if ((uint32_t)(nowMs - startMs_) < total) return;
  lastEnd_.valid = true;
  lastEnd_.team = team_;
  lastEnd_.anim = anim_;
  lastEnd_.featured = featured_;
  lastEnd_.endMs = startMs_ + total;
  anim_ = AnimId::None;
  if (next_ != AnimId::None) {   // TD-first: the PAT clip follows the touchdown before anything waiting
    const AnimId n = next_;
    next_ = AnimId::None;
    startAnim(n, team_, featured_, nowMs, nextTail_);
    return;
  }
  startNext(featuredMask, nowMs);
}

bool EventQueue::holdActive(uint32_t nowMs, Team &t) const {
  if (active() || !lastEnd_.valid || lastEnd_.featured || !holdsWhenUnfeatured(lastEnd_.anim)) return false;
  if ((uint32_t)(nowMs - lastEnd_.endMs) >= EVENT_HOLD_UNFEATURED_MS) return false;
  t = lastEnd_.team;
  return true;
}

AnimPos EventQueue::position(uint32_t nowMs) const {
  AnimPos p;
  const Anim *a = animFor(anim_, team_);
  if (!a) return p;
  const uint32_t el = (uint32_t)(nowMs - startMs_);
  if (el >= totalMs(*a)) return p;
  p.active = true;
  p.anim = anim_;
  p.team = team_;
  const uint32_t baked = animBakedMs(*a);
  const uint32_t passes = baked * (uint32_t)animRepeats(anim_);
  if (baked == 0 || el >= passes) {
    p.tail = true;   // past the baked passes: the dynamic tail
    return p;
  }
  const uint32_t pe = el % baked;   // position inside the current pass
  uint32_t t = 0;
  for (int i = 0; i < a->frameCount; i++) {
    t += a->frames[i].ms;
    if (pe < t) {
      p.frame = i;
      return p;
    }
  }
  p.tail = true;   // past the baked frames: the dynamic tail
  return p;
}
