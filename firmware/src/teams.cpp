#include "teams.h"

int activeTeams(Team out[MAX_TEAMS]) {
  static const Team FIXED[] = {Team::Amerks, Team::Bills, Team::Sabres};
  int n = 0;
  for (Team t : FIXED) out[n++] = t;
  return n;
}
