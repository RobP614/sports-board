#include "demo.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "../render/hockey.h"
#include "colors.h"
#include "config.h"
#include "team_style.h"

enum Sample : uint8_t {
  S_LIVE, S_REDZONE, S_BRK_TV, S_BRK_TO_BUF, S_BRK_TO_OPP, S_BRK_2MIN, S_BRK_END1, S_HALF, S_WIN, S_LOSS, S_NEXT, S_NEXT_LT24, S_GAMEDAY, S_OFFSEASON, S_WIFI, S_NOWIFI, S_TD, S_2PT, S_OTHER,
  // Hockey samples (hockey.py __main__ inputs, as in the golden tests); every one from H_FIRST on is a hockey step.
  H_LIVE_SABRES, H_LIVE_AMERKS, H_LIVE_AMERKS_WORST, H_LIVE_AMERKS_2DIGIT, H_PP_US_CLOCK, H_PP_US_ALT, H_PK_ALT, H_PP_AMERKS_ALT, H_PP_NOCLOCK, H_INT_END, H_INT_CLOCK, H_SUM_PERIOD, H_SUM_GAME,
  H_SUM_PERIOD_GOALS, H_SUM_GAME_ROC,
  H_SHOOTOUT, H_OT, H_SCORER, H_SCORER_LONG, H_OPP_GOAL, H_FINAL_A, H_FINAL_W, H_FINAL_L, H_FINAL_OTL, H_NEXT_SABRES,
  H_NEXT_WORST, H_NEXT_AWAY, H_NEXT_HOME, H_GAMEDAY, H_AT_GAME, H_AWAY_NOFEED, H_CLOCK_SABRES, H_CLOCK_AMERKS,
  H_GOAL_SABRES, H_GOAL_AMERKS, H_WIN_SABRES, H_WIN_AMERKS,
  H_FIRST = H_LIVE_SABRES
};

static const uint32_t HK_STILL_MS = 4000;

static const DemoStep STEPS[] = {
    {"live", AnimId::None, 6000, S_LIVE},
    {"redzone", AnimId::None, 4000, S_REDZONE},
    // Stoppage labels (relay brk): clock line 4 s, then the label 3 s (render.py live_brk)
    {"tv break", AnimId::None, LIVE_CLOCK_MS + LIVE_BRK_MS, S_BRK_TV},
    {"timeout bills", AnimId::None, LIVE_CLOCK_MS + LIVE_BRK_MS, S_BRK_TO_BUF},
    {"timeout opp", AnimId::None, LIVE_CLOCK_MS + LIVE_BRK_MS, S_BRK_TO_OPP},
    {"2 min warning", AnimId::None, LIVE_CLOCK_MS + LIVE_BRK_MS, S_BRK_2MIN},
    {"end of quarter", AnimId::None, LIVE_CLOCK_MS + LIVE_BRK_MS, S_BRK_END1},
    {"halftime", AnimId::None, 3000, S_HALF},
    {"final win", AnimId::None, 3000, S_WIN},
    {"final loss", AnimId::None, 3000, S_LOSS},
    {"next game", AnimId::None, 9000, S_NEXT},
    {"next game < 24 h", AnimId::None, 3000, S_NEXT_LT24},
    {"game day", AnimId::None, 3000, S_GAMEDAY},
    {"offseason clock", AnimId::None, 3000, S_OFFSEASON},
    {"wifi setup", AnimId::None, 2500, S_WIFI},
    {"no internet", AnimId::None, 2500, S_NOWIFI},
    {"touchdown", AnimId::Touchdown, 0, S_TD},
    {"extra point", AnimId::ExtraPoint, 0, S_TD},   // render.py extra_point(): tail live(28, 17)
    {"two point", AnimId::TwoPoint, 0, S_2PT},      // render.py two_point(): tail live(29, 17)
    {"field goal", AnimId::FieldGoal, 0, S_LIVE},
    {"takeaway (interception)", AnimId::TakeawayInt, 0, S_LIVE},
    {"takeaway (fumble)", AnimId::TakeawayFumble, 0, S_LIVE},
    {"takeaway (generic)", AnimId::TakeawayGeneric, 0, S_LIVE},
    {"safety", AnimId::Safety, 0, S_LIVE},
    {"bills win", AnimId::BillsWin, 0, S_WIN},
    // Hockey: every golden-tested still (named like its mockup, hockey.py order), then the four animations.
    {"hk_live_sabres", AnimId::None, HK_STILL_MS, H_LIVE_SABRES},
    {"hk_live_amerks", AnimId::None, HK_STILL_MS, H_LIVE_AMERKS},
    {"hk_live_amerks_worst", AnimId::None, HK_STILL_MS, H_LIVE_AMERKS_WORST},
    {"hk_live_amerks_2digit", AnimId::None, HK_STILL_MS, H_LIVE_AMERKS_2DIGIT},
    {"hk_pp_us_clock", AnimId::None, HK_STILL_MS, H_PP_US_CLOCK},
    {"hk_pp_us_alt", AnimId::None, HK_STILL_MS, H_PP_US_ALT},
    {"hk_pk_alt", AnimId::None, HK_STILL_MS, H_PK_ALT},
    {"hk_pp_amerks_alt", AnimId::None, HK_STILL_MS, H_PP_AMERKS_ALT},
    {"hk_pp_noclock", AnimId::None, HK_STILL_MS, H_PP_NOCLOCK},
    {"hk_int_end", AnimId::None, HK_STILL_MS, H_INT_END},
    {"hk_int_clock", AnimId::None, HK_STILL_MS, H_INT_CLOCK},
    {"hk_sum_period", AnimId::None, HK_STILL_MS, H_SUM_PERIOD},   // intermission summary, period frame
    {"hk_sum_game", AnimId::None, HK_STILL_MS, H_SUM_GAME},       // ... and game frame
    {"hk_sum_period_goals", AnimId::None, HK_STILL_MS, H_SUM_PERIOD_GOALS},   // ... period frame, no shots (the Sabres)
    {"hk_sum_game_roc", AnimId::None, HK_STILL_MS, H_SUM_GAME_ROC},           // ... Amerks game frame vs HFD
    {"hk_shootout", AnimId::None, HK_STILL_MS, H_SHOOTOUT},
    {"hk_ot", AnimId::None, HK_STILL_MS, H_OT},
    {"hk_scorer", AnimId::None, HK_STILL_MS, H_SCORER},
    {"hk_scorer_long", AnimId::None, HK_STILL_MS, H_SCORER_LONG},
    {"hk_opp_goal", AnimId::None, HK_STILL_MS, H_OPP_GOAL},
    {"hk_final_a", AnimId::None, HK_STILL_MS, H_FINAL_A},
    {"hk_final_w", AnimId::None, HK_STILL_MS, H_FINAL_W},
    {"hk_final_l", AnimId::None, HK_STILL_MS, H_FINAL_L},
    {"hk_final_otl", AnimId::None, HK_STILL_MS, H_FINAL_OTL},
    {"hk_next_sabres", AnimId::None, HK_STILL_MS, H_NEXT_SABRES},
    {"hk_next_sabres_worst", AnimId::None, HK_STILL_MS, H_NEXT_WORST},
    {"hk_next_amerks_away", AnimId::None, HK_STILL_MS, H_NEXT_AWAY},
    {"hk_next_amerks_home", AnimId::None, HK_STILL_MS, H_NEXT_HOME},
    {"hk_gameday_sabres", AnimId::None, HK_STILL_MS, H_GAMEDAY},
    {"roc_at_game", AnimId::None, HK_STILL_MS, H_AT_GAME},
    {"roc_away_nofeed", AnimId::None, HK_STILL_MS, H_AWAY_NOFEED},
    {"clock_sabres", AnimId::None, HK_STILL_MS, H_CLOCK_SABRES},
    {"clock_amerks", AnimId::None, HK_STILL_MS, H_CLOCK_AMERKS},
    {"goal_sabres", AnimId::GoalSabres, 0, H_GOAL_SABRES},
    {"goal_amerks", AnimId::GoalAmerks, 0, H_GOAL_AMERKS},
    {"win_sabres", AnimId::WinSabres, 0, H_WIN_SABRES},
    {"win_amerks", AnimId::WinAmerks, 0, H_WIN_AMERKS},
};

int demoStepCount() { return (int)(sizeof STEPS / sizeof STEPS[0]); }

const DemoStep &demoStep(int index) {
  const int n = demoStepCount();
  return STEPS[((index % n) + n) % n];
}

// render.py defaults: live(21, 17, "NE", Q3, 8:42, "2ND AND 7", poss BUF, timeouts 2/3).
static BillsState base() {
  BillsState s;
  s.valid = true;
  s.state = GameState::In;
  s.bufScore = 21;
  s.oppScore = 17;
  s.bufTo = 2;
  s.oppTo = 3;
  strcpy(s.bufRec, "10-3");
  strcpy(s.oppAbbr, "NE");
  strcpy(s.oppName, "PATRIOTS");
  s.oppBg = 0xC8102E;   // render.py OPP
  strcpy(s.q, "Q3");
  strcpy(s.clock, "8:42");
  strcpy(s.dd, "2ND & 7");
  s.poss = Poss::Buf;
  s.poll = 30;
  return s;
}

static void idle(BillsState &s) {
  s.state = GameState::Pre;
  s.q[0] = s.clock[0] = s.dd[0] = 0;
  s.poss = Poss::None;
  strcpy(s.nextDay, "SUN 12/6");
  strcpy(s.nextTime, "4:25 PM");
  strcpy(s.nextOpp, "AT PATRIOTS");
  strcpy(s.nextTv, "CBS");
  s.nextKickoff = 1796592300;   // Sun 2026-12-06 16:25 ET
}

void demoPrepare(const DemoStep &step, uint32_t elapsedMs, BillsState &out, SelectInput &in) {
  BillsState s = base();
  in = SelectInput();
  in.phaseMs = elapsedMs;
  in.downPhase = (elapsedMs % (LIVE_CLOCK_MS + LIVE_DOWN_MS)) >= LIVE_CLOCK_MS;
  const int64_t sec = elapsedMs / 1000;
  switch (step.sample) {
    case S_REDZONE:
      s.redzone = true;
      strcpy(s.dd, "1ST & 10");
      break;
    // breaks.py: the label frames (live_brk_*) and the clock frames they alternate with
    case S_BRK_TV:
      s.brk = BillsBreak::Tv;
      strcpy(s.clock, "9:31");
      break;
    case S_BRK_TO_BUF:
      s.brk = BillsBreak::ToBuf;
      s.bufTo = 1;
      strcpy(s.clock, "4:12");
      break;
    case S_BRK_TO_OPP:
      s.brk = BillsBreak::ToOpp;
      s.oppTo = 2;
      strcpy(s.clock, "4:12");
      break;
    case S_BRK_2MIN:
      s.brk = BillsBreak::TwoMin;
      strcpy(s.q, "Q2");
      strcpy(s.clock, "2:00");
      break;
    case S_BRK_END1:
      s.brk = BillsBreak::End1;
      strcpy(s.q, "Q1");
      strcpy(s.clock, "0:00");
      s.poss = Poss::None;
      break;
    case S_HALF:
      s.bufScore = 14;
      s.oppScore = 10;
      s.bufTo = s.oppTo = 3;
      strcpy(s.q, "HALF");
      s.clock[0] = s.dd[0] = 0;
      s.poss = Poss::None;
      break;
    case S_WIN:
    case S_LOSS:
      s.state = GameState::Post;
      s.poss = Poss::None;
      s.clock[0] = s.dd[0] = 0;
      strcpy(s.q, "FINAL");
      if (step.sample == S_WIN) {
        s.bufScore = 31;
        s.oppScore = 17;
        strcpy(s.bufRec, "10-3");
      } else {
        s.bufScore = 17;
        s.oppScore = 24;
        strcpy(s.bufRec, "9-4");
      }
      break;
    case S_NEXT:   // "2 DAYS", bottom line day / time / tv every 3 s
      idle(s);
      in.now = s.nextKickoff - (2 * 86400 + 14 * 3600 + 5 * 60 + 33) + sec;
      break;
    case S_NEXT_LT24:   // B12 H:MM:SS ticking
      idle(s);
      in.now = s.nextKickoff - (14 * 3600 + 5 * 60 + 33) + sec;
      break;
    case S_GAMEDAY:
      idle(s);
      in.now = s.nextKickoff - (2 * 3600 + 14 * 60 + 5) + sec;
      break;
    case S_OFFSEASON:   // no next game: "GO BILLS" + 7:42 PM
      idle(s);
      s.nextKickoff = 0;
      in.now = 1796317200 + 7 * 3600 + 42 * 60 + sec;
      break;
    case S_WIFI: in.portalOpen = true; break;
    case S_NOWIFI: in.offlineLong = true; break;
    case S_TD:   // touchdown() / extra_point() end on live(28, 17, Q3, 8:42) with the ball on the opponent side
    case S_2PT:  // two_point() ends on live(29, 17)
      s.bufScore = step.sample == S_2PT ? 29 : 28;
      s.poss = Poss::Opp;
      break;
    default: break;
  }
  out = s;
}

// ---------------------------------------------------------------- hockey
bool demoStepIsHockey(const DemoStep &step) { return step.sample >= H_FIRST; }

int demoFindStep(const char *name) {
  if (!name) return -1;
  for (int i = 0; i < demoStepCount(); i++)
    if (!strcasecmp(STEPS[i].name, name)) return i;
  return -1;
}

Team demoStepTeam(const DemoStep &step) {
  switch (step.sample) {
    case H_LIVE_AMERKS: case H_LIVE_AMERKS_WORST: case H_LIVE_AMERKS_2DIGIT: case H_PK_ALT: case H_PP_AMERKS_ALT: case H_SUM_GAME_ROC: case H_OT: case H_FINAL_L: case H_NEXT_AWAY: case H_NEXT_HOME:
    case H_AT_GAME: case H_AWAY_NOFEED: case H_CLOCK_AMERKS: case H_GOAL_AMERKS: case H_WIN_AMERKS:
      return Team::Amerks;
    default:
      return step.sample >= H_FIRST ? Team::Sabres : Team::Bills;
  }
}

// Opponent colors as hockey.py (SEA, HFD, BEL) and the worst-case MTL card.
static const uint32_t HK_SEA = DEMO_SEA_BG, HK_HFD = DEMO_HFD_BG, HK_BEL = 0xC8102E, HK_MTL = 0xAF1E2D;
static const int64_t HK_NOW = 1796000000;   // arbitrary `now` of the countdown goldens

static HockeyState hkLiveState(int us, int opp, const char *abbr, uint32_t bg, const char *per, const char *clock) {
  HockeyState s;
  s.valid = true;
  s.state = GameState::In;
  s.detail = true;
  s.usScore = us;
  s.oppScore = opp;
  snprintf(s.oppAbbr, sizeof s.oppAbbr, "%s", abbr);
  s.oppBg = bg;
  snprintf(s.per, sizeof s.per, "%s", per);
  snprintf(s.clock, sizeof s.clock, "%s", clock);
  return s;
}

static HockeyState hkFinalSample(int us, int opp, const char *abbr, uint32_t bg, const char *rec, const char *fin) {
  HockeyState s = hkLiveState(us, opp, abbr, bg, "", "");
  s.state = GameState::Post;
  snprintf(s.usRec, sizeof s.usRec, "%s", rec);
  snprintf(s.fin, sizeof s.fin, "%s", fin);
  return s;
}

HockeyState demoHockeyLive(int us, int opp, const char *abbr, uint32_t bg, const char *per, const char *clock) {
  return hkLiveState(us, opp, abbr, bg, per, clock);
}
HockeyState demoHockeyFinal(int us, int opp, const char *abbr, uint32_t bg, const char *rec, const char *fin) {
  return hkFinalSample(us, opp, abbr, bg, rec, fin);
}

// nextStart = HK_NOW + remaining, so the countdown (drawn at HK_NOW + elapsed seconds) shows `remaining`.
static HockeyState hkNextSample(const char *abbr, uint32_t bg, bool home, int64_t remaining, const char *day,
                                const char *time) {
  HockeyState s;
  s.valid = true;
  s.state = GameState::Pre;
  s.hasNext = true;
  s.nextStart = HK_NOW + remaining;
  snprintf(s.nextAbbr, sizeof s.nextAbbr, "%s", abbr);
  s.nextBg = bg;
  s.nextHome = home;
  snprintf(s.nextDay, sizeof s.nextDay, "%s", day);
  snprintf(s.nextTime, sizeof s.nextTime, "%s", time);
  return s;
}

void demoPrepareHockey(const DemoStep &step, HockeyState &out) {
  switch (step.sample) {
    case H_GOAL_SABRES:   // goal_anim(SABRES) tail: 4-2 vs SEA, THOMPSON
      out = hkLiveState(4, 2, "SEA", HK_SEA, "2ND", "8:42");
      strcpy(out.who, "THOMPSON");
      break;
    case H_GOAL_AMERKS:   // goal_anim(AMERKS, "ROSEN", (3, 1), "HFD", HFD)
      out = hkLiveState(3, 1, "HFD", HK_HFD, "2ND", "8:42");
      strcpy(out.who, "ROSEN");
      break;
    case H_WIN_SABRES:
    case H_WIN_AMERKS:   // win_anim tail: hk_final(t, 4, 2, "W 15-9-3") against SEA for both teams
      out = hkFinalSample(4, 2, "SEA", HK_SEA, "15-9-3", "");
      break;
    default:
      out = HockeyState();
      break;
  }
}

void demoRenderHockey(Frame &f, const DemoStep &step, uint32_t elapsedMs) {
  if (!demoStepIsHockey(step) || step.anim != AnimId::None) return;
  const Team t = demoStepTeam(step);
  const int64_t now = HK_NOW + elapsedMs / 1000;
  char buf[16];
  uint32_t col = 0;
  HockeyState s;
  switch (step.sample) {
    case H_LIVE_SABRES:
      s = hkLiveState(3, 2, "SEA", HK_SEA, "2ND", "8:42");
      hkLive(f, t, s, HkLine::Clock, "", 0);
      break;
    case H_LIVE_AMERKS:   // hk_live_amerks(): period between the scores, shots 24/17 on the bottom row
      s = hkLiveState(2, 1, "HFD", HK_HFD, "3RD", "14:07");
      s.sogKnown = true;
      s.sogUs = 24;
      s.sogOpp = 17;
      hkLive(f, t, s, HkLine::Clock, "", 0);
      break;
    case H_LIVE_AMERKS_WORST:   // 2ND, shots 38/41
      s = hkLiveState(2, 1, "HFD", HK_HFD, "2ND", "14:07");
      s.sogKnown = true;
      s.sogUs = 38;
      s.sogOpp = 41;
      hkLive(f, t, s, HkLine::Clock, "", 0);
      break;
    case H_LIVE_AMERKS_2DIGIT:   // 10-2: the period falls back to the bottom row, no shots
      s = hkLiveState(10, 2, "HFD", HK_HFD, "3RD", "14:07");
      s.sogKnown = true;
      s.sogUs = 24;
      s.sogOpp = 17;
      hkLive(f, t, s, HkLine::Clock, "", 0);
      break;
    case H_PP_US_CLOCK:
      s = hkLiveState(3, 2, "SEA", HK_SEA, "2ND", "8:42");
      s.pp = PpSide::Us;
      hkLive(f, t, s, HkLine::Clock, "", 0);
      break;
    case H_PP_US_ALT:
      s = hkLiveState(3, 2, "SEA", HK_SEA, "2ND", "8:42");
      s.pp = PpSide::Us;
      strcpy(s.ppClock, "1:32");
      hkPpText(s, buf, sizeof buf, col);
      hkLive(f, t, s, HkLine::Alt, buf, col);
      break;
    case H_PK_ALT:
      s = hkLiveState(2, 1, "HFD", HK_HFD, "2ND", "8:42");
      s.pp = PpSide::Opp;
      strcpy(s.ppClock, "0:48");
      hkPpText(s, buf, sizeof buf, col);
      hkLive(f, t, s, HkLine::Alt, buf, col);
      break;
    case H_PP_AMERKS_ALT:   // 3RD between the scores, POWER PLAY on the bottom row
      s = hkLiveState(2, 1, "HFD", HK_HFD, "3RD", "14:07");
      s.pp = PpSide::Us;
      hkPpText(s, buf, sizeof buf, col);
      hkLive(f, t, s, HkLine::Alt, buf, col);
      break;
    case H_PP_NOCLOCK:
      s = hkLiveState(3, 2, "SEA", HK_SEA, "2ND", "8:42");
      s.pp = PpSide::Us;
      hkPpText(s, buf, sizeof buf, col);
      hkLive(f, t, s, HkLine::Alt, buf, col);
      break;
    case H_INT_END:
      s = hkLiveState(1, 0, "SEA", HK_SEA, "1ST", "");
      s.brk = true;
      hkLive(f, t, s, HkLine::End, "", 0);
      break;
    case H_INT_CLOCK:
      s = hkLiveState(1, 0, "SEA", HK_SEA, "1ST", "12:45");
      s.brk = true;
      hkLive(f, t, s, HkLine::IntClock, "", 0);
      break;
    case H_SUM_PERIOD:
    case H_SUM_GAME:
    case H_SUM_PERIOD_GOALS:   // the hk_sum_* mockup state: after the 2nd, 2-1, period 1-0, shots 12-8 / 25-19 (none: _goals)
      s = hkLiveState(2, 1, "SEA", HK_SEA, "2ND", "");
      s.brk = true;
      strcpy(s.sumPer, "2ND");
      s.sumGoalsKnown = true;
      s.sumGoalsUs = 1;
      s.sumGoalsOpp = 0;
      s.sumSogKnown = true;
      s.sumSogUs = 12;
      s.sumSogOpp = 8;
      s.sogKnown = true;
      s.sogUs = 25;
      s.sogOpp = 19;
      if (step.sample == H_SUM_PERIOD_GOALS) s.sumSogKnown = false;
      hkPeriodSummary(f, t, s, step.sample == H_SUM_GAME);
      break;
    case H_SUM_GAME_ROC:   // hk_sum_game_roc: Amerks 2-1 HFD after the 2nd, shots 24-17
      s = hkLiveState(2, 1, "HFD", HK_HFD, "2ND", "");
      s.brk = true;
      s.sogKnown = true;
      s.sogUs = 24;
      s.sogOpp = 17;
      hkPeriodSummary(f, t, s, true);
      break;
    case H_SHOOTOUT:
      s = hkLiveState(2, 2, "SEA", HK_SEA, "SO", "");
      s.so = true;
      s.soUs = 1;
      s.soOpp = 0;
      hkLive(f, t, s, HkLine::Clock, "", 0);
      break;
    case H_OT:
      s = hkLiveState(2, 2, "HFD", HK_HFD, "OT", "3:21");
      s.sogKnown = true;
      s.sogUs = 31;
      s.sogOpp = 29;
      hkLive(f, t, s, HkLine::Clock, "", 0);
      break;
    case H_SCORER:
    case H_SCORER_LONG:
      s = hkLiveState(4, 2, "SEA", HK_SEA, "2ND", "8:42");
      hkScorerText(step.sample == H_SCORER ? "THOMPSON" : "SAMUELSSON", buf, sizeof buf);
      hkLive(f, t, s, HkLine::Alt, buf, COLOR_SGOLD);
      break;
    case H_OPP_GOAL:
      s = hkLiveState(3, 3, "SEA", HK_SEA, "2ND", "8:42");
      snprintf(buf, sizeof buf, "%s GOAL", s.oppAbbr);
      hkLive(f, t, s, HkLine::Alt, buf, COLOR_GRAY);
      break;
    case H_FINAL_A:
      hkFinal(f, t, hkFinalSample(4, 3, "SEA", HK_SEA, "15-9-3", "OT"), HkFinalLine::Status);
      break;
    case H_FINAL_W:
      hkFinal(f, t, hkFinalSample(4, 3, "SEA", HK_SEA, "15-9-3", "OT"), HkFinalLine::Record);
      break;
    case H_FINAL_L:
      hkFinal(f, t, hkFinalSample(1, 4, "HFD", HK_HFD, "12-7-3", ""), HkFinalLine::Record);
      break;
    case H_FINAL_OTL:
      hkFinal(f, t, hkFinalSample(2, 3, "SEA", HK_SEA, "14-10-4", "OT"), HkFinalLine::Record);
      break;
    case H_NEXT_SABRES:   // 1 day 1 h to go
      hkNext(f, t, hkNextSample("SEA", HK_SEA, false, 86400 + 3600, "SUN 12/6", "8:00 PM"), now, HkNextLine::Day);
      break;
    case H_NEXT_WORST:
      hkNext(f, t, hkNextSample("MTL", HK_MTL, false, 12 * 86400 + 5000, "WED 12/16", "7:00 PM"), now, HkNextLine::Day);
      break;
    case H_NEXT_AWAY:
      hkNext(f, t, hkNextSample("HFD", HK_HFD, false, 6 * 86400 + 5000, "FRI 12/11", "7:00 PM"), now,
             HkNextLine::HomeAway);
      break;
    case H_NEXT_HOME:   // 3:22:10 to go
      hkNext(f, t, hkNextSample("BEL", HK_BEL, true, 3 * 3600 + 22 * 60 + 10, "FRI 12/11", "7:00 PM"), now,
             HkNextLine::HomeAway);
      break;
    case H_GAMEDAY:   // 5:14:09 to go
      hkNext(f, t, hkNextSample("SEA", HK_SEA, false, 5 * 3600 + 14 * 60 + 9, "SUN 12/6", "8:00 PM"), now,
             HkNextLine::GameDay);
      break;
    case H_AT_GAME:
      s = hkLiveState(0, 0, "BEL", HK_BEL, "", "");
      s.home = true;
      hkAtGame(f, t, s);
      break;
    case H_AWAY_NOFEED:
      s = hkLiveState(0, 0, "HFD", HK_HFD, "", "");
      s.home = false;
      hkAtGame(f, t, s);
      break;
    case H_CLOCK_SABRES:
    case H_CLOCK_AMERKS:   // 7:42 PM
      hkClockCard(f, t, 19, 42);
      break;
    default: break;
  }
}
