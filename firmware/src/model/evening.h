#pragma once
// Scripted overlap evening (SPEC 8.8 worked example, 9 demo mode, 10 Director tests): Saturday 2026-12-12, Sabres
// 7:00 PM home vs SEA, Amerks 7:05 PM at HFD (away, detail:true), Bills Sunday 1:00 PM. Ten scenes, each a board and
// a scene clock. Serial `E` plays it on the panel; test_evening_8_8_card_sequence replays it on the host.
//
// Synthetic time (ruling P2): the evening runs on scene time, so freshness and dwell follow the scene clocks.
//   ms    = (scene clock - first scene clock) * 1000 + ms elapsed in the scene   (eveningMs)
//   epoch = scene clock + elapsed s                                             (eveningEpoch)
// Both go to the tracker, director, event queue, alt tracker, card renderer and brightness while the evening runs.
// Scene boards are mocks for the event queue (play, never persist, never prime). Event ids: the Sabres GOAL id from
// 720pm, the Sabres WIN id from 940pm (carried forward, so each plays once).
// Portable: no Arduino headers, no heap.
#include <stdint.h>

#include "../render/cards.h"
#include "board_merge.h"
#include "event_queue.h"
#include "phase.h"

struct EveningScene {
  const char *name;   // "2pm", "635pm", ... (serial log: "evening: 705pm")
  int64_t clock;      // Eastern epoch the scene starts at
  uint32_t ms;        // scene length
};

int eveningSceneCount();
const EveningScene &eveningScene(int i);   // i clamped to the table

// The board for scene i, whatever teams are picked: Amerks, Bills, Sabres in that order, all valid. Freshness and ts are stamped per
// tick by eveningStamp (here: freshMs = 1, ts = the scene clock).
void eveningBoard(int i, KeptBoard &out);
// Every valid block fresh at `ms` (1 if 0: 0 means never), ts = `now`. Call every tick (a poll every loop).
void eveningStamp(KeptBoard &k, uint32_t ms, int64_t now);

uint32_t eveningMs(int i, uint32_t elapsedMs);
int64_t eveningEpoch(int i, uint32_t elapsedMs);

// Serial `p`: prepares a clean model (fresh tracker, queue with no mock ids, fresh alt tracker) to start at scene
// `upto` as if scenes 0..upto-1 had played: one update at each earlier scene's start, its event ids recorded as
// handled (mock, nothing plays). The caller resets the director and stops the queue first.
void eveningPrime(int upto, PhaseTracker &p, EventQueue &q, AltTracker &alt, KeptBoard &scratch);
