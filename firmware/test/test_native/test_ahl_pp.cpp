// Host tests: the Amerks inferred power play (model/ahl_pp.h, SPEC 5.2) and the `ppc` parse (registered from test_main.cpp).
#include <ArduinoJson.h>
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include "config.h"
#include "model/ahl_pp.h"
#include "model/hockey_state.h"

namespace {

// A live Amerks away sample: AT HFD, 2ND 14:07, counts 6/5 opportunities, 0/1 PP goals (the 1029424 LIVE fixture's).
HockeyState roc(int us = 6, int opp = 5, int usG = 0, int oppG = 1, const char *per = "2ND", const char *clock = "14:07") {
  HockeyState s;
  s.valid = true;
  s.state = GameState::In;
  s.detail = true;
  s.home = false;
  snprintf(s.oppAbbr, sizeof s.oppAbbr, "HFD");
  snprintf(s.per, sizeof s.per, "%s", per);
  snprintf(s.clock, sizeof s.clock, "%s", clock);
  s.ppcKnown = true;
  s.ppcUs = us;
  s.ppcOpp = opp;
  s.ppcUsGoals = usG;
  s.ppcOppGoals = oppG;
  return s;
}

#define STEP(tr, s, ms, want) TEST_ASSERT_EQUAL_MESSAGE((int)(want), (int)(tr).step((s), (ms)), #s " @ " #ms)

}  // namespace

static void test_ahl_pp_first_sample_baselines_silently() {
  AhlPpTracker t;   // a fresh tracker: the first sample after a reboot
  STEP(t, roc(9, 2), 1000, PpSide::None);   // counts already above zero: never a power play from a baseline
  STEP(t, roc(9, 2), 2000, PpSide::None);   // the same data again: still nothing
  TEST_ASSERT_EQUAL((int)PpSide::None, (int)t.side());
}

static void test_ahl_pp_start_us_and_opp() {
  AhlPpTracker t;
  STEP(t, roc(), 0, PpSide::None);
  STEP(t, roc(7, 5), 20000, PpSide::Us);   // our opportunities rose: POWER PLAY
  STEP(t, roc(7, 5), 40000, PpSide::Us);   // repeats keep it
  AhlPpTracker k;
  STEP(k, roc(), 0, PpSide::None);
  STEP(k, roc(6, 6), 20000, PpSide::Opp);   // theirs rose: PEN KILL
  STEP(k, roc(6, 6), 21000, PpSide::Opp);
}

static void test_ahl_pp_both_rise_is_coincidental() {
  AhlPpTracker t;
  STEP(t, roc(), 0, PpSide::None);
  STEP(t, roc(7, 6), 20000, PpSide::None);   // both in one sample: coincidental minors / even strength
  STEP(t, roc(7, 6), 40000, PpSide::None);   // re-baselined: the same counts do not start one later
  STEP(t, roc(8, 6), 60000, PpSide::Us);     // a later rise from the new baseline does
}

static void test_ahl_pp_other_side_rise_ends_it() {
  AhlPpTracker t;
  STEP(t, roc(), 0, PpSide::None);
  STEP(t, roc(7, 5), 20000, PpSide::Us);
  STEP(t, roc(7, 6), 40000, PpSide::None);   // (b) they get one too: 4-on-4, no PK started
  STEP(t, roc(7, 6), 60000, PpSide::None);
  AhlPpTracker k;
  STEP(k, roc(), 0, PpSide::None);
  STEP(k, roc(6, 6), 20000, PpSide::Opp);
  STEP(k, roc(7, 6), 40000, PpSide::None);   // (b) for a PEN KILL
  STEP(k, roc(7, 6), 41000, PpSide::None);
}

static void test_ahl_pp_pp_goal_ends_shorthanded_goal_does_not() {
  AhlPpTracker t;
  STEP(t, roc(), 0, PpSide::None);
  STEP(t, roc(7, 5), 20000, PpSide::Us);
  HockeyState sh = roc(7, 5);
  sh.oppScore = 1;   // a shorthanded goal against: the PP-goal counts do not move
  STEP(t, sh, 40000, PpSide::Us);
  STEP(t, roc(7, 5, 1, 1), 60000, PpSide::None);   // (a) our PP goal
  AhlPpTracker k;
  STEP(k, roc(), 0, PpSide::None);
  STEP(k, roc(6, 6), 20000, PpSide::Opp);
  STEP(k, roc(6, 6, 1, 1), 40000, PpSide::Opp);   // our PP-goal count moving (a correction) does not end their PP
  STEP(k, roc(6, 6, 1, 2), 60000, PpSide::None);  // (a) their PP goal
}

static void test_ahl_pp_opportunity_and_pp_goal_in_one_sample_never_starts() {
  AhlPpTracker t;
  STEP(t, roc(), 0, PpSide::None);
  STEP(t, roc(7, 5, 1, 1), 20000, PpSide::None);   // the PP was over (scored on) before we saw it
  STEP(t, roc(7, 5, 1, 1), 40000, PpSide::None);
}

static void test_ahl_pp_two_minutes_of_game_clock() {
  TEST_ASSERT_EQUAL(120, AHL_PP_GAME_S);
  AhlPpTracker t;
  STEP(t, roc(6, 5, 0, 1, "2ND", "15:00"), 0, PpSide::None);
  STEP(t, roc(7, 5, 0, 1, "2ND", "14:07"), 20000, PpSide::Us);     // trigger sample's clock 14:07
  STEP(t, roc(7, 5, 0, 1, "2ND", "12:08"), 40000, PpSide::Us);     // 1:59 elapsed
  STEP(t, roc(7, 5, 0, 1, "2ND", "12:07"), 60000, PpSide::None);   // (c) 2:00 elapsed
  // An unknown clock (trigger or now) never ends it by game clock: the wall-time limit does.
  AhlPpTracker k;
  STEP(k, roc(6, 5, 0, 1, "2ND", ""), 0, PpSide::None);
  STEP(k, roc(7, 5, 0, 1, "2ND", ""), 20000, PpSide::Us);
  STEP(k, roc(7, 5, 0, 1, "2ND", "1:00"), 40000, PpSide::Us);
  STEP(k, roc(7, 5, 0, 1, "2ND", "0:00"), 60000, PpSide::Us);
}

static void test_ahl_pp_wall_time_limit() {
  TEST_ASSERT_EQUAL_UINT32(210000, AHL_PP_WALL_MS);
  AhlPpTracker t;
  STEP(t, roc(), 1000, PpSide::None);
  STEP(t, roc(7, 5), 5000, PpSide::Us);
  STEP(t, roc(7, 5), 5000 + AHL_PP_WALL_MS - 1, PpSide::Us);
  STEP(t, roc(7, 5), 5000 + AHL_PP_WALL_MS, PpSide::None);   // (e) 3.5 min of a frozen clock
  STEP(t, roc(7, 5), 5000 + 2 * AHL_PP_WALL_MS, PpSide::None);
  // Across the millis() wrap.
  AhlPpTracker w;
  const uint32_t t0 = 0xFFFFFF00u;
  STEP(w, roc(), t0, PpSide::None);
  STEP(w, roc(7, 5), t0 + 100, PpSide::Us);
  STEP(w, roc(7, 5), t0 + 100 + 1000, PpSide::Us);   // wrapped past 0
  STEP(w, roc(7, 5), t0 + 100 + AHL_PP_WALL_MS, PpSide::None);
}

static void test_ahl_pp_same_side_again_restarts_its_limits() {
  AhlPpTracker t;
  STEP(t, roc(6, 5, 0, 1, "2ND", "15:00"), 0, PpSide::None);
  STEP(t, roc(7, 5, 0, 1, "2ND", "15:00"), 1000, PpSide::Us);
  STEP(t, roc(8, 5, 0, 1, "2ND", "14:00"), 100000, PpSide::Us);   // a second minor on them: its own 2:00 from here
  STEP(t, roc(8, 5, 0, 1, "2ND", "12:30"), 200000, PpSide::Us);   // 2:30 from the first trigger, 1:30 from this one
  STEP(t, roc(8, 5, 0, 1, "2ND", "12:00"), 210000, PpSide::None);
}

static void test_ahl_pp_period_change_ends_and_baselines() {
  AhlPpTracker t;
  STEP(t, roc(6, 5, 0, 1, "2ND", "1:00"), 0, PpSide::None);
  STEP(t, roc(7, 5, 0, 1, "2ND", "0:50"), 20000, PpSide::Us);
  STEP(t, roc(7, 5, 0, 1, "3RD", "20:00"), 40000, PpSide::None);   // (d)
  // A rise seen first in the new period's first sample is a baseline, never a trigger.
  AhlPpTracker k;
  STEP(k, roc(6, 5, 0, 1, "2ND", "1:00"), 0, PpSide::None);
  STEP(k, roc(6, 7, 0, 1, "3RD", "20:00"), 20000, PpSide::None);
  STEP(k, roc(6, 8, 0, 1, "3RD", "19:00"), 40000, PpSide::Opp);
}

static void test_ahl_pp_leaving_live_play_ends_it() {
  // (f) a break, the final, a shootout, no counts, no live detail: over, and the next live sample is a baseline.
  for (int i = 0; i < 5; i++) {
    AhlPpTracker t;
    STEP(t, roc(), 0, PpSide::None);
    STEP(t, roc(7, 5), 20000, PpSide::Us);
    HockeyState off = roc(7, 5);
    if (i == 0) off.brk = true;
    if (i == 1) off.state = GameState::Post;
    if (i == 2) snprintf(off.per, sizeof off.per, "SO");
    if (i == 3) off.ppcKnown = false;
    if (i == 4) off.detail = false;
    char msg[16];
    snprintf(msg, sizeof msg, "case %d", i);
    TEST_ASSERT_EQUAL_MESSAGE((int)PpSide::None, (int)t.step(off, 40000), msg);
    TEST_ASSERT_EQUAL_MESSAGE((int)PpSide::None, (int)t.step(roc(8, 5), 60000), msg);   // back: baseline only
    TEST_ASSERT_EQUAL_MESSAGE((int)PpSide::Us, (int)t.step(roc(9, 5), 80000), msg);
  }
  // ppc null -> present with higher counts: a baseline.
  AhlPpTracker n;
  HockeyState none = roc();
  none.ppcKnown = false;
  STEP(n, none, 0, PpSide::None);
  STEP(n, roc(7, 5), 20000, PpSide::None);
  // An invalid (never parsed) block is not live either.
  AhlPpTracker v;
  STEP(v, HockeyState(), 0, PpSide::None);
}

static void test_ahl_pp_new_game_baselines() {
  AhlPpTracker t;
  STEP(t, roc(), 0, PpSide::None);
  STEP(t, roc(7, 5), 20000, PpSide::Us);
  HockeyState other = roc(8, 5);
  snprintf(other.oppAbbr, sizeof other.oppAbbr, "BEL");
  STEP(t, other, 40000, PpSide::None);   // another opponent: a new game, baseline only
  HockeyState home = roc(9, 5);
  snprintf(home.oppAbbr, sizeof home.oppAbbr, "BEL");
  home.home = true;
  STEP(t, home, 60000, PpSide::None);    // home / away flipped: another game too
}

static void test_ahl_pp_decreases_rebaseline() {
  AhlPpTracker t;
  STEP(t, roc(), 0, PpSide::None);
  STEP(t, roc(5, 5), 20000, PpSide::None);   // our count corrected down: ignored, re-baselined
  STEP(t, roc(6, 5), 40000, PpSide::Us);     // a rise from the corrected baseline starts one
  STEP(t, roc(6, 5, 0, 0), 60000, PpSide::Us);   // their PP goals corrected down: still our power play
  STEP(t, roc(5, 5, 0, 0), 80000, PpSide::None);   // our own opportunity withdrawn: over
  AhlPpTracker k;
  STEP(k, roc(), 0, PpSide::None);
  STEP(k, roc(7, 4), 20000, PpSide::None);   // a rise and a decrease in one sample: only the re-baseline
  STEP(k, roc(7, 4), 40000, PpSide::None);
}

static void test_ahl_pp_parse_ppc() {
  JsonDocument doc;
  HockeyState s;
  TEST_ASSERT_FALSE(deserializeJson(doc, R"({"state":"in","ppc":{"us":6,"opp":5,"usGoals":0,"oppGoals":1}})"));
  TEST_ASSERT_TRUE(parseHockeyObject(doc.as<JsonObjectConst>(), s));
  TEST_ASSERT_TRUE(s.ppcKnown);
  TEST_ASSERT_EQUAL(6, s.ppcUs);
  TEST_ASSERT_EQUAL(5, s.ppcOpp);
  TEST_ASSERT_EQUAL(0, s.ppcUsGoals);
  TEST_ASSERT_EQUAL(1, s.ppcOppGoals);
  const char *bad[] = {R"({"state":"in"})",
                       R"({"state":"in","ppc":null})",
                       R"({"state":"in","ppc":[6,5,0,1]})",
                       R"({"state":"in","ppc":{"us":6,"opp":5,"usGoals":0}})",
                       R"({"state":"in","ppc":{"us":"6","opp":5,"usGoals":0,"oppGoals":1}})",
                       R"({"state":"in","ppc":{"us":6,"opp":5.5,"usGoals":0,"oppGoals":1}})",
                       R"({"state":"in","ppc":{"us":6,"opp":5,"usGoals":-1,"oppGoals":1}})",
                       R"({"state":"in","ppc":{"us":6,"opp":5,"usGoals":0,"oppGoals":null}})"};
  for (const char *j : bad) {
    HockeyState b;
    TEST_ASSERT_FALSE(deserializeJson(doc, j));
    TEST_ASSERT_TRUE_MESSAGE(parseHockeyObject(doc.as<JsonObjectConst>(), b), j);
    TEST_ASSERT_FALSE_MESSAGE(b.ppcKnown, j);
    TEST_ASSERT_EQUAL_MESSAGE(0, b.ppcUs + b.ppcOpp + b.ppcUsGoals + b.ppcOppGoals, j);
  }
}

void runAhlPpTests() {
  RUN_TEST(test_ahl_pp_first_sample_baselines_silently);
  RUN_TEST(test_ahl_pp_start_us_and_opp);
  RUN_TEST(test_ahl_pp_both_rise_is_coincidental);
  RUN_TEST(test_ahl_pp_other_side_rise_ends_it);
  RUN_TEST(test_ahl_pp_pp_goal_ends_shorthanded_goal_does_not);
  RUN_TEST(test_ahl_pp_opportunity_and_pp_goal_in_one_sample_never_starts);
  RUN_TEST(test_ahl_pp_two_minutes_of_game_clock);
  RUN_TEST(test_ahl_pp_wall_time_limit);
  RUN_TEST(test_ahl_pp_same_side_again_restarts_its_limits);
  RUN_TEST(test_ahl_pp_period_change_ends_and_baselines);
  RUN_TEST(test_ahl_pp_leaving_live_play_ends_it);
  RUN_TEST(test_ahl_pp_new_game_baselines);
  RUN_TEST(test_ahl_pp_decreases_rebaseline);
  RUN_TEST(test_ahl_pp_parse_ppc);
}
