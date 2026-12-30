#pragma once
// The teams this board shows. The one place the rest of the firmware asks (loop task only).
#include "model/team_map.h"

// Writes the picked teams that are switched on to `out`, in display priority, and returns how many (0..MAX_TEAMS). They
// come from the settings (teams.list), in safe mode too. main.cpp asks on every loop pass, so a change takes effect at once.
int activeTeams(Team out[MAX_TEAMS]);
