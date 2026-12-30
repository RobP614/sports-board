#pragma once
// Two picked teams in one game (SPEC 7.7, 8.1): the one place that decides it, for the phases, the director and the event
// queue. Worked out from the board on every use and never kept: the owner can reorder the teams at any time.
#include "board_v2.h"

// The game the block describes / its next game are the same for both teams: an equal upstream id, or (one team may be on
// another source, whose ids differ) teams of one league that name each other as the opponent, with both starts known and
// less than SAME_GAME_S apart.
constexpr int64_t SAME_GAME_S = 6 * 3600;
bool sameGame(const TeamBlock &a, const TeamBlock &b);
bool sameNextGame(const TeamBlock &a, const TeamBlock &b);

// What a team higher in the list already has: that team keeps the game, and this one shows and celebrates nothing of it.
struct SharedGames {
  bool current = false;   // the game blocks[i] describes
  bool next = false;      // its next game (the higher team's current or next one)
};
SharedGames sharedGames(const BoardState &b, int i);
