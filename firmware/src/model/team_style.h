#pragma once
// Per-team identity (SPEC section 5.1): header label, animation word, bar base color, lettering and accent.
#include <stdint.h>

#include "hockey_state.h"   // Team

struct TeamStyle {
  const char *label;    // header lettering: "BUF" / "ROC"
  const char *word;     // animation word: "BILLS" / "SABRES" / "AMERKS"
  uint32_t barBase;     // header bar color before the 35% dim
  uint32_t lettering;   // our label color
  uint32_t accent;      // animation accent
};

const TeamStyle &teamStyle(Team t);
