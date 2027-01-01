#pragma once
// Card renderer (SPEC 5.2-5.5, 8.3): draws the Card the director picked using only the existing screen functions.
// Portable C++: no Arduino headers, time injected, no heap. System screens (portal, safe mode, offline, splash)
// are not cards: the main loop draws those itself.
#include <stdint.h>

#include "../model/ahl_pp.h"
#include "../model/alerts.h"
#include "../gen/icons_gen.h"
#include "../model/director.h"
#include "../model/event_queue.h"
#include "../model/local_wx.h"
#include "../model/phase.h"
#include "../model/sky.h"
#include "frame.h"

// Two short-lived hockey status-line facts, tracked per team from the kept data and the last finished animation.
//  - oppGoal: the opponent's score rose in the same game (same oppAbbr, still "in", not a shootout) since the
//    previous update. Shows for HK_OPP_GOAL_MS. The first observation of a game never counts.
//  - scorer: for HK_SCORER_WINDOW_MS after a GOAL animation of that team ended (EventEnd).
// Bills has neither (always false).
// It also carries the AHL team's inferred power play (AhlPpTracker on its kept block, SPEC 5.2; the catalog has one AHL
// team); the live card shows it through the same PP/PK alternate as an NHL team's, with no time. None for every other team.
class AltTracker {
 public:
  // Call every loop after the merge and the event queue update. Follows the board's teams: a team that is no longer on it
  // is forgotten.
  void update(const KeptBoard &k, const EventEnd &e, uint32_t nowMs);
  bool oppGoal(Team t, uint32_t nowMs) const;
  bool scorer(Team t, uint32_t nowMs) const;
  PpSide inferredPp(Team t) const { return isLeague(t, League::Ahl) ? ahlPp_.side() : PpSide::None; }
  void keepOnly(const Team *list, int n) { t_.keepOnly(list, n); }

 private:
  struct Track {
    bool seen = false;       // an "in" block was observed (prevAbbr / prevOpp are valid)
    char prevAbbr[6] = "";
    int prevOpp = 0;
    bool goalOn = false;     // an opponent goal is being shown
    uint32_t goalStartMs = 0;
    bool scorerOn = false;
    uint32_t scorerEndMs = 0;   // endMs of the GOAL animation that opened the window
  };
  TeamMap<Track> t_;
  AhlPpTracker ahlPp_;
};

// When the card on screen began its slot: the hockey intermission cycle (SPEC 5.2) is measured from it, so it opens at
// END every time the card comes on screen and never mid-table. A slot is a continuous run of the same card (kind and
// team) with the same break flag: a held card that the director restarts every second (LIVE_HOLD_MS) keeps its slot;
// a different card, an animation or system screen in between (update with a None card), the team going into or out
// of its break, or another `slot` (the alert cards pass the Director's card start, so that one new-alert card right
// after another begins again) starts a new one. A clock that went backwards (the evening's synthetic ms) also starts a new one.
class SlotClock {
 public:
  // Call every loop with the card drawn this loop (None when no card is drawn) and that team's TeamView::brk.
  void update(const Card &c, bool brk, uint32_t nowMs, uint32_t slot = 0);
  uint32_t startMs() const { return start_; }

 private:
  Card cur_;
  bool brk_ = false;
  bool have_ = false;
  uint32_t start_ = 0, slot_ = 0;
};

// The event of a weather alert in up to three rows of at most 58 px (between the side rails): words that are wider are
// shortened (THUNDERSTORM -> T-STORM), and of a longer name the first two rows and the last, which has WARNING, WATCH or
// ADVISORY, stay. Returns the number of rows.
constexpr int ALERT_ROW_W = 58;
int alertRows(const char *event, char rows[3][32]);
// The second page: "UNTIL" and the time and day it ends ("FROM" and when it starts, while that is ahead), or
// UNTIL FURTHER NOTICE. The day is TODAY, a weekday, or a date ("1/15") when more than 6 days away.
void alertWhen(const Alert &a, int64_t now, char rows[3][16]);

// The pictogram for a WMO weather code.
WxIcon wmoKind(int code, bool day);

// Draws card `c`. `now` = epoch seconds (0 = unknown), `ms` = global millis. The status-line and final-line alternations
// use `ms`, so a held card that restarts every second keeps alternating; the intermission cycle, the post-game hold's
// final / GAME table alternation and the bottom line of the Bills Today / Next cards run from `slotStartMs`
// (SlotClock::startMs(); 0 = measure from ms 0), and so do the two pages of the weather cards, which draw `wx`, and of
// the sun and moon card, which draws `sky` (nullptr or nothing in it: a blank frame), and the pages of the two alert
// cards, which draw what `alerts` lists (`now` = 0: blank).
void renderCard(Frame &f, const Card &c, const KeptBoard &k, const PhaseTracker &p, const AltTracker &alt, int64_t now,
                uint32_t ms, uint32_t slotStartMs = 0, const LocalWx *wx = nullptr, const SkyView *sky = nullptr,
                const AlertShow *alerts = nullptr);
