#include "event_queue.h"

#include <string.h>

#include "final_hold.h"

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

// One team's event fields from the board (Bills or hockey).
struct TeamEvent {
  bool valid;
  const char *id;
  const char *type;
  const char *src;   // nullptr for Bills (no src)
  AnimId anim;
  bool noPlay;       // hockey detail:false
};

static TeamEvent teamEvent(const KeptBoard &k, Team t) {
  if (t == Team::Bills) {
    const BillsState &s = k.b.bills;
    return {s.valid, s.eventId, s.eventType, nullptr, animForEvent(s.eventType, s.eventKind), false};
  }
  const HockeyState &h = hockeyOf(k.b, t);
  return {h.valid, h.eventId, h.eventType, h.src, animForHockey(t, h.eventType), !h.detail};
}

static bool hasEvent(const TeamEvent &e) { return e.id[0] && e.type[0] && e.anim != AnimId::None; }

// A valid real block of team `i` was seen: true when it may only record (8.4 priming, 7.2 source flip). A missing src
// ("") neither counts as a flip nor replaces the remembered source.
bool EventQueue::noteRealBlock(int i, const char *src) {
  bool recordOnly = !primed_[i];
  primed_[i] = true;
  if (src && src[0]) {
    if (lastSrc_[i][0] && !eq(src, lastSrc_[i])) recordOnly = true;
    copyId(lastSrc_[i], sizeof lastSrc_[i], src);
  }
  return recordOnly;
}

void EventQueue::begin() {
  for (int i = 0; i < 3; i++) {
    lastId_[i][0] = 0;
    if (store_) store_->load((Team)i, lastId_[i], sizeof lastId_[i]);
    lastId_[i][sizeof lastId_[i] - 1] = 0;
    primed_[i] = false;
    lastSrc_[i][0] = 0;
  }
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
  const int i = (int)t;
  dropQueued(t);
  if (mock) {
    copyId(mockId_[i], sizeof mockId_[i], id);
  } else if (!eq(id, lastId_[i])) {
    copyId(lastId_[i], sizeof lastId_[i], id);
    if (store_) store_->save(t, lastId_[i]);
  }
}

void EventQueue::startAnim(AnimId id, Team t, bool featured, uint32_t nowMs, uint16_t tailMs) {
  anim_ = id;
  team_ = t;
  featured_ = featured;
  startMs_ = nowMs;
  tailMs_ = tailMs;
}

// Starts a waiting / new event. The tail is decided here, from the featured mask at start time (8.4).
void EventQueue::startPending(const Pending &p, uint8_t featuredMask, uint32_t nowMs) {
  const int i = (int)p.team;
  if (p.mock) {
    copyId(mockId_[i], sizeof mockId_[i], p.id);
  } else {
    copyId(lastId_[i], sizeof lastId_[i], p.id);
    if (store_) store_->save(p.team, lastId_[i]);   // persisted when the animation starts
  }
  const bool featured = (featuredMask >> i) & 1;
  uint16_t tail = 0;   // 0 = the animation's own tail (WIN always; FG / SAFETY / TAKEAWAY have none)
  const Anim *a = animFor(p.anim);
  if (a && a->tail == AnimTail::HockeyGoal) tail = featured ? HK_GOAL_TAIL_MS : HK_GOAL_TAIL_UNFEATURED_MS;
  else if ((p.anim == AnimId::Touchdown || isPatAnim(p.anim)) && !featured) tail = TD_TAIL_UNFEATURED_MS;
  if (p.tdFirst) {   // the TD was never seen: touchdown (own tail), then the PAT clip with the tail decided here
    next_ = p.anim;
    nextTail_ = tail;
    startAnim(AnimId::Touchdown, p.team, featured, nowMs, 0);
    return;
  }
  startAnim(p.anim, p.team, featured, nowMs, tail);
}

EventDecision EventQueue::feedTeam(Team t, const TeamEvent &e, uint8_t featuredMask, uint32_t nowMs, bool mock,
                                   bool anyLive) {
  const int i = (int)t;
  if (!e.valid) return EventDecision::Ignored;   // missing / bad block: does not prime either
  bool recordOnly = e.noPlay;
  if (anyLive && isWinReplayId(e.id)) recordOnly = true;   // 8.4: a WIN replay never interrupts a live game
  if (!mock && noteRealBlock(i, e.src)) recordOnly = true;   // R7: mocks never prime, never touch src tracking
  if (!hasEvent(e)) return EventDecision::Ignored;
  const char *id = e.id;
  const char *last = mock ? mockId_[i] : lastId_[i];
  if (eq(id, last)) return EventDecision::Ignored;
  bool tdFirst = false;
  char td[EVENT_ID_LEN];
  if (t == Team::Bills && isPatAnim(e.anim) && patTdId(id, td, sizeof td)) tdFirst = !eq(td, last);
  if (recordOnly) {
    record(t, id, mock);
    return EventDecision::Recorded;
  }
  // Already waiting with this id: nothing. A newer id for a waiting team replaces it in place.
  for (int j = 0; j < qLen_; j++) {
    if (q_[j].team != t) continue;
    if (eq(q_[j].id, id) && q_[j].mock == mock) return EventDecision::Ignored;
    q_[j].anim = e.anim;
    q_[j].mock = mock;
    q_[j].tdFirst = tdFirst;   // a waiting TD replaced by its own PAT: still played first
    copyId(q_[j].id, sizeof q_[j].id, id);
    return EventDecision::Queued;
  }
  Pending p;
  p.team = t;
  p.anim = e.anim;
  p.mock = mock;
  p.tdFirst = tdFirst;
  copyId(p.id, sizeof p.id, id);
  if (active() || qLen_ > 0) {
    if (qLen_ < 3) q_[qLen_++] = p;   // at most one per team, so 3 slots always suffice
    return EventDecision::Queued;
  }
  startPending(p, featuredMask, nowMs);
  return EventDecision::Started;
}

EventDecision EventQueue::onBoard(const KeptBoard &k, uint8_t featuredMask, uint32_t nowMs, bool mock) {
  update(featuredMask, nowMs);
  EventDecision best = EventDecision::Ignored;
  const bool anyLive = boardHasLiveGame(k);
  bool seen[3] = {false, false, false};
  for (int n = 0; n < 3; n++) {   // relay order: events arriving in the same poll queue in display priority
    const Team t = k.b.order[n];
    const int i = (int)t;
    if (i < 0 || i > 2 || seen[i]) continue;
    seen[i] = true;
    const TeamEvent e = teamEvent(k, t);
    const EventDecision d = feedTeam(t, e, featuredMask, nowMs, mock, anyLive);
    if (d != EventDecision::Ignored && log_) log_(t, e.type, e.id, d);
    if (strength(d) > strength(best)) best = d;
  }
  return best;
}

void EventQueue::skipAll(const KeptBoard &k, bool mock) {
  stop();
  for (int i = 0; i < 3; i++) {
    const Team t = (Team)i;
    const TeamEvent e = teamEvent(k, t);
    if (!e.valid) continue;
    if (!mock) noteRealBlock(i, e.src);   // the block was seen: safe mode counts as this team's priming
    if (hasEvent(e)) record(t, e.id, mock);
  }
}

void EventQueue::playDirect(AnimId id, uint32_t nowMs, uint16_t tailMs) {
  if (!animFor(id)) return;
  qLen_ = 0;
  next_ = AnimId::None;
  startAnim(id, teamForAnim(id), true, nowMs, tailMs);
}

void EventQueue::stop() {
  anim_ = AnimId::None;
  next_ = AnimId::None;
  qLen_ = 0;
  lastEnd_ = EventEnd();
}

void EventQueue::clearMock() {
  for (int i = 0; i < 3; i++) mockId_[i][0] = 0;
}

// Dynamic tail only (the override when set, else the animation's own; 0 for tail-less animations).
uint32_t EventQueue::tailOnlyMs(const Anim &a) const {
  return (tailMs_ ? animTotalMs(a, tailMs_) : animTotalMs(a)) - animBakedMs(a);
}

// Bills scoring clips play their baked frames animRepeats() times, then the tail once.
uint32_t EventQueue::totalMs(const Anim &a) const {
  return animBakedMs(a) * (uint32_t)animRepeats(anim_) + tailOnlyMs(a);
}

void EventQueue::update(uint8_t featuredMask, uint32_t nowMs) {
  if (!active()) return;
  const Anim *a = animFor(anim_);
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
  if (qLen_ > 0) {   // FIFO: the oldest waiting team starts now, with the current featured mask
    const Pending p = q_[0];
    for (int j = 1; j < qLen_; j++) q_[j - 1] = q_[j];
    qLen_--;
    startPending(p, featuredMask, nowMs);
  }
}

bool EventQueue::holdActive(uint32_t nowMs, Team &t) const {
  if (active() || !lastEnd_.valid || lastEnd_.featured || !holdsWhenUnfeatured(lastEnd_.anim)) return false;
  if ((uint32_t)(nowMs - lastEnd_.endMs) >= EVENT_HOLD_UNFEATURED_MS) return false;
  t = lastEnd_.team;
  return true;
}

AnimPos EventQueue::position(uint32_t nowMs) const {
  AnimPos p;
  const Anim *a = animFor(anim_);
  if (!a) return p;
  const uint32_t el = (uint32_t)(nowMs - startMs_);
  if (el >= totalMs(*a)) return p;
  p.active = true;
  p.anim = anim_;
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
