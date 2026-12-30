#pragma once
// The teams this board shows. The one place the rest of the firmware asks (loop task only).
#include "model/team_map.h"

// Writes the picked teams in display priority to `out` and returns how many (0..MAX_TEAMS). Fixed for now; the settings
// page will supply it. main.cpp asks on every loop pass, so a change takes effect at once.
int activeTeams(Team out[MAX_TEAMS]);
