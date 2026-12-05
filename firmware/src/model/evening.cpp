#include "evening.h"

#include <stdio.h>
#include <string.h>

#include "demo.h"

// Saturday 2026-12-12 (EST, UTC-5). test_evening_scene_table_and_synthetic_time checks these against easternToEpoch.
static const EveningScene SCENES[] = {
    {"2pm", 1797102000, 50000},   {"635pm", 1797118500, 30000}, {"7pm", 1797120000, 15000},
    {"705pm", 1797120300, 30000}, {"720pm", 1797121200, 25000}, {"745pm", 1797122700, 30000},
    {"940pm", 1797129600, 35000}, {"950pm", 1797130200, 20000}, {"953pm", 1797130380, 45000},
    {"10pm", 1797130800, 15000},
};
static const int N = sizeof SCENES / sizeof SCENES[0];
enum : int { S_2PM, S_635, S_7PM, S_705, S_720, S_745, S_940, S_950, S_953, S_10PM };

static const int64_t SABRES_START = 1797120000;   // Sat 12/12 7:00 PM
static const int64_t AMERKS_START = 1797120300;   // Sat 12/12 7:05 PM
static const int64_t BILLS_START = 1797184800;    // Sun 12/13 1:00 PM

int eveningSceneCount() { return N; }

const EveningScene &eveningScene(int i) { return SCENES[i < 0 ? 0 : i >= N ? N - 1 : i]; }

uint32_t eveningMs(int i, uint32_t elapsedMs) {
  return (uint32_t)(eveningScene(i).clock - SCENES[0].clock) * 1000u + elapsedMs;
}

int64_t eveningEpoch(int i, uint32_t elapsedMs) { return eveningScene(i).clock + elapsedMs / 1000; }

static HockeyState pre(const char *abbr, uint32_t bg, bool home, int64_t start, const char *time) {
  HockeyState s;
  s.valid = true;
  s.state = GameState::Pre;
  s.detail = true;
  s.home = home;
  s.hasNext = true;
  s.nextStart = start;
  snprintf(s.nextDay, sizeof s.nextDay, "SAT 12/12");
  snprintf(s.nextTime, sizeof s.nextTime, "%s", time);
  s.nextHome = home;
  snprintf(s.nextAbbr, sizeof s.nextAbbr, "%s", abbr);
  s.nextBg = bg;
  return s;
}

static void event(HockeyState &s, const char *id, const char *type) {
  snprintf(s.eventId, sizeof s.eventId, "%s", id);
  snprintf(s.eventType, sizeof s.eventType, "%s", type);
}

static HockeyState sabres(int i) {
  HockeyState s;
  if (i < S_7PM) return pre("SEA", DEMO_SEA_BG, true, SABRES_START, "7:00 PM");
  if (i == S_7PM) s = demoHockeyLive(0, 0, "SEA", DEMO_SEA_BG, "1ST", "20:00");
  else if (i == S_705) s = demoHockeyLive(0, 0, "SEA", DEMO_SEA_BG, "1ST", "14:31");
  else if (i == S_720) s = demoHockeyLive(1, 0, "SEA", DEMO_SEA_BG, "1ST", "2:10");
  else if (i == S_745) s = demoHockeyLive(1, 0, "SEA", DEMO_SEA_BG, "2ND", "13:52");
  else s = demoHockeyFinal(3, 1, "SEA", DEMO_SEA_BG, "15-9-3", "");
  s.home = true;
  snprintf(s.usRec, sizeof s.usRec, "%s", i >= S_940 ? "15-9-3" : "14-9-3");
  if (i >= S_720) snprintf(s.who, sizeof s.who, "THOMPSON");
  if (i >= S_940) event(s, "sabres-2026-12-12-win", "WIN");
  else if (i >= S_720) event(s, "sabres-2026-12-12-goal-1", "GOAL");
  return s;
}

static HockeyState amerks(int i) {
  HockeyState s;
  if (i < S_705) return pre("HFD", DEMO_HFD_BG, false, AMERKS_START, "7:05 PM");
  if (i == S_705) s = demoHockeyLive(0, 0, "HFD", DEMO_HFD_BG, "1ST", "20:00");
  else if (i == S_720) s = demoHockeyLive(0, 0, "HFD", DEMO_HFD_BG, "1ST", "9:47");
  else if (i == S_745) {
    s = demoHockeyLive(0, 0, "HFD", DEMO_HFD_BG, "1ST", "14:20");   // intermission clock
    s.brk = true;
  } else if (i == S_940) s = demoHockeyLive(1, 0, "HFD", DEMO_HFD_BG, "3RD", "6:15");
  else s = demoHockeyFinal(1, 2, "HFD", DEMO_HFD_BG, "11-8-2", "");   // a loss: no WIN animation
  s.home = false;
  snprintf(s.usRec, sizeof s.usRec, "%s", i >= S_950 ? "11-8-2" : "11-7-2");
  return s;
}

static BillsState bills() {
  BillsState s;
  s.valid = true;
  s.state = GameState::Pre;
  snprintf(s.bufRec, sizeof s.bufRec, "10-3");
  snprintf(s.nextDay, sizeof s.nextDay, "SUN 12/13");
  snprintf(s.nextTime, sizeof s.nextTime, "1:00 PM");
  snprintf(s.nextOpp, sizeof s.nextOpp, "VS JETS");
  snprintf(s.nextTv, sizeof s.nextTv, "CBS");
  s.nextKickoff = BILLS_START;
  return s;
}

void eveningBoard(int i, KeptBoard &out) {
  i = i < 0 ? 0 : i >= N ? N - 1 : i;
  out = KeptBoard();
  out.b.billsOk = true;
  out.b.bills = bills();
  out.b.sabres = sabres(i);
  out.b.roc = amerks(i);
  out.b.order[0] = Team::Amerks;
  out.b.order[1] = Team::Bills;
  out.b.order[2] = Team::Sabres;
  eveningStamp(out, 1, SCENES[i].clock);
}

void eveningStamp(KeptBoard &k, uint32_t ms, int64_t now) {
  k.b.ts = now;
  k.b.bills.ts = now;
  const bool valid[3] = {k.b.bills.valid, k.b.sabres.valid, k.b.roc.valid};
  for (int t = 0; t < 3; t++) {
    k.freshMs[t] = valid[t] ? (ms ? ms : 1) : 0;
    k.emptySinceMs[t] = 0;
  }
}

void eveningPrime(int upto, PhaseTracker &p, EventQueue &q, AltTracker &alt) {
  static KeptBoard k;   // static: three blocks, off the (small) loop stack
  if (upto > N) upto = N;
  for (int j = 0; j < upto; j++) {
    const uint32_t ms = eveningMs(j, 0);
    const int64_t now = eveningEpoch(j, 0);
    eveningBoard(j, k);
    eveningStamp(k, ms, now);
    p.update(k, now, ms);
    q.skipAll(k, true);   // mock: the ids are handled in memory only, nothing plays or persists
    alt.update(k, EventEnd(), ms);
  }
}
