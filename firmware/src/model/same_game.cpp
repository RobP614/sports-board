#include "same_game.h"

#include <string.h>

namespace {

struct Game {
  Team team;
  const char *gid;
  const char *opp;   // the opponent's abbreviation
  int64_t start;
};

Game currentOf(const TeamBlock &b) {
  const bool nfl = b.isNfl();
  const char *opp = nfl ? b.nfl.oppAbbr : b.hk.oppAbbr;
  return {b.team, b.gid, opp, b.start};
}

Game nextOf(const TeamBlock &b) {
  return {b.team, b.nextGid, b.isNfl() ? b.nfl.nextAbbr : b.hk.nextAbbr, b.nextStart()};
}

bool same(const Game &a, const Game &b) {
  if (!isTeam(a.team) || !isTeam(b.team) || a.team == b.team) return false;
  if (a.gid[0] && !strcmp(a.gid, b.gid)) return true;
  const CatalogEntry &ca = catalog(a.team), &cb = catalog(b.team);
  if (ca.league != cb.league || strcmp(a.opp, cb.abbr) || strcmp(b.opp, ca.abbr)) return false;
  if (a.start <= 0 || b.start <= 0) return false;
  const int64_t apart = a.start > b.start ? a.start - b.start : b.start - a.start;
  return apart < SAME_GAME_S;
}

}  // namespace

bool sameGame(const TeamBlock &a, const TeamBlock &b) {
  return a.valid() && b.valid() && same(currentOf(a), currentOf(b));
}

bool sameNextGame(const TeamBlock &a, const TeamBlock &b) { return a.valid() && b.valid() && same(nextOf(a), nextOf(b)); }

SharedGames sharedGames(const BoardState &b, int i) {
  SharedGames s;
  const TeamBlock &me = b.blocks[i];
  for (int j = 0; j < i; j++) {
    const TeamBlock &up = b.blocks[j];
    s.current |= sameGame(up, me);
    s.next |= sameNextGame(up, me) || (up.valid() && me.valid() && same(currentOf(up), nextOf(me)));
  }
  return s;
}
