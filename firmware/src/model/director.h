#pragma once
// Director (SPEC 8.2, 8.3): which card is on screen. Portable: time injected, fixed arrays, no heap.
// Task 5.3 = cards, the idle playlist and card boundaries; Task 5.4 = the live playlist (8.3, 8.5 finals while live).
#include <stdint.h>

#include "phase.h"

// The longest playlist: one card per team, the alerts, the two weather cards, sun and moon, and the clock.
constexpr int MAX_CARDS = MAX_TEAMS + 5;

enum class CardKind : uint8_t { None, Live, Peek, Final, Today, AtGame, Next, Clock, Weather, Forecast, Sky, Alert, AlertNew };

// Idle cards that are not a team's: what there is to show now (fresh weather or a place for the sun and moon, and not a
// mock).
struct IdleExtras {
  bool weather = false;    // the weather now
  bool forecast = false;   // the next days
  bool sky = false;        // sun and moon
  uint8_t alerts = 0;      // weather alerts that are on (the Alert card, in turn)
  uint8_t alertsNew = 0;   // of them not yet shown, and only while the screen is free for them (the AlertNew card)
  bool alertOver = false;  // the alert card on screen has nothing left that it lists
};

// Two cards are the same card when kind and team are equal (dwell does not count).
struct Card {
  CardKind kind = CardKind::None;
  Team team = Team::None;   // Clock with Team::None: the card of a board without teams
  uint32_t dwellMs = 0;
};
inline bool sameCard(const Card &a, const Card &b) { return a.kind == b.kind && a.team == b.team; }

// Idle playlist, SPEC 8.2, into out[]; returns the count (always >= 1).
// Normal order: Finals (phase Final only) newest postSince first, IDLE_FINAL_MS; Today soonest first, IDLE_TODAY_MS;
// AtGame, IDLE_ATGAME_MS; Next soonest first, IDLE_NEXT_MS; Alert, Weather, Forecast and Sky as `x` says (Team::None),
// IDLE_ALERT_MS for each alert, IDLE_WEATHER_MS and IDLE_SKY_MS; the Clock card (team = clockTeam), IDLE_CLOCK_MS, or
// CLOCK_ONLY_MS when it is the only card. Ties keep the list order (p.teams()). Live teams get no idle card. No teams at
// all: the clock card with Team::None.
// Special cases, checked in this order:
//   0. A new alert (x.alertsNew) with nothing live: the AlertNew card alone, IDLE_ALERT_MS for each new one and at least
//      ALERT_NEW_MIN_MS.
//   1. A held final (8.5) with nothing live: that Final card alone, dwell = its holdLeftMs (newest postSince if several;
//      when it ends the next held one, if any, holds for what it has left).
//   2. Pre-game focus: any Today team whose start is ahead by at most PREGAME_FOCUS_S (needs a clock): only those
//      teams' Today cards, soonest first, IDLE_TODAY_MS each, and the Alert card after them.
int buildIdlePlaylist(const PhaseTracker &p, int64_t now, Team clockTeam, Card out[MAX_CARDS], IdleExtras x = {});

// Live playlist, SPEC 8.3 / 8.5 / 8.6, into out[]; returns the count, 0 when no team is LIVE.
// `order` = the picked teams in display priority.
//   F (featured, written to `featured`): the first team in `order` that is LIVE and in play (not brk, not stale);
//   if none is in play, the first LIVE team in `order`. Stale counts as a break (8.1).
//   Participants: LIVE teams, then teams whose final is in its peek window (view.peek, FINAL_PEEK_S after the end) -
//   always after the live ones. ATGAME teams never
//   take a slot (8.6, R5).
//   1 participant, F in play:  [Live F LIVE_HOLD_MS] (the list repeats, so F holds the screen).
//   1 participant, F in break: [Live F LIVE_BREAK_F_MS, other LIVE_BREAK_OTHER_MS]; "other" = othersCursor-th
//                              (modulo, written back in range) of the other teams' Final (newest first), Today and
//                              Next (soonest first) cards. No clock, no AtGame. No other card: F holds as in play.
//   2 participants:            [Live F LIVE2_F_MS, Peek LIVE2_PEEK_MS or peek-window Final LIVE2_PEEK_MS].
//   3 participants:            [Live F LIVE3_F_MS, second LIVE3_SECOND_MS, third LIVE3_THIRD_MS], second and third in
//                              `order` with Final cards last; a peek-window Final card is always LIVE2_PEEK_MS (8 s).
//   4 to 6 participants:       [Live F LIVE4_F_MS, every other one LIVE4_OTHER_MS], in the same order.
// The Director advances othersCursor once per cycle (at the wrap of a break list). nowMs is unused (the peek
// window comes from the tracker); kept for the interface.
int buildLivePlaylist(const PhaseTracker &p, const TeamList &order, uint32_t nowMs, int &othersCursor, Team &featured,
                      Card out[MAX_CARDS]);

// Does the card still fit its team's phase? Live/Peek need Live, Final needs Final, Today needs Today, AtGame needs
// AtGame, Next needs Next, Clock needs its team in the list (Team::None: an empty list), None never. Weather, Forecast
// and Sky need `x` to offer them and no team to be LIVE: a game going live takes them off the screen at once. So do the
// two alert cards, which also go when nothing they list is left (x.alertOver).
bool cardFits(const Card &c, const PhaseTracker &p, IdleExtras x = {});

class Director {
 public:
  // Call every loop after p.update(..., nowMs) (the held-final dwell comes from the tracker's latest update).
  // Boundary algorithm (deterministic):
  //   1. The current card ends when nowMs - cardStartMs >= dwellMs, or at once when it no longer fits (cardFits), or
  //      when a new alert is waiting and nothing is live (9), or, for a held final, at once when a team goes LIVE or
  //      its hold window closed (8.5: live wins; the hold resumes for what is left at the first boundary with nothing
  //      live).
  //   2. At a boundary the playlist is rebuilt for the mode: live if p.anyLive(), idle otherwise.
  //   3. The next card is the one after the card just shown in the new list; index 0 if not found or on wrap.
  //   4. Idle mode: wrapping to index 0 advances clockTeam to the next team in the list; when the clock card
  //      is the only card, every new clock card advances it.
  //   5. restartAtFeatured(): the next tick is a boundary starting at index 0.
  //   6. The mode changes only at a boundary (so at once if the current card no longer fits).
  //   7. After a held-final card (SPEC 8.2 #1 / 8.8 9:50 PM) the rebuilt list starts at index 0, so the held final
  //      gets its normal 10 s Final card; this is not a cycle wrap (clockTeam does not advance).
  //   8. Live mode: F comes from buildLivePlaylist and changes only at a boundary; clockTeam never advances. After a
  //      live hold card (LIVE_HOLD_MS) the rebuilt list starts at index 0 (not a wrap). In a break list
  //      [F, other], wrapping from the other card back to F advances the other-card cursor (one other per cycle).
  //   9. A new alert takes over from any idle card. After the AlertNew card the list starts at index 0 without
  //      advancing clockTeam, so a held final goes on for what is left of its hold.
  const Card &tick(const PhaseTracker &p, const TeamList &order, int64_t now, uint32_t nowMs, IdleExtras x = {});
  void restartAtFeatured() { restart_ = true; }
  bool liveMode() const { return live_; }
  // Live mode: the featured game F (buildLivePlaylist). Idle mode: the team of the card on screen (clockTeam for
  // the clock).
  Team featured() const { return featured_; }
  // Live mode: t == featured(). Idle mode: the team whose card is on screen; the clock card features no team.
  bool isFeatured(Team t) const;
  Team clockTeam() const { return clockTeam_; }   // starts at the first team in the list
  uint32_t cardStartMs() const { return cardStartMs_; }

 private:
  // The one mode seam: live -> buildLivePlaylist (idle as a fallback if it finds no LIVE team), else idle.
  int buildPlaylist(bool live, const PhaseTracker &p, const TeamList &order, int64_t now, uint32_t nowMs,
                    Card out[MAX_CARDS], IdleExtras x);

  Card cur_;
  Card list_[MAX_CARDS];
  int n_ = 0;
  uint32_t cardStartMs_ = 0;
  bool started_ = false;
  bool restart_ = false;
  bool holding_ = false;   // the card on screen is a held final (the list was that Final card alone)
  bool live_ = false;
  Team featured_ = Team::None;
  Team clockTeam_ = Team::None;
  int othersCursor_ = 0;   // live break list: which other team card is shown this cycle
};
