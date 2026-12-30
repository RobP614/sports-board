// Host tests: a board that has run for weeks (registered from test_main.cpp). millis() passes 2^31 after 24.9 days and
// starts again at 0 after 49.7; nothing may change at either point, nor when an old stamp comes round again.
#include <stdio.h>
#include <string.h>
#include <string>
#include <unity.h>

#include "config.h"
#include "model/address_timer.h"
#include "model/ahl_pp.h"
#include "model/block_guard.h"
#include "model/boot_button.h"
#include "model/brightness.h"
#include "model/director.h"
#include "model/due.h"
#include "model/event_queue.h"
#include "model/mock_query.h"
#include "model/ota_policy.h"
#include "model/panel_reinit.h"
#include "model/phase.h"
#include "model/soak_stats.h"
#include "model/unfeatured_restart.h"
#include "model/wifi_watch.h"
#include "render/cards.h"

namespace {

constexpr Team CHI = Team::NhlChi;
constexpr int64_t NOW = 1796605200;   // Sunday 2026-12-06, 8:00 PM Eastern
constexpr uint32_t DAY_MS = 86400000;
constexpr uint32_t HALF = 0x80000000u;   // 24.9 days; the other point is 0 (49.7 days)

template <size_t N>
void put(char (&dst)[N], const char *s) {
  snprintf(dst, N, "%s", s);
}

void test_due() {
  Due d;
  TEST_ASSERT_TRUE(d.due(0));   // new: due
  // "Now" is now on any day, not only on the first 24.9.
  for (uint32_t day : {0u, 1u, 24u, 25u, 40u, 49u}) {
    d.after(day * DAY_MS, 1000);
    TEST_ASSERT_FALSE(d.due(day * DAY_MS));
    d.now();
    TEST_ASSERT_TRUE(d.due(day * DAY_MS + 5));
    TEST_ASSERT_EQUAL_UINT32(0, d.leftMs(day * DAY_MS + 5));
  }
  // A wait across both points.
  for (uint32_t at : {HALF, 0u}) {
    d.after(at - 10000, 30000);
    TEST_ASSERT_FALSE(d.due(at - 1));
    TEST_ASSERT_FALSE(d.due(at + 19999));
    TEST_ASSERT_EQUAL_UINT32(1, d.leftMs(at + 19999));
    TEST_ASSERT_TRUE(d.due(at + 20000));
  }
  // The longest wait the relay can ask for.
  d.after(1000, 21600 * 1000u);
  TEST_ASSERT_FALSE(d.due(21600 * 1000u));
  TEST_ASSERT_TRUE(d.due(21600 * 1000u + 1000));
  // Nobody acts on it for weeks: still due.
  d.after(0, 1000);
  TEST_ASSERT_TRUE(d.due(1000));
  for (uint32_t day : {24u, 25u, 49u}) TEST_ASSERT_TRUE(d.due(day * DAY_MS));
  TEST_ASSERT_TRUE(d.due(500));
}

void test_elapsed() {
  TEST_ASSERT_EQUAL_UINT32(20, elapsedMs(10, 0xFFFFFFF6u));
  TEST_ASSERT_EQUAL_UINT32(0, elapsedMs(1000, 1003));                 // stamped by another task a moment later
  TEST_ASSERT_EQUAL_UINT32(0, elapsedMs(0xFFFFFFFFu, 2));
  TEST_ASSERT_EQUAL_UINT32(40 * DAY_MS, elapsedMs(40 * DAY_MS, 0));
  uint32_t since = 5000;
  TEST_ASSERT_FALSE(olderThan(since, 125000, 120000));
  uint32_t t = 125001;
  for (int i = 0; i < 120; i++, t += DAY_MS / 2) TEST_ASSERT_TRUE(olderThan(since, t, 120000));   // 60 days
}

// The relay task stamps its data and its blocking calls with a millis() read after the loop's own.
void test_stamps_of_the_other_task() {
  BlockGuard g;
  g.enter(0, 5001);
  TEST_ASSERT_EQUAL(-1, g.overdue(5000, WDT_BLOCKING_MAX_MS));   // this would restart the board
  TEST_ASSERT_EQUAL(0, g.overdue(5002 + WDT_BLOCKING_MAX_MS, WDT_BLOCKING_MAX_MS));

  static KeptBoard k;
  k = KeptBoard();
  HockeyState &s = k.b.add(CHI)->hk;
  s.valid = s.detail = true;
  s.state = GameState::In;
  k.freshMs[0] = 5001;
  PhaseTracker p;
  p.update(k, NOW, 5000);
  TEST_ASSERT_FALSE(p.view(CHI).stale);
}

// ------------------------------------------------------------------ one hour of a board at any uptime
struct IdStore : TeamEventIdStore {
  char id[TEAM_COUNT][EVENT_ID_LEN] = {};
  void load(Team t, char *out, size_t n) override { snprintf(out, n, "%s", id[(int)t]); }
  void save(Team t, const char *v) override { put(id[(int)t], v); }
};

void block(KeptBoard &k, Team t, int us, int opp, bool brk, uint32_t ms) {
  TeamBlock &b = *k.b.add(t);
  HockeyState &s = b.hk;
  s.valid = s.detail = true;
  s.state = GameState::In;
  s.usScore = us;
  s.oppScore = opp;
  s.brk = brk;
  put(s.oppAbbr, t == CHI ? "STL" : "HFD");
  put(s.per, "2ND");
  put(s.clock, "8:42");
  put(s.src, isLeague(t, League::Ahl) ? "ht" : "nhl");
  if (us) {
    snprintf(s.eventId, sizeof s.eventId, "%d-%d", (int)t, us);
    put(s.eventType, "GOAL");
  }
  b.start = NOW - 3600;
  k.freshMs[&b - k.b.blocks] = ms ? ms : 1;
}

// Everything the loop runs, for six minutes from `t0`: what happened when, relative to the start.
std::string sixMinutes(uint32_t t0) {
  static KeptBoard k;
  IdStore st;
  EventQueue q(&st);
  PhaseTracker p;
  Director d;
  AltTracker alt;
  SlotClock slot;
  UnfeaturedRestart gate;
  BrightnessFader fader;
  BrightnessPreview preview;
  AddressTimer address;
  BootButton boot;
  WifiWatch wifi;
  RollbackGate rollback;
  LoopGapTracker gaps;
  Due poll;
  uint32_t reinit = t0;
  q.begin({CHI, Team::Amerks});
  fader.begin(30);
  rollback.begin(t0, true, false);
  k = KeptBoard();
  std::string log, last;
  char line[240];
  for (uint32_t el = 0; el < 360000; el += 50) {
    const uint32_t ms = t0 + el;
    const int step = (int)(el / 10000);   // a poll every 10 s
    if (poll.due(ms)) {
      poll.after(ms, 10000);
      const bool quiet = step >= 24 && step < 27;   // no reply for 30 s
      if (!quiet) {
        k = KeptBoard();
        block(k, CHI, step >= 3 ? step >= 20 ? 2 : 1 : 0, step >= 8 ? 1 : 0, step >= 14 && step < 17, ms);
        block(k, Team::Amerks, step >= 3 ? 1 : 0, 0, false, ms);
        HockeyState &a = k.b.find(Team::Amerks)->hk;
        a.ppcKnown = true;
        a.ppcUs = step >= 6 ? 1 : 0;
      }
      k.freshMs[0] = step < 12 ? ms : t0 + 115000;   // the first team is not refreshed any more
      if (!k.freshMs[0]) k.freshMs[0] = 1;
    }
    p.update(k, NOW + el / 1000, ms);
    const Card &c = d.tick(p, k.b.list(), NOW + el / 1000, ms);
    const uint64_t featured = teamBit(d.featured());
    q.onBoard(k, featured, ms, false);
    q.update(featured, ms);
    Team held = Team::None;
    const bool holding = q.holdActive(ms, held);
    if (gate.update(q.lastEnd(), q.active(), holding, q.queuedCount())) d.restartAtFeatured();
    alt.update(k, q.lastEnd(), ms);
    slot.update(c, p.view(c.team).brk, ms);
    if (el == 40000) preview.set(80, ms);
    if (el == 60000) address.press();
    uint8_t level = 0;
    const bool pre = preview.active(ms, level);
    fader.update(el < 80000 ? 30 : 81, ms);
    const BootButton::Event ev = boot.update(el >= 100000 && el < 100500, ms);
    const WifiAction wa = wifiWatchStep(wifi, el < 150000 || el > 300000, true, ms);
    const bool due = panelReinitDue(ms, reinit, q.active(), false);
    if (due) reinit = ms;
    if (el == 5000) rollback.screenPresented();
    if (el == 90000) rollback.goodPoll();
    const RollbackGate::Action ra = rollback.update(ms);
    gaps.note(ms);
    const AnimPos pos = q.position(ms);
    snprintf(line, sizeof line, "card %d/%d at %u, anim %d/%d/%d/%d, queued %d, stale %d, opp %d scorer %d pp %d, slot %u, preview %d fade %d address %d, boot %d wifi %d panel %d gate %d",
             (int)c.kind, (int)c.team, (unsigned)(d.cardStartMs() - t0), pos.active, (int)pos.team, pos.frame, pos.tail,
             q.queuedCount(), p.view(CHI).stale, alt.oppGoal(CHI, ms), alt.scorer(CHI, ms), (int)alt.inferredPp(Team::Amerks),
             (unsigned)(slot.startMs() - t0), pre, fader.value(), address.update(q.active(), ms), (int)ev, (int)wa, due, (int)ra);
    if (last != line) log += std::to_string(el) + ": " + line + "\n";
    last = line;
  }
  return log + "gap " + std::to_string(gaps.maxGapMs());
}

void test_six_minutes_at_any_uptime() {
  const std::string want = sixMinutes(100000);
  TEST_ASSERT_TRUE(want.size() > 5000);
  TEST_ASSERT_TRUE(want.find("stale 1") != std::string::npos && want.find("scorer 1") != std::string::npos);
  for (uint32_t at : {HALF, 0u})
    for (uint32_t before : {0u, 50u, 30000u, 90000u, 200000u, 359000u}) {
      const std::string got = sixMinutes(at - before);
      size_t i = 0;
      while (i < got.size() && i < want.size() && got[i] == want[i]) i++;
      i = i ? got.rfind('\n', i - 1) + 1 : 0;   // the first line that differs
      const std::string g = got.substr(i, got.find('\n', i) - i);
      const std::string w = i < want.size() ? want.substr(i, want.find('\n', i) - i) : "";
      TEST_ASSERT_EQUAL_STRING_MESSAGE(w.c_str(), g.c_str(), std::to_string(at - before).c_str());
    }
}

// ------------------------------------------------------------------ nothing comes back after 49.7 days
// The clock and the queue run on, one look a minute, until millis() is back at the end of the last animation.
void test_old_animation_end_does_not_come_back() {
  static KeptBoard k;
  k = KeptBoard();
  BillsState &b = k.b.add(Team::Bills)->nfl;
  b.valid = true;
  b.state = GameState::In;
  block(k, CHI, 1, 0, false, 1);
  EventQueue q;
  AltTracker alt;
  q.playDirect(AnimId::HockeyGoal, 1000, 0, CHI);
  uint32_t t = 1000;
  while (q.active()) {
    q.update(0, t += 50);
    alt.update(k, q.lastEnd(), t);
  }
  const uint32_t end = q.lastEnd().endMs;
  TEST_ASSERT_TRUE(alt.scorer(CHI, end + 1000));
  k.b.find(CHI)->hk.oppScore = 1;
  alt.update(k, q.lastEnd(), end + 1000);
  TEST_ASSERT_TRUE(alt.oppGoal(CHI, end + 2000));
  for (uint64_t ms = end + 2000; ms < 0x100000000ull + end; ms += 60000) {
    q.update(0, (uint32_t)ms);
    alt.update(k, q.lastEnd(), (uint32_t)ms);
  }
  q.update(0, end + 1500);
  alt.update(k, q.lastEnd(), end + 1500);
  TEST_ASSERT_FALSE(alt.scorer(CHI, end + 1500));
  TEST_ASSERT_FALSE(alt.oppGoal(CHI, end + 1500));

  // The unfeatured field goal's 5 s hold: over for good.
  EventQueue f;
  put(b.eventType, "FG");
  put(b.eventId, "1");
  f.onBoard(k, 0, 1000, false);   // primes
  put(b.eventId, "2");
  f.onBoard(k, 0, t = 2000, false);
  TEST_ASSERT_TRUE(f.active());
  while (f.active()) f.update(0, t += 50);
  Team held;
  TEST_ASSERT_TRUE(f.holdActive(t, held));
  for (uint64_t ms = t; ms < 0x100000000ull + t; ms += 60000) f.update(0, (uint32_t)ms);
  f.update(0, t + 100);
  TEST_ASSERT_FALSE(f.holdActive(t + 100, held));
}

// A live game whose data stopped (the relay is away): stale stays stale.
void test_stale_game_stays_stale() {
  static KeptBoard k;
  k = KeptBoard();
  block(k, CHI, 1, 0, false, 1000);
  PhaseTracker p;
  p.update(k, NOW, 1000);
  TEST_ASSERT_FALSE(p.view(CHI).stale);
  for (uint64_t ms = 1000 + LIVE_STALE_MS + 1; ms < 0x100000000ull + 200000; ms += 60000) {
    p.update(k, NOW, (uint32_t)ms);
    TEST_ASSERT_TRUE(p.view(CHI).stale);
  }
  k.freshMs[0] = 300000;
  p.update(k, NOW, 300000);
  TEST_ASSERT_FALSE(p.view(CHI).stale);
}

}  // namespace

void runLongUptimeTests() {
  RUN_TEST(test_due);
  RUN_TEST(test_elapsed);
  RUN_TEST(test_stamps_of_the_other_task);
  RUN_TEST(test_six_minutes_at_any_uptime);
  RUN_TEST(test_old_animation_end_does_not_come_back);
  RUN_TEST(test_stale_game_stays_stale);
}
