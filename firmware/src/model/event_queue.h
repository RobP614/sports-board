#pragma once
// Multi-team event queue (SPEC 7.2, 8.4, 9 boot priming). Replaces the single-team EventPlayer. Portable: no
// Arduino headers, no NVS (the id store is injected), time is passed in, fixed arrays only (no heap).
//
// Rules:
//  - Every team's event (Bills TD/FG/SAFETY/TAKEAWAY/WIN, hockey GOAL/WIN) plays once: an id that is not among the team's
//    last EVENT_MEMORY played or recorded ids plays. The memory is in RAM; the newest id is persisted per team when its
//    animation STARTS, so a reboot never replays it.
//  - Priming (8.4): the first valid real block of each team after boot (or after the team was added to the list) records
//    its event id and never plays (a hockey goal id stays in the feed all game).
//  - A stale block (the relay could not build one, or sent an old copy) says nothing about now: no priming, no event, and
//    TakenBack does not see it. The merge keeps one only until the team's first real block.
//  - Goals taken back (7.2, TakenBack below): the feed falls back to the previous goal, which must not be celebrated. One
//    that was still waiting leaves the queue and plays if it comes back (an out-of-date reply looks the same).
//  - Two picked teams in one game (same_game.h): the lower one in the list records its events without playing.
//  - The board's list is the queue's list: a team that is no longer on a real board is forgotten, its waiting event dropped
//    and its running animation stopped (keepOnly). Reordering changes nothing here.
//  - Source flip (7.2): a hockey block whose `src` changed since the last valid block records without playing.
//  - detail:false (8.4, 8.6): never plays; its ids are recorded.
//  - WIN replays (8.4, 8.5: `<id>-final-r1` / `-r2`, isWinReplayId): recorded without playing while any game on the
//    board is live (boardHasLiveGame), so a replay never interrupts a live game; with nothing live they play.
//  - Mocks (R7): play, dedupe on a per-team mock id, never persisted, never primed.
//  - Queue: FIFO, at most one waiting per team; a newer event for a team already waiting replaces it in place.
//  - Bills scoring clips (TD, FG, PAT, 2PT: animRepeats) play their baked frames twice, then the tail once.
//  - The featured mask is read when an event STARTS (tail lengths, R6 hold), not when it is queued.
//  - Bills PAT / 2PT (id = TD id + "-pat" / "-2pt"): when the board never played or recorded that TD (its id is not
//    remembered, e.g. ESPN logged the TD late and the relay only ever sent the PAT, or the TD was still waiting in the queue),
//    the touchdown animation plays first (its own 1.5 s tail), then the PAT clip, as one event. The PAT id is persisted.
#include <stddef.h>
#include <stdint.h>

#include "board_merge.h"
#include "config.h"
#include "due.h"
#include "event_player.h"
#include "team_map.h"

struct TeamEvent;   // one team's event fields (event_queue.cpp)

// Per-team persistence of the last played event id (firmware: NVS).
class TeamEventIdStore {
 public:
  virtual ~TeamEventIdStore() {}
  virtual void load(Team t, char *out, size_t n) = 0;   // "" if nothing stored
  virtual void save(Team t, const char *id) = 0;
};

// Recorded = the id was saved without playing (priming, source flip, detail:false, WIN replay while live, a goal that
// surfaced because a later one was taken back, the lower of two teams in one game, safe mode).
enum class EventDecision : uint8_t { Ignored, Started, Queued, Recorded };

// The last animation that finished on its own (not stop / skipAll). `featured` = its team was featured when it
// started. The director and the renderer use it for the unfeatured restart, R6's hold and the scorer window.
struct EventEnd {
  bool valid = false;
  Team team = Team::None;
  AnimId anim = AnimId::None;
  bool featured = false;
  uint32_t endMs = 0;
};

// Unfeatured Bills touchdown / PAT / 2PT tail (8.4: "tail 5 s").
constexpr uint16_t TD_TAIL_UNFEATURED_MS = 5000;

// lastEnd() is forgotten after this: nothing uses it for longer, and its time would come round again after 49 days.
constexpr uint32_t EVENT_END_KEEP_MS = 10UL * 60 * 1000;

constexpr int EVENT_MEMORY = 8;   // ids remembered per team
// An ESPN id (`<game>-g<our score>`) above a score that fell: back within this it was an out-of-date reply, later a new goal.
constexpr uint32_t SCORE_ID_LOST_MS = 60000;
// After a change of source with a lower score, how long the new source may be behind the old one.
constexpr uint32_t SOURCE_LAG_MS = 120000;

// An event's animation starts (EventQueue::setOnStart). A PAT / 2PT with its touchdown first is one event, with the
// touchdown as `anim`.
struct EventStart {
  Team team = Team::None;
  AnimId anim = AnimId::None;
  const char *id = "";     // valid during the call; "" for a direct one
  bool mock = false;
  bool direct = false;     // playDirect: serial `a <type>` or the demo
  bool oldNews = false;    // it came with a board given as old news (onBoard), however long it waited since
};

// Decides, block by block, whether a hockey goal with a new id is really new. The score and the goal id do not always
// change together: the AHL's come from two documents (clock and summary), and the NHL's one document has shown the score a
// minute before the goal (2026-12-29). So the rules hold when either lags the other. Ids have no order: never compare them.
//
//   A goal is taken back: our score falls and the feed returns to the goal before it. That id is normally remembered
//   (EVENT_MEMORY) and ignored. If it is not (the board restarted during the game), the score gives it away: a new id that
//   comes with a lower score than the id before it did, and with no rise since the last block, is not a goal.
//
//   ESPN (the fallback) has no goal ids: the relay makes `<game>-g<our score>`. After a goal is taken back the next real
//   goal has the SAME id as the lost one. So when our score falls, the remembered `-g<n>` ids above it are lost: forgotten
//   SCORE_ID_LOST_MS later. One that is back sooner was only missing from an out-of-date reply and stays known. (A real
//   goal within that minute after a lost one is not celebrated.)
//
//   The source changes and our score falls with it: more likely the new source is behind than a goal was taken back at that
//   very moment. For SOURCE_LAG_MS a goal that only brings the score back to where it was is not celebrated again.
//
//   A goal that still waits in the queue when our score falls below it is not forgotten: see Known::owes.
//
// With one source, a goal the queue does not know is held back only if our score did not rise since the last block and is
// lower than it was with the goal before: a real one is lost only when goals are taken back and scored within one poll.
// Where the rules cannot tell, a real goal is not lost rather than an old one not repeated (SPEC 8.4 lists the cases).
struct TakenBack {
  bool inGame = false;       // the rest is about a game in progress
  char src[6] = "";
  char gid[24] = "";
  char opp[6] = "";
  int64_t start = 0;
  int score = 0;             // ours, at the last block
  char id[EVENT_ID_LEN] = "";   // the event of the last block ("" = none) ...
  int idScore = 0;           // ... and our score when it first came
  bool idBack = false;       // it is an earlier goal that came back (or none is left): a later one was taken back
  int lagScore = 0;          // our score before a source change that lowered it (0 = no such change pending)
  uint32_t lagSinceMs = 0;

  // Notes one valid block. Returns true when its event, if it is a goal the queue does not know, must not play.
  // `known` = the queue remembers the event. `sameGame` = the game of the last block goes on; `dropped` = and our score
  // fell in it.
  bool step(const TeamBlock &b, bool known, uint32_t nowMs, bool &sameGame, bool &dropped);
};

class EventQueue {
 public:
  typedef void (*LogFn)(Team t, const char *type, const char *id, EventDecision d);
  typedef void (*StartFn)(const EventStart &e);

  explicit EventQueue(TeamEventIdStore *store = nullptr) : store_(store) {}

  // Call once at boot: forgets everything (every team is unprimed again) and loads the persisted ids of `list`. A team
  // that is added later loads its id when it first appears on the board.
  void begin(const TeamList &list);
  // Forgets the teams that are not in the list: their memory, waiting event and running animation (the next waiting one
  // starts at the next update). onBoard and skipAll do this with the teams of every real board. An animation started by
  // playDirect belongs to no picked team: it goes on.
  void keepOnly(const Team *list, int n);

  // Feeds every team's block. teamBit(team) in `featuredMask` = that team is featured (read when an event starts). `mock` = the board is a `m <name>` fixture (plays, never persisted, never primes). Returns the
  // strongest decision (Started > Queued > Recorded > Ignored); every non-Ignored team decision goes to the log.
  // `oldNews` only marks the events that come with this board (EventStart); it decides nothing here.
  EventDecision onBoard(const KeptBoard &k, uint64_t featuredMask, uint32_t nowMs, bool mock, bool oldNews = false);
  // Safe mode: records every team's event without playing (persisted for real data), stops and clears the queue.
  void skipAll(const KeptBoard &k, bool mock, uint32_t nowMs = 0);
  // Serial `a <type>` / demo: start now, replacing anything playing; never persisted, no dedupe, drops the queue.
  // `tailMs` != 0 replaces the animation's dynamic tail duration; ignored for animations without one. `t` = whose
  // animation it is (HockeyGoal / HockeyWin need a hockey team).
  void playDirect(AnimId id, uint32_t nowMs, uint16_t tailMs = 0, Team t = Team::Bills);
  void stop();        // cancels the current animation and the queue (demo exit)
  void clearMock();   // leaving mock mode: forget the mock ids

  // Call every loop: ends a finished animation and starts the next waiting one with the current featured mask.
  void update(uint64_t featuredMask, uint32_t nowMs);
  bool active() const { return anim_ != AnimId::None; }
  AnimPos position(uint32_t nowMs) const;
  Team currentTeam() const { return team_; }
  AnimId currentAnim() const { return anim_; }
  AnimId chainedAnim() const { return next_; }   // the PAT clip waiting behind a TD-first touchdown (None otherwise)

  const EventEnd &lastEnd() const { return lastEnd_; }
  const char *lastPlayedId(Team t) const;   // the last real id played or recorded, "" = none
  const char *queuedId(Team t) const;   // "" when nothing waits for that team
  int queuedCount() const { return qLen_; }
  // R6: true for EVENT_HOLD_UNFEATURED_MS after an unfeatured FG / SAFETY / TAKEAWAY ended (nothing playing).
  bool holdActive(uint32_t nowMs, Team &t) const;

  void setLog(LogFn fn) { log_ = fn; }
  void setOnStart(StartFn fn) { onStart_ = fn; }   // called inside onBoard / update / playDirect: must not call the queue

 private:
  struct Pending {
    Team team;
    AnimId anim;
    bool mock;
    bool tdFirst;   // PAT / 2PT whose TD was never seen: play the touchdown first
    bool oldNews;
    int score;      // hockey: our score when the event came
    char id[EVENT_ID_LEN];
  };
  // What the queue knows of one team from real data.
  struct Known {
    char lastId[EVENT_ID_LEN] = "";                 // last id played or recorded (mirrors the store)
    struct Id {
      char id[EVENT_ID_LEN] = "";
      bool lost = false;                            // our score fell below this ESPN id at lostMs
      uint32_t lostMs = 0;
    };
    Id ids[EVENT_MEMORY];                           // the last EVENT_MEMORY of them, oldest overwritten first
    uint8_t nextSlot = 0;
    bool primed = false;
    char src[6] = "";                               // src of the last valid block (hockey)
    TakenBack takenBack;
    // A goal that left the queue uncelebrated because our score fell below it: taken back, or an out-of-date reply.
    // It is still owed (owes()) until another goal of the team plays or the game is over.
    char owedId[EVENT_ID_LEN] = "";
    int owedScore = 0;                              // our score with it
    uint32_t owedMs = 0;                            // when it left the queue

    bool has(const char *id) const;
    void remember(const char *id);
    void loseScoreIdsAbove(int score, uint32_t nowMs);   // `<game>-g<n>` with n > score
    // `id` is in the feed with our score at `score`: not lost after all. The others are forgotten when their time is up.
    void settleLost(const char *id, int score, uint32_t nowMs);
    // The goal in the feed is the owed one, or stands for it: our score is back (after a change of source under another id,
    // or a new goal), or the owed id is still the newest a minute after the fall (an earlier goal was taken back, not this one).
    bool owes(const TeamEvent &e, uint32_t nowMs) const;
  };
  struct MockId {
    char id[EVENT_ID_LEN] = "";
  };

  EventDecision feedTeam(const TeamBlock &b, const TeamEvent &e, bool shared, uint64_t featuredMask, uint32_t nowMs,
                         bool mock, bool anyLive, bool oldNews);
  Known &known(Team t);   // adds the team, with its persisted id
  bool noteRealBlock(Known &k, const TeamBlock &b, const TeamEvent &e, uint32_t nowMs, bool &takenBack);
  bool handled(Team t, const char *id, bool mock) const;
  void record(Team t, const char *id, bool mock);
  void dropQueued(Team t);
  void oweWaiting(Known &k, Team t, int score, uint32_t nowMs);   // the team's waiting goal, if it is above `score`
  void startNext(uint64_t featuredMask, uint32_t nowMs);
  void startPending(const Pending &p, uint64_t featuredMask, uint32_t nowMs);
  void tellStart(Team t, const char *id, bool mock, bool direct, bool oldNews);
  void startAnim(AnimId id, Team t, bool featured, uint32_t nowMs, uint16_t tailMs);
  uint32_t tailOnlyMs(const Anim &a) const;
  uint32_t totalMs(const Anim &a) const;

  TeamEventIdStore *store_;
  LogFn log_ = nullptr;
  StartFn onStart_ = nullptr;
  TeamMap<Known> known_;
  TeamMap<MockId> mock_;   // last mock id per team (memory only)

  Pending q_[MAX_TEAMS];   // FIFO, at most one per team
  int qLen_ = 0;

  AnimId anim_ = AnimId::None;
  Team team_ = Team::None;
  bool featured_ = false;
  bool direct_ = false;   // started by playDirect
  uint32_t startMs_ = 0;
  uint16_t tailMs_ = 0;   // dynamic tail override for the current animation (0 = Anim::tailMs)
  AnimId next_ = AnimId::None;   // TD-first: the PAT clip that starts when the touchdown ends
  uint16_t nextTail_ = 0;
  EventEnd lastEnd_;
};
