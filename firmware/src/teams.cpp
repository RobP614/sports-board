#include "teams.h"

#include "settings_store.h"

int activeTeams(Team out[MAX_TEAMS]) {
  int n = 0;
  for (Team t : settings().active) out[n++] = t;
  return n;
}
