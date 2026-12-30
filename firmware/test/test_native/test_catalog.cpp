// Host tests: the generated team catalog (gen/catalog_gen.*), the hockey animations of every catalog team
// (gen/hockey_anims_gen.*) and the page's team list (registered from test_main.cpp).
#include <stdio.h>
#include <string.h>
#include <unity.h>

#include "../gen/expected_anims.h"
#include "colors.h"
#include "gen/catalog_gen.h"
#include "gen/hockey_anims_gen.h"
#include "gen/webassets_gen.h"
#include "model/event_player.h"
#include "model/team_style.h"

namespace {

bool hockeyTeam(cat::Team t) { return cat::catalog(t).league != cat::League::Nfl; }

void assertEntry(const cat::CatalogEntry &e, const char *id, const char *name, const char *abbr, const char *shortName,
                 cat::League league) {
  TEST_ASSERT_EQUAL_STRING(id, e.id);
  TEST_ASSERT_EQUAL_STRING(name, e.name);
  TEST_ASSERT_EQUAL_STRING(abbr, e.abbr);
  TEST_ASSERT_EQUAL_STRING(shortName, e.shortName);
  TEST_ASSERT_TRUE_MESSAGE(e.league == league, id);
}

void test_catalog_table() {
  TEST_ASSERT_EQUAL(34, cat::TEAM_COUNT);
  int goSwaps = 0;
  for (int i = 0; i < cat::TEAM_COUNT; i++) {
    const cat::CatalogEntry &e = cat::CATALOG[i];
    const cat::Team t = (cat::Team)i;
    TEST_ASSERT_EQUAL_PTR(&e, &cat::catalog(t));
    TEST_ASSERT_TRUE_MESSAGE(cat::teamById(e.id) == t, e.id);
    TEST_ASSERT_TRUE_MESSAGE(e.stripeCount >= 1 && e.stripeCount <= 3, e.id);
    TEST_ASSERT_TRUE_MESSAGE(e.pipeCount <= 2, e.id);
    goSwaps += e.goSwap;
  }
  TEST_ASSERT_EQUAL(1, goSwaps);
  TEST_ASSERT_TRUE(cat::catalog(cat::Team::Amerks).goSwap);
  for (const char *id : {"", "nhl.xxx", "nhl.ch", "nhl.chi ", "NHL.CHI"})
    TEST_ASSERT_TRUE_MESSAGE(cat::teamById(id) == cat::Team::None, id);
  TEST_ASSERT_TRUE(cat::teamById(nullptr) == cat::Team::None);
  TEST_ASSERT_EQUAL(255, (int)cat::Team::None);
}

void test_catalog_original_names() {
  TEST_ASSERT_TRUE(cat::TEAM_BILLS == cat::Team::Bills && cat::Team::Bills == cat::Team::NflBuf);
  TEST_ASSERT_TRUE(cat::TEAM_SABRES == cat::Team::Sabres && cat::Team::Sabres == cat::Team::NhlBuf);
  TEST_ASSERT_TRUE(cat::TEAM_AMERKS == cat::Team::Amerks && cat::Team::Amerks == cat::Team::AhlRoc);
  assertEntry(cat::catalog(cat::Team::Bills), "nfl.buf", "Buffalo Bills", "BUF", "BILLS", cat::League::Nfl);
  assertEntry(cat::catalog(cat::Team::Sabres), "nhl.buf", "Buffalo Sabres", "BUF", "SABRES", cat::League::Nhl);
  assertEntry(cat::catalog(cat::Team::Amerks), "ahl.roc", "Rochester Americans", "ROC", "AMERKS", cat::League::Ahl);
}

// The catalog says what the firmware's three hand-written styles say.
void test_catalog_matches_team_style() {
  const struct { cat::Team now; ::Team old; } teams[] = {
      {cat::Team::Bills, ::Team::Bills}, {cat::Team::Sabres, ::Team::Sabres}, {cat::Team::Amerks, ::Team::Amerks}};
  for (const auto &t : teams) {
    const cat::CatalogEntry &e = cat::catalog(t.now);
    const TeamStyle &s = teamStyle(t.old);
    TEST_ASSERT_EQUAL_STRING(s.label, e.abbr);
    TEST_ASSERT_EQUAL_STRING(s.word, e.shortName);
    TEST_ASSERT_EQUAL_HEX32_MESSAGE(s.barBase, e.bar, e.id);
    TEST_ASSERT_EQUAL_HEX32_MESSAGE(s.lettering, e.text, e.id);
  }
}

void test_catalog_chicago() {
  const cat::CatalogEntry &e = cat::catalog(cat::teamById("nhl.chi"));
  assertEntry(e, "nhl.chi", "Chicago Blackhawks", "CHI", "HAWKS", cat::League::Nhl);
  TEST_ASSERT_EQUAL_HEX32(0xCF0A2C, e.bar);
  TEST_ASSERT_EQUAL_HEX32(0xEBEBEB, e.text);
  TEST_ASSERT_EQUAL_HEX32(0xEB142D, e.a);
  TEST_ASSERT_EQUAL_HEX32(0xEBEBEB, e.b);
  TEST_ASSERT_EQUAL(3, e.stripeCount);
  TEST_ASSERT_EQUAL_HEX32(0x00A03C, e.stripes[2]);
  TEST_ASSERT_EQUAL(2, e.pipeCount);
  TEST_ASSERT_EQUAL(25, e.pipe[0].x);
  TEST_ASSERT_EQUAL_HEX32(0x00A03C, e.pipe[0].color);
  TEST_ASSERT_EQUAL(28, e.pipe[1].x);
  TEST_ASSERT_EQUAL_HEX32(0xFFB400, e.pipe[1].color);
  TEST_ASSERT_FALSE(e.goSwap);
}

int expIndex(char c) {
  const char *p = strchr(EXP_ALPHABET, c);
  return p ? (int)(p - EXP_ALPHABET) : -1;
}

// The Sabres and Amerks animations are exactly the ones of the mockup GIFs, frame by frame, durations included, and
// they are the same data the four older ids play (stored once).
void test_hockey_anim_originals_unchanged() {
  const struct { const char *gif; cat::Team team; bool win; AnimId id; } cases[] = {
      {"goal_sabres", cat::Team::Sabres, false, AnimId::GoalSabres},
      {"goal_amerks", cat::Team::Amerks, false, AnimId::GoalAmerks},
      {"win_sabres", cat::Team::Sabres, true, AnimId::WinSabres},
      {"win_amerks", cat::Team::Amerks, true, AnimId::WinAmerks}};
  static Frame f;
  int found = 0;
  for (const auto &c : cases) {
    const Anim *an = hockeyAnim(c.team, c.win);
    TEST_ASSERT_NOT_NULL_MESSAGE(an, c.gif);
    TEST_ASSERT_EQUAL_PTR(animFor(c.id), an);
    for (int a = 0; a < EXP_HK_ANIM_COUNT; a++) {
      const ExpAnim &e = EXP_HK_ANIMS[a];
      if (strcmp(e.name, c.gif)) continue;
      found++;
      TEST_ASSERT_EQUAL_MESSAGE(e.frameCount, an->frameCount, e.name);
      TEST_ASSERT_EQUAL_MESSAGE(e.tailMs, an->tailMs, e.name);
      TEST_ASSERT_TRUE_MESSAGE(an->tail == (c.win ? AnimTail::HockeyWin : AnimTail::HockeyGoal), e.name);
      for (int i = 0; i < e.frameCount; i++) {
        char label[64];
        snprintf(label, sizeof label, "%s frame %d", e.name, i);
        TEST_ASSERT_EQUAL_MESSAGE(e.frames[i].ms, an->frames[i].ms, label);
        f.clear(0xFF00FF);
        TEST_ASSERT_TRUE_MESSAGE(animDecodeFrame(*an, i, f), label);
        for (int p = 0; p < FRAME_W * FRAME_H; p++) {
          const int idx = expIndex(e.frames[i].px[p]);
          TEST_ASSERT_TRUE_MESSAGE(idx >= 0 && idx < e.paletteSize, label);
          TEST_ASSERT_EQUAL_HEX32_MESSAGE(e.palette[idx], f.get(p % FRAME_W, p / FRAME_W), label);
        }
      }
    }
  }
  TEST_ASSERT_EQUAL(4, found);
}

bool inPalette(const Anim &a, uint32_t color) {
  for (int i = 0; i < a.paletteSize; i++)
    if (a.palette[i] == color) return true;
  return false;
}

// Every hockey team of the catalog has both animations, timed like the Sabres', every frame decodes, and they are
// drawn in the catalog's colours (a colour changed without rerunning gen_anims.py fails here).
void test_hockey_anim_every_team() {
  static Frame f;
  int teams = 0;
  for (int i = 0; i < cat::TEAM_COUNT; i++) {
    const cat::Team t = (cat::Team)i;
    const cat::CatalogEntry &e = cat::catalog(t);
    if (!hockeyTeam(t)) {
      TEST_ASSERT_NULL_MESSAGE(hockeyAnim(t, false), e.id);
      TEST_ASSERT_NULL_MESSAGE(hockeyAnim(t, true), e.id);
      continue;
    }
    teams++;
    for (const bool win : {false, true}) {
      const Anim *an = hockeyAnim(t, win);
      TEST_ASSERT_NOT_NULL_MESSAGE(an, e.id);
      const Anim *like = hockeyAnim(cat::Team::Sabres, win);
      TEST_ASSERT_TRUE_MESSAGE(an->tail == like->tail, e.id);
      TEST_ASSERT_EQUAL_MESSAGE(like->tailMs, an->tailMs, e.id);
      TEST_ASSERT_EQUAL_MESSAGE(like->frameCount, an->frameCount, e.id);
      for (int k = 0; k < an->frameCount; k++) {
        TEST_ASSERT_EQUAL_MESSAGE(like->frames[k].ms, an->frames[k].ms, e.id);
        TEST_ASSERT_TRUE_MESSAGE(animDecodeFrame(*an, k, f), e.id);
      }
      TEST_ASSERT_TRUE_MESSAGE(inPalette(*an, e.a), e.id);
      TEST_ASSERT_TRUE_MESSAGE(inPalette(*an, e.b), e.id);
      for (int k = 0; !win && k < e.stripeCount; k++) TEST_ASSERT_TRUE_MESSAGE(inPalette(*an, e.stripes[k]), e.id);
      if (t != cat::Team::Sabres && t != cat::Team::Amerks) {
        char name[32];
        snprintf(name, sizeof name, "%s_%.3s_%s", win ? "win" : "goal", e.id, e.id + 4);
        TEST_ASSERT_EQUAL_STRING(name, an->name);
      }
    }
  }
  TEST_ASSERT_EQUAL(33, teams);
  TEST_ASSERT_NULL(hockeyAnim(cat::Team::None, false));
  TEST_ASSERT_NULL(hockeyAnim((cat::Team)cat::TEAM_COUNT, true));
}

void test_page_team_list_is_embedded() {
  const WebAsset *a = webAssetFind("/teams.json");
  TEST_ASSERT_NOT_NULL(a);
  TEST_ASSERT_EQUAL_STRING("application/json", a->mime);
  TEST_ASSERT_GREATER_THAN_UINT32(0, a->gzLen);
  TEST_ASSERT_GREATER_THAN_UINT32(34 * 30, a->rawLen);
}

}  // namespace

void runCatalogTests() {
  RUN_TEST(test_catalog_table);
  RUN_TEST(test_catalog_original_names);
  RUN_TEST(test_catalog_matches_team_style);
  RUN_TEST(test_catalog_chicago);
  RUN_TEST(test_hockey_anim_originals_unchanged);
  RUN_TEST(test_hockey_anim_every_team);
  RUN_TEST(test_page_team_list_is_embedded);
}
