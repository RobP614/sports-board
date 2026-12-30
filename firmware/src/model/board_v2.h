#pragma once
// The board's data: one block per picked team (SPEC 7.7, GET /v2/board?teams=<ids>). Portable: fixed arrays, no heap.
#include <stddef.h>
#include <stdint.h>

#include "bills_state.h"
#include "hockey_state.h"
#include "team_map.h"

struct TeamBlock {
  Team team = Team::None;
  char gid[24] = "";       // the current game's upstream id with its source prefix, "" = none or unknown
  int64_t start = 0;       // its start, epoch seconds, 0 = none or unknown
  char nextGid[24] = "";   // the next game's id
  // One of the two, by the team's league (isNfl()). Sharing the space keeps a six-team board small: several boards are
  // held in static RAM.
  union {
    BillsState nfl;
    HockeyState hk;
  };

  TeamBlock() : hk() {}
  explicit TeamBlock(Team t) : hk() { reset(t); }
  void reset(Team t);   // an empty, invalid block of team `t`

  bool isNfl() const { return isLeague(team, League::Nfl); }
  bool valid() const { return isNfl() ? nfl.valid : hk.valid; }
  bool stale() const { return isNfl() ? nfl.stale : hk.stale; }
  void setStale() { (isNfl() ? nfl.stale : hk.stale) = true; }
  GameState state() const { return isNfl() ? nfl.state : hk.state; }
  // A game on now that the board shows live (SPEC 8.1 LIVE; a hockey game without detail is only ATGAME).
  bool live() const { return valid() && state() == GameState::In && (isNfl() || hk.detail); }
  int64_t nextStart() const { return isNfl() ? nfl.nextKickoff : (hk.hasNext ? hk.nextStart : 0); }   // 0 = none
};

struct BoardState {
  int64_t ts = 0;       // relay time, epoch seconds, 0 = unknown
  int poll = 30;        // clamped to 3..21600
  bool stale = false;   // every block is last-good
  int n = 0;
  TeamBlock blocks[MAX_TEAMS];

  TeamBlock *find(Team t) {
    for (int i = 0; i < n; i++)
      if (blocks[i].team == t) return &blocks[i];
    return nullptr;
  }
  const TeamBlock *find(Team t) const { return const_cast<BoardState *>(this)->find(t); }
  // The team's block, added at the end (empty) when it has none; nullptr when the board is full.
  TeamBlock *add(Team t);
  void clear();   // like a new one, without a temporary (about 2.5 KB) on the stack
  TeamList list() const;
  bool anyValid() const;
};

// Read-only access by team; an empty (invalid) state when the board has no block of the team.
const BillsState &billsOf(const BoardState &b);
const HockeyState &hockeyOf(const BoardState &b, Team t);   // `t` is a hockey team

// Parses a /v2/board body: true for `"v": 2` with a "teams" array, an empty one included. A block that is not an object,
// has a bad "state", an unknown id, a repeated id, or comes after MAX_TEAMS is skipped alone. false leaves `out` alone.
// `out` is written in place: about 2.5 KB, so keep it off task stacks.
bool parseBoardV2(const char *json, size_t len, BoardState &out);
