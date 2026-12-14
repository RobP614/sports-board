#pragma once
// Multi-team event queue (SPEC 7.2, 8.4, 9 boot priming). Replaces the single-team EventPlayer. Portable: no
// Arduino headers, no NVS (the id store is injected), time is passed in, fixed arrays only (no heap).
//
// Rules:
//  - Every team's event (Bills TD/FG/SAFETY/TAKEAWAY/WIN, hockey GOAL/WIN) plays once: an id != the team's last
//    played id plays. The real id is persisted per team when its animation STARTS, so a reboot never replays it.
//  - Priming (8.4): the first valid real block of each team after boot (or the first time the block becomes valid)
//    records its event id and never plays (a hockey goal id stays in the feed all game).
//  - Source flip (7.2): a hockey block whose `src` changed since the last valid block records without playing.
//  - detail:false (8.4, 8.6): never plays; its ids are recorded.
//  - WIN replays (8.4, 8.5: `<id>-final-r1` / `-r2`, isWinReplayId): recorded without playing while any game on the
//    board is live (boardHasLiveGame), so a replay never interrupts a live game; with nothing live they play.
//  - Mocks (R7): play, dedupe on a per-team mock id, never persisted, never primed.
//  - Queue: FIFO, at most one waiting per team; a newer event for a team already waiting replaces it in place.
//  - Bills scoring clips (TD, FG, PAT, 2PT: animRepeats) play their baked frames twice, then the tail once.
//  - The featured mask is read when an event STARTS (tail lengths, R6 hold), not when it is queued.
//  - Bills PAT / 2PT (id = TD id + "-pat" / "-2pt"): when the board never played or recorded that TD (its id is not the
//    last id, e.g. ESPN logged the TD late and the relay only ever sent the PAT, or the TD was still waiting in the queue),
//    the touchdown animation plays first (its own 1.5 s tail), then the PAT clip, as one event. The PAT id is persisted.
#include <stddef.h>
#include <stdint.h>

#include "board_merge.h"
#include "config.h"
#include "event_player.h"

struct TeamEvent;   // one team's event fields (event_queue.cpp)

// Per-team persistence of the last played event id (firmware: NVS namespace "bb", keys "evid" Bills, "evid_s"
// Sabres, "evid_r" Amerks).
class TeamEventIdStore {
 public:
  virtual ~TeamEventIdStore() {}
  virtual void load(Team t, char *out, size_t n) = 0;   // "" if nothing stored
  virtual void save(Team t, const char *id) = 0;
};

// Recorded = the id was saved without playing (priming, source flip, detail:false, WIN replay while live, safe mode).
enum class EventDecision : uint8_t { Ignored, Started, Queued, Recorded };

// The last animation that finished on its own (not stop / skipAll). `featured` = its team was featured when it
// started. The director and the renderer use it for the unfeatured restart, R6's hold and the scorer window.
struct EventEnd {
  bool valid = false;
  Team team = Team::Bills;
  AnimId anim = AnimId::None;
  bool featured = false;
  uint32_t endMs = 0;
};

// Unfeatured Bills touchdown / PAT / 2PT tail (8.4: "tail 5 s").
constexpr uint16_t TD_TAIL_UNFEATURED_MS = 5000;

class EventQueue {
 public:
  typedef void (*LogFn)(Team t, const char *type, const char *id, EventDecision d);

  explicit EventQueue(TeamEventIdStore *store = nullptr) : store_(store) {}

  void begin();   // loads the three persisted ids (call once at boot); every team is unprimed again

  // Feeds all three teams' blocks. Bit 1 << (int)Team in `featuredMask` = that team is featured (read when an event
  // starts). `mock` = the board is a `m <name>` fixture (plays, never persisted, never primes). Returns the
  // strongest decision (Started > Queued > Recorded > Ignored); every non-Ignored team decision goes to the log.
  EventDecision onBoard(const KeptBoard &k, uint8_t featuredMask, uint32_t nowMs, bool mock);
  // Safe mode: records every team's event without playing (persisted for real data), stops and clears the queue.
  void skipAll(const KeptBoard &k, bool mock);
  // Serial `a <type>` / demo: start now, replacing anything playing; never persisted, no dedupe, drops the queue.
  // `tailMs` != 0 replaces the animation's dynamic tail duration; ignored for animations without one.
  void playDirect(AnimId id, uint32_t nowMs, uint16_t tailMs = 0);
  void stop();        // cancels the current animation and the queue (demo exit)
  void clearMock();   // leaving mock mode: forget the mock ids

  // Call every loop: ends a finished animation and starts the next waiting one with the current featured mask.
  void update(uint8_t featuredMask, uint32_t nowMs);
  bool active() const { return anim_ != AnimId::None; }
  AnimPos position(uint32_t nowMs) const;
  Team currentTeam() const { return team_; }
  AnimId currentAnim() const { return anim_; }
  AnimId chainedAnim() const { return next_; }   // the PAT clip waiting behind a TD-first touchdown (None otherwise)

  const EventEnd &lastEnd() const { return lastEnd_; }
  const char *lastPlayedId(Team t) const { return lastId_[(int)t]; }
  const char *queuedId(Team t) const;   // "" when nothing waits for that team
  int queuedCount() const { return qLen_; }
  // R6: true for EVENT_HOLD_UNFEATURED_MS after an unfeatured FG / SAFETY / TAKEAWAY ended (nothing playing).
  bool holdActive(uint32_t nowMs, Team &t) const;

  void setLog(LogFn fn) { log_ = fn; }

 private:
  struct Pending {
    Team team;
    AnimId anim;
    bool mock;
    bool tdFirst;   // PAT / 2PT whose TD was never seen: play the touchdown first
    char id[EVENT_ID_LEN];
  };

  EventDecision feedTeam(Team t, const TeamEvent &e, uint8_t featuredMask, uint32_t nowMs, bool mock, bool anyLive);
  bool noteRealBlock(int i, const char *src);
  void record(Team t, const char *id, bool mock);
  void dropQueued(Team t);
  void startPending(const Pending &p, uint8_t featuredMask, uint32_t nowMs);
  void startAnim(AnimId id, Team t, bool featured, uint32_t nowMs, uint16_t tailMs);
  uint32_t tailOnlyMs(const Anim &a) const;
  uint32_t totalMs(const Anim &a) const;

  TeamEventIdStore *store_;
  LogFn log_ = nullptr;
  char lastId_[3][EVENT_ID_LEN] = {"", "", ""};   // last REAL id played or recorded (mirrors the store)
  char mockId_[3][EVENT_ID_LEN] = {"", "", ""};   // last mock id (memory only)
  char lastSrc_[3][6] = {"", "", ""};             // src of the last valid real block (hockey)
  bool primed_[3] = {false, false, false};

  Pending q_[3];   // FIFO, at most one per team
  int qLen_ = 0;

  AnimId anim_ = AnimId::None;
  Team team_ = Team::Bills;
  bool featured_ = false;
  uint32_t startMs_ = 0;
  uint16_t tailMs_ = 0;   // dynamic tail override for the current animation (0 = Anim::tailMs)
  AnimId next_ = AnimId::None;   // TD-first: the PAT clip that starts when the touchdown ends
  uint16_t nextTail_ = 0;
  EventEnd lastEnd_;
};
