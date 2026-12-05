#include "team_style.h"

#include "colors.h"

static const TeamStyle STYLES[] = {
    {"BUF", "BILLS", COLOR_BLUE, COLOR_WHITE, COLOR_BLUE},      // Bills (accent unused: RED / BLUE animations)
    {"BUF", "SABRES", COLOR_SNAVY, COLOR_SGOLD, COLOR_BLUE},
    {"ROC", "AMERKS", COLOR_RED, COLOR_WHITE, COLOR_BLUE},
};

const TeamStyle &teamStyle(Team t) {
  unsigned i = (unsigned)t;
  return STYLES[i < sizeof STYLES / sizeof STYLES[0] ? i : 0];
}
