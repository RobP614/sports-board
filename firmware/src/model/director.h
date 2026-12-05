#pragma once
// Director (SPEC 8.2, 8.3): which card is on screen. Portable: time injected, fixed arrays, no heap.
// Task 5.3 = cards, the idle playlist and card boundaries. The live playlist (8.3) plugs into Director's
// buildPlaylist seam in Task 5.4; until then live mode shows the idle playlist.
#include <stdint.h>

#include "phase.h"

enum class CardKind : uint8_t { None, Live, Peek, Final, Today, AtGame, Next, Clock };

// Two cards are the same card when kind and team are equal (dwell does not count).
struct Card {
  CardKind kind = CardKind::None;
  Team team = Team::Bills;
  uint32_t dwellMs = 0;
};
inline bool sameCard(const Card &a, const Card &b) { return a.kind == b.kind && a.team == b.team; }

// Idle playlist, SPEC 8.2, into out[] (at most 8); returns the count (always >= 1).
// Normal order: Finals (phase Final only) newest postSince first, IDLE_FINAL_MS; Today soonest first, IDLE_TODAY_MS;
// AtGame, IDLE_ATGAME_MS; Next soonest first, IDLE_NEXT_MS; the Clock card (team = clockTeam), IDLE_CLOCK_MS, or
// CLOCK_ONLY_MS when it is the only card. Ties keep Team order (Bills, Sabres, Amerks). Live teams get no idle card.
// Special cases, checked in this order:
//   1. A fresh final with nothing live: that Final card alone, dwell = its freshLeftMs (newest postSince if several).
//   2. Pre-game focus: any Today team whose start is ahead by at most PREGAME_FOCUS_S (needs a clock): only those
//      teams' Today cards, soonest first, IDLE_TODAY_MS each.
int buildIdlePlaylist(const PhaseTracker &p, int64_t now, Team clockTeam, Card out[8]);

// Does the card still fit its team's phase? Live/Peek need Live, Final needs Final, Today needs Today, AtGame needs
// AtGame, Next needs Next, Clock always fits, None never.
bool cardFits(const Card &c, const PhaseTracker &p);

class Director {
 public:
  // Call every loop after p.update(..., nowMs) (fresh-final dwell comes from the tracker's latest update).
  // Boundary algorithm (deterministic):
  //   1. The current card ends when nowMs - cardStartMs >= dwellMs, or at once when it no longer fits (cardFits).
  //   2. At a boundary the playlist is rebuilt for the mode: live if p.anyLive(), idle otherwise.
  //   3. The next card is the one after the card just shown in the new list; index 0 if not found or on wrap.
  //   4. Idle mode: wrapping to index 0 advances clockTeam Bills -> Sabres -> Amerks -> Bills; when the clock card
  //      is the only card, every new clock card advances it.
  //   5. restartAtFeatured(): the next tick is a boundary starting at index 0.
  //   6. The mode changes only at a boundary (so at once if the current card no longer fits).
  //   7. After a fresh-final hold (SPEC 8.2 #1 / 8.8 9:50 PM) the rebuilt list starts at index 0, so the held final
  //      gets its normal 10 s Final card; this is not a cycle wrap (clockTeam does not advance).
  const Card &tick(const PhaseTracker &p, const Team order[3], int64_t now, uint32_t nowMs);
  void restartAtFeatured() { restart_ = true; }
  bool liveMode() const { return live_; }
  // Live mode: the featured game (Task 5.4). Idle mode: the team of the card on screen (clockTeam for the clock).
  Team featured() const { return featured_; }
  // Live mode: t == featured(). Idle mode: the team whose card is on screen; the clock card features no team.
  bool isFeatured(Team t) const;
  Team clockTeam() const { return clockTeam_; }
  uint32_t cardStartMs() const { return cardStartMs_; }

 private:
  // The one mode seam: Task 5.4 replaces the live branch with buildLivePlaylist(...).
  int buildPlaylist(bool live, const PhaseTracker &p, const Team order[3], int64_t now, uint32_t nowMs,
                    Card out[8]);

  Card cur_;
  Card list_[8];
  int n_ = 0;
  uint32_t cardStartMs_ = 0;
  bool started_ = false;
  bool restart_ = false;
  bool holding_ = false;   // the card on screen is a fresh-final hold (the list was that Final card alone)
  bool live_ = false;
  Team featured_ = Team::Bills;
  Team clockTeam_ = Team::Bills;
};
