// Host tests: any list of up to six teams (registered from test_main.cpp). The /v2 reply, the merge under a changing list,
// two picked teams in one game, goals that are taken back, 4-6 live games, and the drawing of every catalog team.
#include <stdio.h>
#include <string.h>
#include <string>
#include <unity.h>

#include "../gen/expected_anims.h"
#include "../gen/expected_frames.h"
#include "../gen/expected_teams.h"
#include "../gen/v2_cases.h"
#include "config.h"
#include "gen/hockey_anims_gen.h"
#include "model/director.h"
#include "model/evening.h"
#include "model/event_queue.h"
#include "model/final_hold.h"
#include "model/ota_policy.h"
#include "model/phase.h"
#include "model/same_game.h"
#include "render/cards.h"
#include "render/hockey.h"
#include "render/screens.h"
#include "test_boards.h"

namespace {

constexpr Team CHI = Team::NhlChi, VGK = Team::NhlVgk, UTA = Team::NhlUta, LAK = Team::NhlLak, TBL = Team::NhlTbl,
               FLA = Team::NhlFla;
constexpr int64_t NOW = 1796605200;   // Sunday 2026-12-06, 8:00 PM Eastern
constexpr uint32_t SEA_BG = 0x99D9D9;

template <size_t N>
void put(char (&dst)[N], const char *s) {
  snprintf(dst, N, "%s", s);
}

HockeyState hk(GameState st, int us, int opp, const char *abbr, const char *event = "", const char *src = "nhl") {
  HockeyState s;
  s.valid = s.detail = true;
  s.state = st;
  s.usScore = us;
  s.oppScore = opp;
  put(s.oppAbbr, abbr);
  put(s.per, "2ND");
  put(s.clock, "8:42");
  put(s.eventId, event);
  put(s.eventType, event[0] ? (st == GameState::Post ? "WIN" : "GOAL") : "");
  put(s.src, src);
  return s;
}

HockeyState hkNextGame(int64_t start, const char *abbr) {
  HockeyState s = hk(GameState::None, 0, 0, "");
  s.hasNext = true;
  s.nextStart = start;
  put(s.nextAbbr, abbr);
  return s;
}

TeamBlock &add(KeptBoard &k, Team t, const HockeyState &s, const char *gid = "", int64_t start = 0) {
  TeamBlock &b = *k.b.add(t);
  b.hk = s;
  put(b.gid, gid);
  b.start = start;
  k.freshMs[&b - k.b.blocks] = 1000;
  return b;
}

struct Store : TeamEventIdStore {
  char id[TEAM_COUNT][EVENT_ID_LEN] = {};
  int saves = 0;
  void load(Team t, char *out, size_t n) override { snprintf(out, n, "%s", id[(int)t]); }
  void save(Team t, const char *v) override {
    put(id[(int)t], v);
    saves++;
  }
};

bool parse(const char *json, BoardState &b) { return parseBoardV2(json, strlen(json), b); }

// ------------------------------------------------------------------ the reply
void test_v2_no_teams() {
  static BoardState b;
  b.add(CHI);
  TEST_ASSERT_TRUE(parse(R"({"v":2,"ts":1796605200,"poll":300,"stale":false,"teams":[]})", b));
  TEST_ASSERT_EQUAL(0, b.n);
  TEST_ASSERT_EQUAL(300, b.poll);
  TEST_ASSERT_TRUE(b.ts == NOW);
  TEST_ASSERT_FALSE(b.anyValid());
}

void test_v2_refuses_other_bodies() {
  static BoardState b;
  b.add(CHI);
  b.poll = 77;
  for (const char *bad : {"", "{", "[]", "null", R"({"v":2})", R"({"v":2,"teams":{}})", R"({"v":1,"teams":[]})", R"({"teams":[]})",
                          R"({"v":"2","teams":[]})", R"({"error":"unknown team"})"}) {
    TEST_ASSERT_FALSE_MESSAGE(parse(bad, b), bad);
    TEST_ASSERT_EQUAL_MESSAGE(1, b.n, bad);   // untouched
    TEST_ASSERT_EQUAL_MESSAGE(77, b.poll, bad);
  }
  TEST_ASSERT_FALSE(parseBoardV2(nullptr, 0, b));
}

void test_v2_one_team() {
  static BoardState b;
  TEST_ASSERT_TRUE(parse(
      R"({"v":2,"ts":5,"poll":10,"stale":true,"teams":[{"id":"nhl.chi","league":"nhl","gid":"nhl:2026020631","start":1796605200,)"
      R"("state":"in","detail":true,"home":true,"us":{"score":1,"rec":"9-9-9"},"opp":{"abbr":"VGK","score":2,"bg":"3C505A"},)"
      R"("per":"3RD","clock":"1:02","event":{"id":"2026020631-364","type":"GOAL","who":"BEDARD"},"poll":10,"src":"nhl",)"
      R"("next":{"gid":"nhl:2026020640","start":1796778000,"home":false,"abbr":"STL","bg":"002F87"}}]})",
      b));
  TEST_ASSERT_EQUAL(1, b.n);
  TEST_ASSERT_TRUE(b.stale);
  const TeamBlock &t = b.blocks[0];
  TEST_ASSERT_TRUE(t.team == CHI);
  TEST_ASSERT_EQUAL_STRING("nhl:2026020631", t.gid);
  TEST_ASSERT_EQUAL_STRING("nhl:2026020640", t.nextGid);
  TEST_ASSERT_TRUE(t.start == NOW);
  TEST_ASSERT_TRUE(t.nextStart() == 1796778000);
  TEST_ASSERT_TRUE(t.live());
  TEST_ASSERT_EQUAL_STRING("BEDARD", t.hk.who);
  TEST_ASSERT_EQUAL_STRING("VGK", t.hk.oppAbbr);
  // /v2 sends no day or time text: the board writes it, in its own zone.
  TEST_ASSERT_EQUAL_STRING("", t.hk.nextDay);
  localizeBoard(b);
  TEST_ASSERT_EQUAL_STRING("TUE 12/8", b.blocks[0].hk.nextDay);
  TEST_ASSERT_EQUAL_STRING("8:00 PM", b.blocks[0].hk.nextTime);
}

// The relay's largest six-team reply (relay/test/v2.test.ts holds it under 4096 bytes).
void test_v2_six_teams_largest_reply() {
  static BoardState b;
  TEST_ASSERT_LESS_OR_EQUAL(4096, strlen(V2_six_teams));
  TEST_ASSERT_TRUE(parse(V2_six_teams, b));
  TEST_ASSERT_EQUAL(6, b.n);
  TEST_ASSERT_TRUE(b.list() == (TeamList{Team::Bills, Team::Amerks, Team::NhlCbj, VGK, Team::NhlWsh, Team::NhlWpg}));
  for (int i = 0; i < 6; i++) {
    const TeamBlock &t = b.blocks[i];
    TEST_ASSERT_TRUE_MESSAGE(t.valid() && t.stale() && t.state() == GameState::In, catalog(t.team).id);
    TEST_ASSERT_TRUE_MESSAGE(t.start == NOW, catalog(t.team).id);
  }
  const BillsState &n = billsOf(b);
  TEST_ASSERT_EQUAL(100, n.bufScore);
  TEST_ASSERT_EQUAL(100, n.oppScore);
  TEST_ASSERT_TRUE(n.nextKickoff == 1797210000);
  TEST_ASSERT_EQUAL_STRING("espn:401872971", b.blocks[0].gid);
  const HockeyState &w = hockeyOf(b, Team::NhlWpg);
  TEST_ASSERT_EQUAL_STRING("2026030417-1234", w.eventId);
  TEST_ASSERT_EQUAL_STRING("2ND", w.sumPer);
  TEST_ASSERT_TRUE(w.brk && w.sumGoalsKnown && w.sumSogKnown && !w.ppcKnown);
  TEST_ASSERT_TRUE(hockeyOf(b, Team::Amerks).ppcKnown);
}

// Six different teams as the relay's mock endpoint sends them: an NHL and an AHL game, the two sides of one game, a final,
// a coming game and the Bills.
void test_v2_mixed_reply() {
  static BoardState b;
  TEST_ASSERT_TRUE(parse(V2_mixed_evening, b));
  TEST_ASSERT_TRUE(b.list() == (TeamList{CHI, Team::Bills, Team::Sabres, Team::Amerks, Team::NhlSea, UTA}));
  TEST_ASSERT_TRUE(b.blocks[0].state() == GameState::Post);
  TEST_ASSERT_TRUE(b.blocks[0].hk.endTs == 1796445600);
  const BillsState &n = billsOf(b);
  TEST_ASSERT_TRUE(n.state == GameState::In);
  TEST_ASSERT_TRUE(n.poss == Poss::Opp);   // "OPP" / "US" in /v2
  TEST_ASSERT_EQUAL_STRING("TD", n.eventType);
  TEST_ASSERT_TRUE(b.blocks[5].state() == GameState::Pre);
  TEST_ASSERT_TRUE(sameGame(b.blocks[2], b.blocks[4]));    // Buffalo at Seattle, from both sides
  TEST_ASSERT_FALSE(sameGame(b.blocks[0], b.blocks[2]));
  TEST_ASSERT_TRUE(sharedGames(b, 4).current);
  TEST_ASSERT_FALSE(sharedGames(b, 2).current);
}

void test_v2_bad_blocks_are_skipped_alone() {
  static BoardState b;
  TEST_ASSERT_TRUE(parse(R"({"v":2,"teams":[{"id":"nhl.xxx","state":"in"},7,null,{"state":"in"},{"id":"nhl.chi","state":"bogus"},)"
                         R"({"id":"nhl.vgk","state":"none"},{"id":"nhl.vgk","state":"in"},{"id":"nfl.buf","state":"none"}]})",
                         b));
  TEST_ASSERT_TRUE(b.list() == (TeamList{VGK, Team::Bills}));
  TEST_ASSERT_TRUE(b.blocks[0].state() == GameState::None);   // the first of two wins
  TEST_ASSERT_TRUE(b.blocks[0].valid() && b.blocks[1].valid());
  // More teams than fit: the first six.
  char json[600] = R"({"v":2,"teams":[)";
  for (int i = 0; i < 8; i++) {
    const size_t len = strlen(json);
    snprintf(json + len, sizeof json - len, R"(%s{"id":"%s","state":"none"})", i ? "," : "", catalog((Team)i).id);
  }
  strcat(json, "]}");
  TEST_ASSERT_TRUE(parse(json, b));
  TEST_ASSERT_EQUAL(MAX_TEAMS, b.n);
  TEST_ASSERT_TRUE(b.blocks[5].team == (Team)5);
}

// ------------------------------------------------------------------ the list
void test_list_rules() {
  const TeamList l = {CHI, CHI, Team::None, VGK, UTA, LAK, TBL, FLA, Team::Sabres};   // repeats, unknown, too many
  TEST_ASSERT_EQUAL(6, l.n);
  TEST_ASSERT_TRUE(l.t[1] == VGK && l.t[5] == FLA);
  TEST_ASSERT_FALSE(l.has(Team::Sabres));
  TEST_ASSERT_TRUE(l != (TeamList{VGK, CHI, UTA, LAK, TBL, FLA}));   // the order counts
}

// The list changes: a team that leaves is dropped with its freshness, the others keep everything in their new place, a new
// one has no block until it is polled.
void test_merge_list_changes() {
  static KeptBoard k;
  k = KeptBoard();
  static BoardState r;
  TEST_ASSERT_TRUE(parse(V2_mixed_evening, r));
  const TeamList a = {CHI, Team::Bills, Team::Sabres};
  mergeBoard(k, r, a.t, a.n, 1000, NOW);
  TEST_ASSERT_TRUE(k.b.list() == a);   // the list decides, not the reply
  k.freshMs[1] = 2000;
  k.emptySinceMs[2] = 3000;
  const TeamList c = {Team::Sabres, LAK, CHI, Team::Bills};
  keepTeams(k, c.t, c.n);
  TEST_ASSERT_TRUE(k.b.list() == c);
  TEST_ASSERT_EQUAL(1, hockeyOf(k.b, Team::Sabres).usScore);
  TEST_ASSERT_EQUAL(6, hockeyOf(k.b, CHI).usScore);
  TEST_ASSERT_EQUAL(21, billsOf(k.b).bufScore);
  TEST_ASSERT_FALSE(k.b.blocks[1].valid());
  const uint32_t fresh[] = {1000, 0, 1000, 2000}, empty[] = {3000, 0, 0, 0};
  TEST_ASSERT_EQUAL_UINT32_ARRAY(fresh, k.freshMs, 4);
  TEST_ASSERT_EQUAL_UINT32_ARRAY(empty, k.emptySinceMs, 4);
  // A reply that was asked for with the old list: merged by id under the new one.
  mergeBoard(k, r, c.t, c.n, 5000, NOW);
  TEST_ASSERT_TRUE(k.b.list() == c);
  TEST_ASSERT_FALSE(k.b.blocks[1].valid());   // not in it
  TEST_ASSERT_EQUAL(5000, k.freshMs[0]);
  // Dropped and picked again: nothing is left of it.
  keepTeams(k, c.t, 2);
  keepTeams(k, c.t, 4);
  TEST_ASSERT_FALSE(k.b.find(CHI)->valid());
  TEST_ASSERT_EQUAL(0, k.freshMs[2]);
  keepTeams(k, nullptr, 0);
  TEST_ASSERT_EQUAL(0, k.b.n);
  mergeBoard(k, r, nullptr, 0, 6000, NOW);
  TEST_ASSERT_EQUAL(0, k.b.n);
}

void test_no_teams_shows_the_sports_board_clock() {
  static KeptBoard k;
  k = KeptBoard();
  PhaseTracker p;
  Director d;
  p.update(k, NOW, 1000);
  for (uint32_t ms = 1000; ms < 200000; ms += 500) {
    const Card c = d.tick(p, k.b.list(), NOW, ms);
    TEST_ASSERT_TRUE(c.kind == CardKind::Clock && c.team == Team::None);
  }
  TEST_ASSERT_FALSE(d.liveMode());
  Frame f;
  AltTracker alt;
  renderCard(f, d.tick(p, k.b.list(), 1796604120, 200000), k, p, alt, 1796604120, 200000);   // 7:42 PM
  TEST_ASSERT_EQUAL_UINT8_ARRAY(EXPECTED_clock_none, f.rgb, sizeof f.rgb);
  hkClockCard(f, Team::None, 19, 42);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(EXPECTED_clock_none, f.rgb, sizeof f.rgb);
  // The first team is picked: its cards come at once, not after the clock's minute.
  add(k, CHI, hkNextGame(NOW + 86400, "STL"));
  p.update(k, NOW, 200500);
  const Card c = d.tick(p, k.b.list(), NOW, 200500);
  TEST_ASSERT_TRUE(c.team == CHI);
  // And the last one is removed.
  keepTeams(k, nullptr, 0);
  p.update(k, NOW, 201000);
  TEST_ASSERT_TRUE(sameCard(d.tick(p, k.b.list(), NOW, 201000), Card{CardKind::Clock, Team::None, 0}));
}

// ------------------------------------------------------------------ two picked teams in one game
void test_same_game_rules() {
  const auto block = [](Team t, const char *opp, const char *gid, int64_t start) {
    TeamBlock b(t);
    b.hk = hk(GameState::In, 1, 2, opp);
    put(b.gid, gid);
    b.start = start;
    return b;
  };
  const TeamBlock chi = block(CHI, "VGK", "nhl:1", NOW);
  TEST_ASSERT_TRUE(sameGame(chi, block(VGK, "CHI", "nhl:1", NOW)));
  TEST_ASSERT_TRUE(sameGame(block(VGK, "CHI", "nhl:1", 0), chi));
  // One side on the ESPN fallback: another gid, the same pairing at about the same time.
  TEST_ASSERT_TRUE(sameGame(chi, block(VGK, "CHI", "espn:9", NOW + 600)));
  TEST_ASSERT_FALSE(sameGame(chi, block(VGK, "CHI", "espn:9", NOW + SAME_GAME_S)));   // the same pairing, another day
  TEST_ASSERT_FALSE(sameGame(chi, block(VGK, "CHI", "espn:9", 0)));                   // start unknown: not claimed
  TEST_ASSERT_FALSE(sameGame(chi, block(VGK, "UTA", "nhl:2", NOW)));
  TEST_ASSERT_FALSE(sameGame(chi, block(UTA, "CHI", "nhl:2", NOW)));                  // not mirrored: Chicago plays Vegas
  // No gid on either side is not "the same gid".
  TEST_ASSERT_FALSE(sameGame(block(CHI, "STL", "", NOW), block(VGK, "UTA", "", NOW)));
  // Buffalo's hockey and football teams share an abbreviation.
  TeamBlock bills(Team::Bills);
  bills.nfl.valid = true;
  bills.nfl.state = GameState::In;
  put(bills.nfl.oppAbbr, "BUF");
  bills.start = NOW;
  TEST_ASSERT_FALSE(sameGame(bills, block(Team::Sabres, "BUF", "nhl:3", NOW)));
}

// Chicago and Vegas in one game; `fallback`: Vegas comes from ESPN, with its own ids.
void bothInOneGame(KeptBoard &k, bool chiFirst, GameState st, int chi, int vgk, const char *chiEv, const char *vgkEv,
                   bool fallback = false) {
  k = KeptBoard();
  if (!chiFirst) k.b.add(VGK);
  add(k, CHI, hk(st, chi, vgk, "VGK", chiEv), "nhl:2026020631", NOW);
  add(k, VGK, hk(st, vgk, chi, "CHI", vgkEv, fallback ? "espn" : "nhl"), fallback ? "espn:401" : "nhl:2026020631", NOW);
}

void test_same_game_shown_once() {
  static KeptBoard k;
  for (const bool fallback : {false, true}) {
    for (const bool chiFirst : {true, false}) {
      bothInOneGame(k, chiFirst, GameState::In, 1, 2, "", "", fallback);
      const Team first = chiFirst ? CHI : VGK, second = chiFirst ? VGK : CHI;
      PhaseTracker p;
      p.update(k, NOW + 3600, 1000);
      TEST_ASSERT_TRUE(p.view(first).phase == Phase::Live);
      TEST_ASSERT_TRUE(p.view(second).phase == Phase::None);
      Director d;
      for (uint32_t ms = 1000; ms < 100000; ms += 500) {
        const Card c = d.tick(p, k.b.list(), NOW + 3600, ms);
        TEST_ASSERT_TRUE(c.kind == CardKind::Live && c.team == first);
        p.update(k, NOW + 3600, ms);
      }
      // The user swaps the two while the game is on: the other one is shown, at once.
      const TeamList swapped = {second, first};
      keepTeams(k, swapped.t, swapped.n);
      p.update(k, NOW + 3600, 100000);
      const Card c = d.tick(p, k.b.list(), NOW + 3600, 100000);
      TEST_ASSERT_TRUE(c.kind == CardKind::Live && c.team == second);
    }
  }
}

// The game ends: one final, for the higher team; the other one goes on to its own next game. Before a game they share, one
// card announces it.
void test_same_game_final_and_next() {
  static KeptBoard k;
  bothInOneGame(k, true, GameState::Post, 1, 2, "", "2026020631-final");
  k.b.blocks[0].hk.endTs = k.b.blocks[1].hk.endTs = NOW + 9000;
  const auto next = [](TeamBlock &b, int64_t start, const char *abbr, const char *gid) {
    b.hk.hasNext = true;
    b.hk.nextStart = start;
    put(b.hk.nextAbbr, abbr);
    put(b.nextGid, gid);
  };
  next(k.b.blocks[0], NOW + 2 * 86400, "STL", "nhl:10");
  next(k.b.blocks[1], NOW + 3 * 86400, "UTA", "nhl:11");
  PhaseTracker p;
  p.update(k, NOW + 9060, 1000);
  TEST_ASSERT_TRUE(p.view(CHI).phase == Phase::Final);
  TEST_ASSERT_TRUE(p.view(VGK).phase == Phase::Next);
  TEST_ASSERT_TRUE(p.view(VGK).start == NOW + 3 * 86400);

  // Both blocks move on to the next games, which differ: both shown.
  k.b.blocks[0].hk.state = k.b.blocks[1].hk.state = GameState::None;
  p.update(k, NOW + 86400, 2000);
  TEST_ASSERT_TRUE(p.view(CHI).phase == Phase::Next && p.view(VGK).phase == Phase::Next);

  // The next game of both is the same one: the higher team's card only.
  next(k.b.blocks[0], NOW + 2 * 86400, "VGK", "nhl:12");
  next(k.b.blocks[1], NOW + 2 * 86400, "CHI", "espn:13");
  p.update(k, NOW + 86400, 3000);
  TEST_ASSERT_TRUE(p.view(CHI).phase == Phase::Next);
  TEST_ASSERT_TRUE(p.view(VGK).phase == Phase::None);
  Card out[MAX_CARDS];
  TEST_ASSERT_EQUAL(2, buildIdlePlaylist(p, NOW + 86400, CHI, out));   // and the clock

  // Chicago's block is already in the game, Vegas's still calls it the next one.
  k.b.blocks[0].hk.state = GameState::In;
  put(k.b.blocks[0].hk.oppAbbr, "VGK");
  put(k.b.blocks[0].gid, "nhl:12");
  k.b.blocks[0].start = NOW + 2 * 86400;
  next(k.b.blocks[0], NOW + 4 * 86400, "STL", "nhl:14");
  p.update(k, NOW + 2 * 86400 + 60, 4000);
  TEST_ASSERT_TRUE(p.view(CHI).phase == Phase::Live);
  TEST_ASSERT_TRUE(p.view(VGK).phase == Phase::None);
}

// Only the higher team celebrates. The other one's goals are recorded, so swapping the two replays nothing.
void test_same_game_celebrated_once() {
  static KeptBoard k;
  Store st;
  EventQueue q(&st);
  q.begin({CHI, VGK});
  bothInOneGame(k, true, GameState::In, 0, 0, "", "");
  q.onBoard(k, 0, 1000, false);
  bothInOneGame(k, true, GameState::In, 0, 1, "", "2026020631-10");
  TEST_ASSERT_TRUE(q.onBoard(k, 0, 2000, false) == EventDecision::Recorded);
  TEST_ASSERT_FALSE(q.active());
  TEST_ASSERT_EQUAL_STRING("2026020631-10", st.id[(int)VGK]);
  bothInOneGame(k, true, GameState::In, 1, 1, "2026020631-20", "2026020631-10");
  TEST_ASSERT_TRUE(q.onBoard(k, 0, 3000, false) == EventDecision::Started);
  TEST_ASSERT_TRUE(q.currentTeam() == CHI);
  q.stop();
  // Swapped: nothing known is replayed; from now on Vegas's goals play and Chicago's do not.
  bothInOneGame(k, false, GameState::In, 1, 1, "2026020631-20", "2026020631-10");
  TEST_ASSERT_TRUE(q.onBoard(k, 0, 4000, false) == EventDecision::Ignored);
  bothInOneGame(k, false, GameState::In, 2, 1, "2026020631-30", "2026020631-10");
  TEST_ASSERT_TRUE(q.onBoard(k, 0, 5000, false) == EventDecision::Recorded);
  bothInOneGame(k, false, GameState::In, 2, 2, "2026020631-30", "2026020631-40");
  TEST_ASSERT_TRUE(q.onBoard(k, 0, 6000, false) == EventDecision::Started);
  TEST_ASSERT_TRUE(q.currentTeam() == VGK);
}

// ------------------------------------------------------------------ goals taken back
// One hockey team fed poll by poll.
struct Feed {
  Store st;
  EventQueue q{&st};
  Team t = CHI;
  uint32_t ms = 1000;
  KeptBoard &k;

  static KeptBoard &board() {
    static KeptBoard b;
    return b;
  }
  Feed() : k(board()) { q.begin({t}); }
  // Our score and the feed's goal id at this poll. Whatever plays is stopped afterwards: the next goal starts at once.
  EventDecision poll(int us, const char *id, const char *src = "nhl", uint32_t after = 10000) {
    ms += after;
    k = KeptBoard();
    add(k, t, hk(GameState::In, us, 1, "VGK", id, src), !strcmp(src, "nhl") ? "nhl:2026020631" : "espn:401", NOW);
    const EventDecision d = q.onBoard(k, 0, ms, false);
    q.stop();
    return d;
  }
  void reboot() {
    q = EventQueue(&st);
    q.begin({t});
  }
};

#define ASSERT_DECISION(want, got) TEST_ASSERT_EQUAL_STRING(decisionText(EventDecision::want), decisionText(got))
const char *decisionText(EventDecision d) {
  return d == EventDecision::Started ? "Started" : d == EventDecision::Queued ? "Queued"
       : d == EventDecision::Recorded ? "Recorded" : "Ignored";
}

// The game of 2026-12-29 as recorded from the NHL API, both teams, every change of score or goal. Chicago's first goal was
// taken back after two minutes. Vegas's fifth: the score came a minute before the goal, whose id (259) is lower than the
// ones before it: ids have no order.
struct Recorded { int score; const char *id; EventDecision want; };
constexpr Recorded CHI_GAME[] = {
    {0, "", EventDecision::Ignored},
    {1, "2026020631-304", EventDecision::Started},
    {0, "", EventDecision::Ignored},
    {1, "2026020631-364", EventDecision::Started},   // a real one, back to the same score
    {2, "2026020631-824", EventDecision::Started},
};
constexpr Recorded VGK_GAME[] = {
    {0, "", EventDecision::Ignored},
    {1, "2026020631-689", EventDecision::Started},
    {2, "2026020631-741", EventDecision::Started},
    {3, "2026020631-995", EventDecision::Started},
    {4, "2026020631-1005", EventDecision::Started},
    {5, "2026020631-1005", EventDecision::Ignored},   // the score only
    {5, "2026020631-259", EventDecision::Started},
};

void test_taken_back_recorded_game() {
  Feed f;
  for (const Recorded &r : CHI_GAME) {
    TEST_ASSERT_EQUAL_STRING_MESSAGE(decisionText(r.want), decisionText(f.poll(r.score, r.id, "nhl", 60000)), r.id);
    ASSERT_DECISION(Ignored, f.poll(r.score, r.id));   // and the polls in between
  }
  Feed v;
  v.t = VGK;
  v.q.begin({VGK});
  for (const Recorded &r : VGK_GAME) {
    TEST_ASSERT_EQUAL_STRING_MESSAGE(decisionText(r.want), decisionText(v.poll(r.score, r.id, "nhl", 60000)), r.id);
    ASSERT_DECISION(Ignored, v.poll(r.score, r.id));
  }
  // The end: Vegas won 5-2.
  static KeptBoard k;
  k = KeptBoard();
  add(k, VGK, hk(GameState::Post, 5, 2, "CHI", "2026020631-final"), "nhl:2026020631", NOW);
  ASSERT_DECISION(Started, v.q.onBoard(k, 0, v.ms += 241000, false));
  TEST_ASSERT_TRUE(v.q.currentAnim() == AnimId::HockeyWin);
  k = KeptBoard();
  add(k, CHI, hk(GameState::Post, 2, 5, "VGK"), "nhl:2026020631", NOW);
  ASSERT_DECISION(Ignored, f.q.onBoard(k, 0, f.ms += 241000, false));

  // Restarted between the score and the goal: still a goal.
  Feed w;
  w.t = VGK;
  w.q.begin({VGK});
  ASSERT_DECISION(Recorded, w.poll(5, "2026020631-1005"));
  ASSERT_DECISION(Started, w.poll(5, "2026020631-259"));
}

// The feed falls back to the goal before: nothing is celebrated, and the next real goal is, whether the score or the id
// changes first.
void test_taken_back_falls_back_to_the_previous_goal() {
  Feed f;
  f.poll(0, "");
  ASSERT_DECISION(Started, f.poll(1, "g-1"));
  ASSERT_DECISION(Started, f.poll(2, "g-2"));
  ASSERT_DECISION(Ignored, f.poll(1, "g-1"));
  ASSERT_DECISION(Started, f.poll(2, "g-3"));
  // Again, and the replacement goal comes within the same poll: the score has not moved.
  ASSERT_DECISION(Started, f.poll(2, "g-4"));
  // The score falls a poll before the id does, and the other way round.
  ASSERT_DECISION(Ignored, f.poll(1, "g-4"));
  ASSERT_DECISION(Ignored, f.poll(1, "g-1"));
  ASSERT_DECISION(Started, f.poll(2, "g-5"));
  ASSERT_DECISION(Ignored, f.poll(2, "g-1"));
  ASSERT_DECISION(Ignored, f.poll(1, "g-1"));
  // A real goal whose id comes a poll late, then one whose score does.
  ASSERT_DECISION(Ignored, f.poll(2, "g-1"));
  ASSERT_DECISION(Started, f.poll(2, "g-6"));
  ASSERT_DECISION(Started, f.poll(2, "g-7"));
  ASSERT_DECISION(Ignored, f.poll(3, "g-7"));
  // Two goals taken back one after the other, then two real ones.
  ASSERT_DECISION(Started, f.poll(4, "g-8"));
  ASSERT_DECISION(Ignored, f.poll(3, "g-7"));
  ASSERT_DECISION(Ignored, f.poll(2, "g-6"));
  ASSERT_DECISION(Started, f.poll(3, "g-9"));
  ASSERT_DECISION(Started, f.poll(4, "g-10"));
  // Two taken back in one poll with the id behind, then a real goal: our score rises, although it was higher before.
  ASSERT_DECISION(Ignored, f.poll(2, "g-10"));
  ASSERT_DECISION(Started, f.poll(3, "g-11"));
}

// The id goes back a poll before the score does, and the next goal's id also comes first: a goal.
void test_taken_back_id_first() {
  Feed f;
  f.poll(0, "");
  f.poll(1, "g-1");
  ASSERT_DECISION(Started, f.poll(2, "g-2"));
  ASSERT_DECISION(Ignored, f.poll(2, "g-1"));
  ASSERT_DECISION(Ignored, f.poll(1, "g-1"));
  ASSERT_DECISION(Started, f.poll(1, "g-3"));
  ASSERT_DECISION(Ignored, f.poll(2, "g-3"));
}

// After a restart only the newest goal is known: the one before it shows itself by the lower score.
void test_taken_back_after_a_restart() {
  Feed f;
  f.poll(0, "");
  f.poll(1, "g-1");
  f.poll(2, "g-2");
  f.reboot();
  ASSERT_DECISION(Ignored, f.poll(2, "g-2"));   // priming
  ASSERT_DECISION(Recorded, f.poll(1, "g-1"));
  ASSERT_DECISION(Started, f.poll(2, "g-3"));
  // The score a poll ahead of the id.
  f.poll(3, "g-4");
  f.reboot();
  f.poll(3, "g-4");
  ASSERT_DECISION(Ignored, f.poll(2, "g-4"));
  ASSERT_DECISION(Recorded, f.poll(2, "g-3"));
  ASSERT_DECISION(Started, f.poll(3, "g-5"));
  // Restarted between the two: the first block is only recorded, whatever it says.
  f.reboot();
  ASSERT_DECISION(Recorded, f.poll(2, "g-3"));
  ASSERT_DECISION(Started, f.poll(3, "g-6"));
}

// Eight ids are remembered; older ones are caught by the score.
void test_taken_back_memory() {
  Feed f;
  f.poll(0, "");
  char id[16];
  for (int i = 1; i <= 10; i++) {
    snprintf(id, sizeof id, "g-%d", i);
    ASSERT_DECISION(Started, f.poll(i, id));
  }
  ASSERT_DECISION(Ignored, f.poll(9, "g-9"));
  ASSERT_DECISION(Ignored, f.poll(3, "g-3"));
  ASSERT_DECISION(Recorded, f.poll(2, "g-2"));   // forgotten, but the score fell
  ASSERT_DECISION(Started, f.poll(3, "g-11"));
}

// ESPN has no goal ids: `<game>-g<score>`. The next real goal after a lost one has the lost one's id, and plays.
void test_taken_back_espn_ids() {
  Feed f;
  f.poll(0, "", "espn");
  ASSERT_DECISION(Started, f.poll(1, "401-g1", "espn"));
  ASSERT_DECISION(Started, f.poll(2, "401-g2", "espn"));
  ASSERT_DECISION(Ignored, f.poll(1, "401-g1", "espn"));
  ASSERT_DECISION(Started, f.poll(2, "401-g2", "espn", SCORE_ID_LOST_MS));
  ASSERT_DECISION(Ignored, f.poll(2, "401-g2", "espn"));
  ASSERT_DECISION(Ignored, f.poll(0, "", "espn"));
  ASSERT_DECISION(Started, f.poll(1, "401-g1", "espn", SCORE_ID_LOST_MS));
  f.reboot();
  ASSERT_DECISION(Ignored, f.poll(1, "401-g1", "espn"));
  ASSERT_DECISION(Started, f.poll(2, "401-g2", "espn"));
}

// One out-of-date ESPN reply: the score falls and is back within a minute. That was no goal.
void test_espn_old_copy_replays_nothing() {
  Feed f;
  f.poll(0, "", "espn");
  for (int i = 1; i <= 3; i++) {
    char id[16];
    snprintf(id, sizeof id, "401-g%d", i);
    ASSERT_DECISION(Started, f.poll(i, id, "espn"));
  }
  ASSERT_DECISION(Ignored, f.poll(2, "401-g2", "espn"));
  ASSERT_DECISION(Ignored, f.poll(3, "401-g3", "espn", SCORE_ID_LOST_MS - 1));
  // It stays: no goal later either, however long the feed goes on showing it.
  for (int i = 0; i < 20; i++) ASSERT_DECISION(Ignored, f.poll(3, "401-g3", "espn"));
  // Two old copies, each a little newer; another one of the first goal; and no goal at all.
  ASSERT_DECISION(Ignored, f.poll(1, "401-g1", "espn"));
  ASSERT_DECISION(Ignored, f.poll(2, "401-g2", "espn"));
  ASSERT_DECISION(Ignored, f.poll(3, "401-g3", "espn"));
  ASSERT_DECISION(Ignored, f.poll(0, "", "espn"));
  ASSERT_DECISION(Ignored, f.poll(3, "401-g3", "espn"));
  ASSERT_DECISION(Started, f.poll(4, "401-g4", "espn"));   // a new one is a new one
  // Taken back, and scored again after more than a minute: a goal. The clock starts when the score falls.
  ASSERT_DECISION(Ignored, f.poll(3, "401-g3", "espn"));
  ASSERT_DECISION(Ignored, f.poll(3, "401-g3", "espn", SCORE_ID_LOST_MS - 1));
  ASSERT_DECISION(Started, f.poll(4, "401-g4", "espn", 1));
}

// The relay changes its source: the first block of the other one only records. If that one is behind, its catching up is
// not a goal; the next real goal is.
void test_taken_back_source_changes() {
  Feed f;
  f.poll(0, "");
  f.poll(1, "g-1");
  ASSERT_DECISION(Started, f.poll(2, "g-2"));
  ASSERT_DECISION(Recorded, f.poll(1, "401-g1", "espn"));   // behind
  ASSERT_DECISION(Recorded, f.poll(2, "401-g2", "espn"));   // caught up: the goal of g-2
  ASSERT_DECISION(Started, f.poll(3, "401-g3", "espn"));
  ASSERT_DECISION(Recorded, f.poll(3, "g-3"));              // back: the same goal
  ASSERT_DECISION(Started, f.poll(4, "g-4"));
  // Taken back while the source changed, and still so once the first one is back: the next goal is real.
  ASSERT_DECISION(Recorded, f.poll(3, "401-g3", "espn"));
  ASSERT_DECISION(Recorded, f.poll(3, "g-3"));
  ASSERT_DECISION(Started, f.poll(4, "g-5"));
  // Taken back at the change, and the new source stays: after SOURCE_LAG_MS a goal is a goal again.
  ASSERT_DECISION(Recorded, f.poll(3, "401-g3", "espn"));
  f.poll(3, "401-g3", "espn", SOURCE_LAG_MS);
  ASSERT_DECISION(Started, f.poll(4, "401-g4", "espn"));
}

// Another game: a lower score there means nothing.
void test_taken_back_only_within_a_game() {
  Feed f;
  f.poll(0, "");
  ASSERT_DECISION(Started, f.poll(5, "g-1"));
  f.k = KeptBoard();
  add(f.k, CHI, hk(GameState::In, 1, 0, "STL", "h-1"), "nhl:2026020640", NOW + 2 * 86400);
  ASSERT_DECISION(Started, f.q.onBoard(f.k, 0, f.ms + 1000, false));
}

// The goal is taken back while its celebration waits behind another one: it is dropped, and does not come back.
void test_taken_back_while_waiting() {
  static KeptBoard k;
  Store st;
  EventQueue q(&st);
  q.begin({CHI, TBL});
  const auto poll = [&](int chi, const char *chiEv, int tbl, const char *tblEv, uint32_t ms) {
    k = KeptBoard();
    add(k, CHI, hk(GameState::In, chi, 0, "STL", chiEv), "nhl:1", NOW);
    add(k, TBL, hk(GameState::In, tbl, 0, "BOS", tblEv), "nhl:2", NOW);
    return q.onBoard(k, 0, ms, false);
  };
  poll(0, "", 1, "t-1", 1000);
  ASSERT_DECISION(Started, poll(1, "c-1", 1, "t-1", 2000));
  ASSERT_DECISION(Queued, poll(1, "c-1", 2, "t-2", 2500));
  TEST_ASSERT_EQUAL_STRING("t-2", q.queuedId(TBL));
  ASSERT_DECISION(Ignored, poll(1, "c-1", 1, "t-2", 3000));   // the score first
  TEST_ASSERT_EQUAL(0, q.queuedCount());
  ASSERT_DECISION(Ignored, poll(1, "c-1", 1, "t-1", 3500));
  TEST_ASSERT_TRUE(q.currentTeam() == CHI);
  ASSERT_DECISION(Queued, poll(1, "c-1", 2, "t-3", 4000));
}

// Two teams: Tampa's goal plays (4.9 s) while Vegas's waits. Vegas's blocks go through the merge, so they can be stale.
struct Waiting {
  Store st;
  EventQueue q{&st};
  TeamList l{TBL, VGK};
  uint32_t ms = 1000;
  int tampa = 0;
  int played = 0;             // Vegas's celebrations that started
  char last[EVENT_ID_LEN] = "";
  static KeptBoard &k() {
    static KeptBoard b;
    return b;
  }
  Waiting() {
    k() = KeptBoard();
    q.begin(l);
  }
  EventDecision poll(int us, const char *id, const char *src = "nhl", bool stale = false, uint32_t after = 100) {
    static BoardState r;
    r = BoardState();
    TeamBlock &a = *r.add(TBL), &b = *r.add(VGK);
    char tid[16] = "";
    if (tampa) snprintf(tid, sizeof tid, "t-%d", tampa);
    a.hk = hk(GameState::In, tampa, 0, "BOS", tid);
    put(a.gid, "nhl:1");
    b.hk = hk(GameState::In, us, 1, "CHI", id, src);
    b.hk.stale = stale;
    put(b.gid, !strcmp(src, "nhl") ? "nhl:2026020631" : "espn:401");
    a.start = b.start = NOW;
    ms += after;
    mergeBoard(k(), r, l.t, l.n, ms, NOW);
    const EventDecision d = q.onBoard(k(), 0, ms, false);
    note();
    return d;
  }
  void tampaScores() {   // with Vegas as it is
    const HockeyState h = k().b.blocks[1].hk;
    tampa++;
    poll(h.usScore, h.eventId, h.src);
    TEST_ASSERT_TRUE(q.active() && q.currentTeam() == TBL);
  }
  void playOut() {
    for (int i = 0; i < 400; i++) {
      q.onBoard(k(), 0, ms += 50, false);
      note();
    }
    TEST_ASSERT_FALSE(q.active());
  }
  void note() {
    if (!q.active() || q.currentTeam() != VGK) return;
    if (!strcmp(last, q.lastPlayedId(VGK))) return;
    put(last, q.lastPlayedId(VGK));
    played++;
  }
};

#define ASSERT_PLAYED(n, id, w) \
  w.playOut();                  \
  TEST_ASSERT_EQUAL(n, w.played); \
  TEST_ASSERT_EQUAL_STRING(id, w.last)

// An out-of-date reply while a goal waits for its turn: the goal is held back, and celebrated when it is back.
void test_waiting_goal_survives_an_old_copy() {
  {
    Waiting w;
    w.poll(1, "g-1");
    w.tampaScores();
    ASSERT_DECISION(Queued, w.poll(2, "g-2"));
    ASSERT_DECISION(Ignored, w.poll(1, "g-1"));
    TEST_ASSERT_EQUAL_STRING("", w.q.queuedId(VGK));   // held back: it may have been taken back
    ASSERT_DECISION(Queued, w.poll(2, "g-2"));
    ASSERT_PLAYED(1, "g-2", w);
    ASSERT_DECISION(Ignored, w.poll(2, "g-2"));
  }
  {   // back after the other celebration, and much later than a minute
    Waiting w;
    w.poll(1, "g-1");
    w.tampaScores();
    w.poll(2, "g-2");
    w.poll(1, "g-1");
    w.playOut();
    TEST_ASSERT_EQUAL(0, w.played);
    ASSERT_DECISION(Started, w.poll(2, "g-2", "nhl", false, 300000));
    ASSERT_PLAYED(1, "g-2", w);
  }
  {   // only the score was old
    Waiting w;
    w.poll(1, "g-1");
    w.tampaScores();
    w.poll(2, "g-2");
    ASSERT_DECISION(Ignored, w.poll(1, "g-2"));
    ASSERT_DECISION(Queued, w.poll(2, "g-2"));
    ASSERT_PLAYED(1, "g-2", w);
  }
  for (uint32_t gap : {100u, SCORE_ID_LOST_MS + 1}) {   // ESPN: never celebrated, so its minute does not matter
    Waiting w;
    w.poll(1, "401-g1", "espn");
    w.tampaScores();
    w.poll(2, "401-g2", "espn");
    ASSERT_DECISION(Ignored, w.poll(1, "401-g1", "espn"));
    TEST_ASSERT_TRUE(w.poll(2, "401-g2", "espn", false, gap) >= EventDecision::Started);
    ASSERT_PLAYED(1, "401-g2", w);
    ASSERT_DECISION(Ignored, w.poll(1, "401-g1", "espn"));   // celebrated now: the old copy rule
    ASSERT_DECISION(Ignored, w.poll(2, "401-g2", "espn"));
  }
}

// The old reply came from the other source: the goal is still owed, whichever source brings the score back.
void test_waiting_goal_survives_a_source_change() {
  for (int end = 0; end < 3; end++) {
    Waiting w;
    w.poll(1, "g-1");
    w.tampaScores();
    w.poll(2, "g-2");
    if (end < 2) ASSERT_DECISION(Recorded, w.poll(1, "401-g1", "espn"));
    else ASSERT_DECISION(Ignored, w.poll(1, "g-1"));
    ASSERT_DECISION(Queued, end ? w.poll(2, "401-g2", "espn") : w.poll(2, "g-2"));
    ASSERT_PLAYED(1, end ? "401-g2" : "g-2", w);
    w.poll(2, "401-g2", "espn");   // and only once
    w.poll(2, "g-2");
    ASSERT_PLAYED(1, end ? "401-g2" : "g-2", w);
  }
}

// Really taken back while it waited: never celebrated, and the next goal is.
void test_waiting_goal_taken_back() {
  Waiting w;
  w.poll(1, "g-1");
  w.tampaScores();
  w.poll(2, "g-2");
  w.poll(1, "g-2");   // the id a poll longer than the score
  w.poll(1, "g-1");
  w.playOut();
  TEST_ASSERT_EQUAL(0, w.played);
  ASSERT_DECISION(Started, w.poll(2, "g-3"));
  w.playOut();
  ASSERT_DECISION(Ignored, w.poll(2, "g-2"));   // superseded: an old copy of it is no goal any more
  ASSERT_PLAYED(1, "g-3", w);

  // The goal before it was the one that did not count: the waiting one is still the newest a minute later, so it is real.
  Waiting v;
  v.poll(1, "g-1");
  v.tampaScores();
  v.poll(2, "g-2");
  v.poll(1, "g-2");
  v.playOut();
  TEST_ASSERT_EQUAL(0, v.played);
  v.ms += SCORE_ID_LOST_MS;
  ASSERT_PLAYED(1, "g-2", v);
}

// Vegas's last goal of 2026-12-29: the score first, then an id (259) lower than the one before (1005). While it waits, with
// a stale block or an old copy in between, and when the fourth goal still waits too.
void test_recorded_goal_waits() {
  for (int kind = 0; kind < 6; kind++) {
    Waiting w;
    w.poll(3, "2026020631-995");
    if (kind < 5) {
      w.poll(4, "2026020631-1005");
      w.playOut();
      TEST_ASSERT_EQUAL(1, w.played);
      w.tampaScores();
    } else {
      w.tampaScores();
      ASSERT_DECISION(Queued, w.poll(4, "2026020631-1005"));
      w.played++;   // it is replaced by the next one before its turn
    }
    ASSERT_DECISION(Ignored, w.poll(5, "2026020631-1005"));
    if (kind == 1) w.poll(4, "2026020631-1005", "nhl", true);
    if (kind == 2) w.poll(0, "", "nhl", true);
    ASSERT_DECISION(Queued, w.poll(5, "2026020631-259"));
    if (kind == 3) w.poll(0, "", "nhl", true);
    if (kind >= 4) {
      w.poll(4, "2026020631-1005");
      ASSERT_DECISION(Ignored, w.poll(5, "2026020631-1005"));
      ASSERT_DECISION(Queued, w.poll(5, "2026020631-259"));
    }
    ASSERT_PLAYED(2, "2026020631-259", w);
  }
}

// The Bills: a touchdown among the remembered ids is not played again before its extra point, however long ago it was.
void test_bills_td_before_pat_uses_the_memory() {
  static KeptBoard k;
  EventQueue q(nullptr);
  q.begin({Team::Bills});
  uint32_t ms = 0;
  const auto poll = [&](const char *id, const char *type) {
    q.stop();
    k = KeptBoard();
    BillsState &s = k.b.add(Team::Bills)->nfl;
    s.valid = true;
    s.state = GameState::In;
    put(s.eventId, id);
    put(s.eventType, type);
    return q.onBoard(k, 0, ms += 60000, false);
  };
  poll("", "");
  ASSERT_DECISION(Started, poll("4010001", "TD"));
  ASSERT_DECISION(Started, poll("4010009", "FG"));
  ASSERT_DECISION(Started, poll("4010001-pat", "PAT"));
  TEST_ASSERT_TRUE(q.currentAnim() == AnimId::ExtraPoint);
  ASSERT_DECISION(Started, poll("4010050-pat", "PAT"));   // its touchdown was never seen
  TEST_ASSERT_TRUE(q.currentAnim() == AnimId::Touchdown);
}

void goals(KeptBoard &k, const TeamList &l, const TeamList &scored);   // below

// ------------------------------------------------------------------ stale blocks
// Relay replies through the merge, as the board gets them: one team, `us` : 1 with the goal `id`. `stale` marks the block,
// `bodyStale` the whole body.
struct Replies {
  Store st;
  EventQueue q{&st};
  uint32_t ms = 1000;
  Team t = CHI;
  static KeptBoard &k() {
    static KeptBoard b;
    return b;
  }
  Replies() {
    k() = KeptBoard();
    q.begin({t});
  }
  EventDecision body(const char *json) {
    static BoardState r;
    TEST_ASSERT_TRUE(parse(json, r));
    mergeBoard(k(), r, &t, 1, ms += 60000, r.ts);
    const EventDecision d = q.onBoard(k(), 0, ms, false);
    for (uint32_t el = 20; el < 200; el += 20) q.onBoard(k(), 0, ms + el, false);   // the loop runs on
    q.stop();
    return d;
  }
  EventDecision live(int us, const char *id, bool stale = false, bool bodyStale = false) {
    char json[500];
    snprintf(json, sizeof json,
             R"({"v":2,"ts":%lld,"poll":10%s,"teams":[{"id":"nhl.chi","league":"nhl","gid":"nhl:9","start":%lld,"state":"in",)"
             R"("detail":true%s,"us":{"score":%d},"opp":{"abbr":"VGK","score":1},"per":"3RD","event":{"id":"%s","type":"GOAL"},)"
             R"("src":"nhl","next":null}]})",
             (long long)NOW, bodyStale ? R"(,"stale":true)" : "", (long long)NOW - 7200, stale ? R"(,"stale":true)" : "", us, id);
    return body(json);
  }
  // The relay could not build the block at all.
  EventDecision nothing(bool blockStale = true) {
    char json[300];
    snprintf(json, sizeof json,
             R"({"v":2,"ts":%lld,"poll":60,"stale":true,"teams":[{"id":"nhl.chi","league":"nhl","gid":"","start":0,"state":"none",)"
             R"("detail":false,"src":"nhl"%s,"event":null,"next":null}]})",
             (long long)NOW, blockStale ? R"(,"stale":true)" : "");
    return body(json);
  }
};

// A stale first block is not the priming one: the next real one is, and its old goal is only recorded.
void test_stale_first_block_does_not_prime() {
  for (int kind = 0; kind < 6; kind++) {
    Replies r;
    switch (kind) {
      case 0: ASSERT_DECISION(Ignored, r.nothing()); break;
      case 1: ASSERT_DECISION(Ignored, r.nothing(false)); break;            // only the body says so
      case 2: ASSERT_DECISION(Ignored, r.live(4, "old-4", true)); break;    // a copy from days ago
      case 3: ASSERT_DECISION(Ignored, r.live(4, "old-4", false, true)); break;
      case 4: ASSERT_DECISION(Ignored, r.live(2, "9-200", true)); break;    // a copy from before the last goal
      case 5:
        r.nothing();
        r.live(2, "9-200", true);
        r.nothing(false);
        break;
    }
    TEST_ASSERT_EQUAL(0, r.st.saves);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("Recorded", decisionText(r.live(3, "9-300")), std::to_string(kind).c_str());
    TEST_ASSERT_FALSE(Replies::k().b.blocks[0].stale());
    ASSERT_DECISION(Ignored, r.live(3, "9-300"));
    ASSERT_DECISION(Started, r.live(4, "9-100"));
  }
  // Safe mode: the same.
  Replies r;
  static BoardState stale;
  stale = BoardState();
  stale.stale = true;
  stale.add(CHI)->hk = hk(GameState::In, 2, 0, "VGK", "9-200");
  mergeBoard(r.k(), stale, &r.t, 1, 2000, NOW);
  r.q.skipAll(r.k(), false, 2000);
  ASSERT_DECISION(Recorded, r.live(3, "9-300"));
}

// During the game: what was known stays known, whatever the stale reply says, and a goal scored meanwhile plays as soon
// as there is real data again.
void test_stale_reply_during_a_game() {
  for (int kind = 0; kind < 6; kind++) {
    Replies r;
    r.live(1, "9-100");
    ASSERT_DECISION(Started, r.live(4, "9-1005"));
    if (kind == 5) ASSERT_DECISION(Ignored, r.live(5, "9-1005"));   // the score is here, the goal is not
    switch (kind) {
      case 0: ASSERT_DECISION(Ignored, r.nothing()); break;
      case 1: ASSERT_DECISION(Ignored, r.nothing(false)); break;
      case 2: ASSERT_DECISION(Ignored, r.live(1, "9-100", true)); break;
      case 3: ASSERT_DECISION(Ignored, r.live(1, "9-100", false, true)); break;
      case 4: ASSERT_DECISION(Ignored, r.live(5, "9-259", true)); break;
      case 5: ASSERT_DECISION(Ignored, r.live(4, "9-1005", true)); break;
    }
    TEST_ASSERT_FALSE(Replies::k().b.blocks[0].stale());   // the kept one is real
    TEST_ASSERT_EQUAL(4 + (kind == 5), Replies::k().b.blocks[0].hk.usScore);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("Started", decisionText(r.live(5, "9-259")), std::to_string(kind).c_str());
    ASSERT_DECISION(Ignored, r.live(5, "9-259"));
  }
}

// ------------------------------------------------------------------ the updater and a list without blocks
void test_ota_when_the_relay_has_no_block() {
  static KeptBoard k;
  static BoardState r;
  OtaManifest m;
  put(m.version, "9.0.0");
  const TeamList l = {CHI}, both = {CHI, VGK}, none;
  const auto verdict = [&](const TeamList &list, bool pollGood, bool mock = false, int64_t clock = NOW) {
    OtaContext c;
    c.currentVersion = "1.0.0";
    otaBoardContext(c, k.b, list.n, mock, pollGood, clock);
    return otaVerdictName(otaDecide(m, c));
  };
  const auto name = [](OtaVerdict v) { return otaVerdictName(v); };
  k = KeptBoard();
  keepTeams(k, l.t, l.n);
  // Never reached: as before.
  TEST_ASSERT_EQUAL_STRING(name(OtaVerdict::SkipNoState), verdict(l, false));
  TEST_ASSERT_EQUAL_STRING(name(OtaVerdict::SkipPollFailed), verdict(none, false));
  // A good reply without any listed team: the update that may cure it can come.
  TEST_ASSERT_TRUE(parse(R"({"v":2,"ts":1796605200,"poll":900,"teams":[]})", r));
  mergeBoard(k, r, l.t, l.n, 1000, NOW);
  TEST_ASSERT_EQUAL_STRING(name(OtaVerdict::Update), verdict(l, true));
  TEST_ASSERT_EQUAL_STRING(name(OtaVerdict::Update), verdict(l, true, false, 0));
  TEST_ASSERT_EQUAL_STRING(name(OtaVerdict::SkipNoState), verdict(l, true, true));   // a mock is no game state
  TEST_ASSERT_EQUAL_STRING(name(OtaVerdict::Update), verdict(none, true));
  // The games it knows of still count: a live one, a coming one, and one kept from before.
  k = KeptBoard();
  keepTeams(k, both.t, both.n);
  k.b.blocks[1].hk = hk(GameState::In, 1, 0, "CHI");
  mergeBoard(k, r, both.t, both.n, 2000, NOW);
  TEST_ASSERT_EQUAL_STRING(name(OtaVerdict::SkipInGame), verdict(both, true));
  k.b.blocks[1].hk = hkNextGame(NOW + 3600, "STL");
  TEST_ASSERT_EQUAL_STRING(name(OtaVerdict::SkipNearKickoff), verdict(both, true));
  TEST_ASSERT_EQUAL_STRING(name(OtaVerdict::SkipPollFailed), verdict(both, false));
  k.b.blocks[1].hk = hkNextGame(NOW + 86400, "STL");
  TEST_ASSERT_EQUAL_STRING(name(OtaVerdict::Update), verdict(both, true));

  // What proves a new image: a reply with a block of a listed team, or no team to have one of.
  TEST_ASSERT_FALSE(otaPollProves(r, l));
  TEST_ASSERT_TRUE(otaPollProves(r, none));
  TEST_ASSERT_TRUE(parse(R"({"v":2,"teams":[{"id":"nhl.vgk","state":"none","stale":true},{"id":"nhl.chi","state":"bogus"}]})", r));
  TEST_ASSERT_FALSE(otaPollProves(r, l));      // not listed, or not readable
  TEST_ASSERT_TRUE(otaPollProves(r, both));    // one is enough
  TEST_ASSERT_TRUE(otaPollProves(r, none));
}

// The evening's board is built in place: nothing of the board before shows through.
void test_evening_board_in_place() {
  static KeptBoard clean, used;
  for (int i = 0; i < eveningSceneCount(); i++) {
    clean = KeptBoard();
    eveningBoard(i, clean);
    goals(used, {CHI, VGK, UTA, LAK, TBL, FLA}, {CHI, TBL});
    used.b.ts = 5;
    used.b.poll = 3;
    used.b.stale = true;
    for (int j = 0; j < MAX_TEAMS; j++) used.freshMs[j] = used.emptySinceMs[j] = 77;
    used.b.blocks[1].reset(Team::Bills);
    put(used.b.blocks[1].nfl.eventType, "TD");
    eveningBoard(i, used);
    TEST_ASSERT_TRUE(used.b.list() == clean.b.list());
    TEST_ASSERT_TRUE(used.b.ts == clean.b.ts && used.b.poll == clean.b.poll && used.b.stale == clean.b.stale);
    for (int j = 0; j < MAX_TEAMS; j++) {
      TEST_ASSERT_EQUAL_UINT32(clean.freshMs[j], used.freshMs[j]);
      TEST_ASSERT_EQUAL_UINT32(clean.emptySinceMs[j], used.emptySinceMs[j]);
    }
    for (int j = 0; j < clean.b.n; j++) {
      const TeamBlock &a = clean.b.blocks[j], &b = used.b.blocks[j];
      TEST_ASSERT_TRUE(a.valid() && b.valid() && a.state() == b.state() && a.start == b.start && a.nextStart() == b.nextStart());
      TEST_ASSERT_EQUAL_STRING(a.gid, b.gid);
      TEST_ASSERT_EQUAL_STRING(a.isNfl() ? a.nfl.eventType : a.hk.eventId, b.isNfl() ? b.nfl.eventType : b.hk.eventId);
    }
  }
}

// ------------------------------------------------------------------ the list changes while something plays
void goals(KeptBoard &k, const TeamList &l, const TeamList &scored) {
  k = KeptBoard();
  char gid[16], id[24];
  for (Team t : l) {
    snprintf(gid, sizeof gid, "nhl:%d", (int)t + 100);
    snprintf(id, sizeof id, "%s-goal", catalog(t).id);
    add(k, t, hk(GameState::In, scored.has(t), 0, "SEA", scored.has(t) ? id : ""), gid, NOW);
  }
}

void test_list_change_during_celebrations() {
  static KeptBoard k;
  static Frame f;
  const TeamList all = {CHI, TBL, FLA};
  for (int removeByCall = 0; removeByCall < 2; removeByCall++) {   // from the settings, or by the next board
    Store st;
    EventQueue q(&st);
    q.begin(all);
    goals(k, all, {});
    q.onBoard(k, 0, 1000, false);
    goals(k, all, all);
    q.onBoard(k, teamBit(CHI), 2000, false);
    TEST_ASSERT_TRUE(q.currentTeam() == CHI);
    TEST_ASSERT_EQUAL(2, q.queuedCount());

    // Reordered: the running one goes on, the waiting ones keep their place.
    goals(k, {FLA, CHI, TBL}, all);
    ASSERT_DECISION(Ignored, q.onBoard(k, 0, 2500, false));
    TEST_ASSERT_TRUE(q.active() && q.currentTeam() == CHI);
    TEST_ASSERT_EQUAL(500 / 70, q.position(2500).frame);
    TEST_ASSERT_EQUAL(2, q.queuedCount());

    // The team that celebrates leaves: its animation stops, the next one starts.
    const TeamList rest = {FLA, TBL};
    if (removeByCall) {
      q.keepOnly(rest.t, rest.n);
      TEST_ASSERT_FALSE(q.active());
      q.update(0, 2600);
    } else {
      goals(k, rest, all);
      q.onBoard(k, 0, 2600, false);
    }
    TEST_ASSERT_TRUE(q.active());
    TEST_ASSERT_TRUE(q.currentTeam() == TBL);
    TEST_ASSERT_EQUAL(0, q.position(2600).frame);
    TEST_ASSERT_EQUAL(1, q.queuedCount());

    // The waiting one leaves: dropped, the running one goes on.
    q.keepOnly(&rest.t[1], 1);
    TEST_ASSERT_EQUAL(0, q.queuedCount());
    TEST_ASSERT_TRUE(q.active() && q.currentTeam() == TBL);

    // Everyone leaves: nothing plays, also not later.
    q.keepOnly(nullptr, 0);
    TEST_ASSERT_FALSE(q.active());
    k = KeptBoard();
    ASSERT_DECISION(Ignored, q.onBoard(k, 0, 9000, false));
    TEST_ASSERT_FALSE(q.position(9000).active);
    renderAnimPos(f, q.position(9000), billsOf(k.b), SelectInput(), hockeyOf(k.b, CHI));   // a blank frame, no crash

    // Picked again: the goal still in the feed is not celebrated a second time.
    goals(k, all, all);
    q.onBoard(k, 0, 10000, false);
    TEST_ASSERT_FALSE(q.active());
    TEST_ASSERT_EQUAL(0, q.queuedCount());
  }
}

// Serial `a td` and the test page: an animation of a team that is not picked plays to its end; a real event waits for it.
void test_direct_animation_of_a_team_not_picked() {
  static KeptBoard k;
  static Frame f;
  EventQueue q;
  q.begin({CHI});
  goals(k, {CHI}, {});
  uint32_t ms = 1000;
  q.onBoard(k, 0, ms, false);
  for (AnimId id : {AnimId::Touchdown, AnimId::FieldGoal, AnimId::BillsWin, AnimId::ExtraPoint, AnimId::HockeyGoal}) {
    const Team t = id == AnimId::HockeyGoal ? VGK : Team::Bills;
    q.playDirect(id, ms, 0, t);
    const uint32_t start = ms;
    while (q.active() && ms < start + 60000) {
      ms += 20;
      q.onBoard(k, 0, ms, false);
      const TeamList l = {CHI};
      q.keepOnly(l.t, l.n);
      renderAnimPos(f, q.position(ms), billsOf(k.b), SelectInput(), hockeyOf(k.b, t));
    }
    TEST_ASSERT_TRUE_MESSAGE(ms - start > 1300, std::to_string((int)id).c_str());
    TEST_ASSERT_FALSE(q.active());
  }
  q.playDirect(AnimId::Touchdown, ms);
  goals(k, {CHI}, {CHI});
  ASSERT_DECISION(Queued, q.onBoard(k, 0, ms + 20, false));
  TEST_ASSERT_TRUE(q.currentTeam() == Team::Bills);
  while (q.currentTeam() == Team::Bills) q.onBoard(k, 0, ms += 20, false);
  TEST_ASSERT_TRUE(q.active() && q.currentTeam() == CHI);
  // That one is a real event again: it stops when its team leaves.
  q.keepOnly(nullptr, 0);
  TEST_ASSERT_FALSE(q.active());
}

// A card of a team that has just left: replaced at once, and drawing it anyway leaves no crash behind.
void test_list_change_replaces_the_card() {
  static KeptBoard k;
  static Frame f;
  goals(k, {CHI, TBL}, {});
  PhaseTracker p;
  Director d;
  AltTracker alt;
  p.update(k, NOW + 60, 1000);
  const Card was = d.tick(p, k.b.list(), NOW + 60, 1000);
  TEST_ASSERT_TRUE(was.kind == CardKind::Live && was.team == CHI);
  const TeamList left = {TBL};
  keepTeams(k, left.t, left.n);
  p.update(k, NOW + 60, 1100);
  TEST_ASSERT_FALSE(p.view(CHI).valid);
  const Card is = d.tick(p, k.b.list(), NOW + 60, 1100);
  TEST_ASSERT_TRUE(is.kind == CardKind::Live && is.team == TBL);
  alt.update(k, EventEnd(), 1100);
  for (CardKind kind : {CardKind::Live, CardKind::Peek, CardKind::Final, CardKind::Today, CardKind::AtGame, CardKind::Next,
                        CardKind::Clock, CardKind::None}) {
    renderCard(f, Card{kind, CHI, 1000}, k, p, alt, NOW + 60, 1100);
    renderCard(f, Card{kind, Team::Bills, 1000}, k, p, alt, NOW + 60, 1100);
    renderCard(f, Card{kind, Team::None, 1000}, k, p, alt, NOW + 60, 1100);
  }
}

// ------------------------------------------------------------------ the director with any list
void test_four_to_six_live_games() {
  static KeptBoard k;
  const TeamList six = {FLA, CHI, Team::Bills, TBL, Team::Amerks, VGK};
  for (int n = 4; n <= 6; n++) {
    goals(k, TeamList(six.t, n), {});
    TeamBlock &bills = *k.b.find(Team::Bills);
    bills.nfl.valid = true;
    bills.nfl.state = GameState::In;
    PhaseTracker p;
    p.update(k, NOW + 60, 1000);
    Director d;
    uint32_t ms = 1000;
    for (int round = 0; round < 2; round++) {
      for (int i = 0; i < n; i++) {
        const Card c = d.tick(p, k.b.list(), NOW + 60, ms);
        TEST_ASSERT_TRUE_MESSAGE(c.team == six.t[i], catalog(c.team).id);
        TEST_ASSERT_TRUE(c.kind == (i ? CardKind::Peek : CardKind::Live));
        TEST_ASSERT_EQUAL_UINT32(i ? 8000 : 16000, c.dwellMs);
        ms += c.dwellMs - 1;
        TEST_ASSERT_TRUE(sameCard(c, d.tick(p, k.b.list(), NOW + 60, ms)));
        ms++;
      }
    }
    // The featured game goes into a break: the next one in the list takes the long slot.
    k.b.find(FLA)->hk.brk = true;
    p.update(k, NOW + 60, ms);
    const Card c = d.tick(p, k.b.list(), NOW + 60, ms);
    TEST_ASSERT_TRUE(c.team == CHI && c.kind == CardKind::Live && c.dwellMs == 16000);
  }
}

// Equal keys (the same start) keep the list's order, and the clock card goes through the whole list.
void test_idle_order_follows_the_list() {
  static KeptBoard k;
  for (const TeamList &l : {TeamList{VGK, CHI, FLA}, TeamList{FLA, VGK, CHI}}) {
    k = KeptBoard();
    for (Team t : l) add(k, t, hkNextGame(NOW + 86400, "SEA"));
    PhaseTracker p;
    p.update(k, NOW, 1000);
    Card out[MAX_CARDS];
    TEST_ASSERT_EQUAL(4, buildIdlePlaylist(p, NOW, l.t[0], out));
    for (int i = 0; i < 3; i++) TEST_ASSERT_TRUE(out[i].team == l.t[i]);
    Director d;
    uint32_t ms = 1000;
    for (int clocks = 0; clocks < 7;) {
      const Card c = d.tick(p, k.b.list(), NOW, ms);
      if (c.kind == CardKind::Clock) {
        TEST_ASSERT_TRUE(c.team == l.t[clocks % 3]);
        clocks++;
      }
      ms += c.dwellMs;
    }
  }
}

// ------------------------------------------------------------------ updates wait for every team's game
void test_ota_and_brightness_see_every_team() {
  static KeptBoard k;
  k = KeptBoard();
  for (Team t : {CHI, TBL, FLA, UTA, LAK}) add(k, t, hkNextGame(NOW + 5 * 86400, "SEA"));
  add(k, VGK, hkNextGame(NOW + 7200, "SEA"));
  GameState st = GameState::None;
  int64_t next = 0;
  otaBoardSummary(k.b, st, next, NOW);
  TEST_ASSERT_TRUE(st == GameState::None);
  TEST_ASSERT_TRUE(next == NOW + 7200);
  TEST_ASSERT_FALSE(boardHasLiveGame(k));
  k.b.blocks[5].hk = hk(GameState::In, 0, 0, "SEA");
  otaBoardSummary(k.b, st, next, NOW);
  TEST_ASSERT_TRUE(st == GameState::In);
  TEST_ASSERT_TRUE(boardHasLiveGame(k));
  k = KeptBoard();   // no teams: nothing to wait for
  otaBoardSummary(k.b, st, next, NOW);
  TEST_ASSERT_TRUE(st == GameState::None && next == 0);
}

// ------------------------------------------------------------------ drawing
void assertTeamFrame(const ExpTeamFrame &e, const Frame &f) {
  char label[64];
  const int px = (int)strlen(e.px);   // a header: the top rows only
  TEST_ASSERT_TRUE(px == FRAME_W * FRAME_H || px == FRAME_W * 10);
  for (int i = 0; i < px; i++) {
    const uint32_t want = e.palette[strchr(EXP_ALPHABET, e.px[i]) - EXP_ALPHABET];
    if (f.get(i % FRAME_W, i / FRAME_W) == want) continue;
    snprintf(label, sizeof label, "%s %s x=%d y=%d", e.team, e.screen, i % FRAME_W, i / FRAME_W);
    TEST_ASSERT_EQUAL_HEX32_MESSAGE(want, f.get(i % FRAME_W, i / FRAME_W), label);
  }
}

// Every hockey team's live header, next-game header and clock card, and all main screens of six teams, exactly as
// tools/mockups draws them.
void test_team_frames_match_the_mockups() {
  static Frame f;
  int full = 0, headers = 0;
  for (int i = 0; i < EXP_TEAM_FRAME_COUNT; i++) {
    const ExpTeamFrame &e = EXP_TEAM_FRAMES[i];
    const Team t = teamById(e.team);
    TEST_ASSERT_TRUE_MESSAGE(isHockey(t), e.team);
    const bool sea = t == Team::NhlSea;   // Seattle's sample opponent is Buffalo
    HockeyState s = hk(GameState::In, 3, 2, sea ? "BUF" : "SEA");
    s.oppBg = s.nextBg = sea ? COLOR_SNAVY : SEA_BG;
    put(s.nextAbbr, s.oppAbbr);
    f.clear(0xFF00FF);
    const auto is = [&e](const char *screen) { return !strcmp(e.screen, screen); };
    if (is("live") || is("live_header")) {
      hkLive(f, t, s, HkLine::Clock, "", 0);
    } else if (is("next") || is("next_header")) {
      s.state = GameState::Pre;
      s.hasNext = true;
      s.nextStart = NOW + 2 * 86400 + 3600;
      put(s.nextDay, "SAT 1/9");
      hkNext(f, t, s, NOW, HkNextLine::Day);
    } else if (is("clock")) {
      hkClockCard(f, t, 19, 42);
    } else if (is("final_win") || is("final_loss")) {
      const bool win = is("final_win");
      s.state = GameState::Post;
      s.usScore = win ? 4 : 1;
      s.oppScore = win ? 2 : 4;
      put(s.usRec, win ? "15-9-3" : "12-7-3");
      hkFinal(f, t, s, HkFinalLine::Record);
    } else if (is("table")) {
      s.brk = s.sumGoalsKnown = s.sumSogKnown = true;
      put(s.sumPer, "2ND");
      s.sumGoalsUs = 1;
      s.sumSogUs = 12;
      s.sumSogOpp = 8;
      hkPeriodSummary(f, t, s, false);
    } else {
      TEST_FAIL_MESSAGE(e.screen);
    }
    strlen(e.px) == (size_t)(FRAME_W * FRAME_H) ? full++ : headers++;
    assertTeamFrame(e, f);
  }
  TEST_ASSERT_EQUAL(33 + 6 * 5, full);
  TEST_ASSERT_EQUAL(33 * 2, headers);
}

// The opponent's label stays in what the team bar leaves, for every pair of teams. One that is too wide loses its AT / VS;
// that only happens with AHL opponents' longer abbreviations.
void test_next_header_fits_for_every_pair() {
  static Frame f;
  int dropped = 0;
  for (int i = 0; i < TEAM_COUNT; i++) {
    if (!isHockey((Team)i)) continue;
    const CatalogEntry &us = catalog((Team)i);
    const int barEnd = textWidth(us.abbr) + 3 > 20 ? textWidth(us.abbr) + 3 : 20;
    for (int j = 0; j <= TEAM_COUNT; j++) {
      if (j < TEAM_COUNT && !isHockey((Team)j)) continue;
      HockeyState s = hkNextGame(NOW + 3 * 86400, j < TEAM_COUNT ? catalog((Team)j).abbr : "WMBS");
      s.nextBg = 0;
      hkNext(f, (Team)i, s, NOW, HkNextLine::Day);
      TEST_ASSERT_EQUAL_HEX32_MESSAGE(dimColor(us.bar, HEADER_DIM), f.get(barEnd, 0), us.id);
      TEST_ASSERT_TRUE_MESSAGE(f.get(barEnd + 1, 0) != f.get(barEnd, 0) || !us.bar, us.id);
      char label[16];
      snprintf(label, sizeof label, "AT %s", s.nextAbbr);
      dropped += textWidth(label) > 63 - barEnd - 2;
      for (int y = 0; y < 10; y++) {   // a blank column on both sides of the label
        TEST_ASSERT_TRUE_MESSAGE(f.get(barEnd + 1, y) != COLOR_WHITE, us.id);
        TEST_ASSERT_TRUE_MESSAGE(f.get(63, y) != COLOR_WHITE, us.id);
      }
    }
  }
  TEST_ASSERT_EQUAL(33, dropped);   // WMBS, for every team
}

}  // namespace

void runTeamTests() {
  RUN_TEST(test_v2_no_teams);
  RUN_TEST(test_v2_refuses_other_bodies);
  RUN_TEST(test_v2_one_team);
  RUN_TEST(test_v2_six_teams_largest_reply);
  RUN_TEST(test_v2_mixed_reply);
  RUN_TEST(test_v2_bad_blocks_are_skipped_alone);
  RUN_TEST(test_list_rules);
  RUN_TEST(test_merge_list_changes);
  RUN_TEST(test_no_teams_shows_the_sports_board_clock);
  RUN_TEST(test_same_game_rules);
  RUN_TEST(test_same_game_shown_once);
  RUN_TEST(test_same_game_final_and_next);
  RUN_TEST(test_same_game_celebrated_once);
  RUN_TEST(test_taken_back_recorded_game);
  RUN_TEST(test_taken_back_falls_back_to_the_previous_goal);
  RUN_TEST(test_taken_back_id_first);
  RUN_TEST(test_taken_back_after_a_restart);
  RUN_TEST(test_taken_back_memory);
  RUN_TEST(test_taken_back_espn_ids);
  RUN_TEST(test_espn_old_copy_replays_nothing);
  RUN_TEST(test_taken_back_source_changes);
  RUN_TEST(test_taken_back_only_within_a_game);
  RUN_TEST(test_taken_back_while_waiting);
  RUN_TEST(test_waiting_goal_survives_an_old_copy);
  RUN_TEST(test_waiting_goal_survives_a_source_change);
  RUN_TEST(test_waiting_goal_taken_back);
  RUN_TEST(test_recorded_goal_waits);
  RUN_TEST(test_bills_td_before_pat_uses_the_memory);
  RUN_TEST(test_stale_first_block_does_not_prime);
  RUN_TEST(test_stale_reply_during_a_game);
  RUN_TEST(test_ota_when_the_relay_has_no_block);
  RUN_TEST(test_evening_board_in_place);
  RUN_TEST(test_list_change_during_celebrations);
  RUN_TEST(test_direct_animation_of_a_team_not_picked);
  RUN_TEST(test_list_change_replaces_the_card);
  RUN_TEST(test_four_to_six_live_games);
  RUN_TEST(test_idle_order_follows_the_list);
  RUN_TEST(test_ota_and_brightness_see_every_team);
  RUN_TEST(test_team_frames_match_the_mockups);
  RUN_TEST(test_next_header_fits_for_every_pair);
}
