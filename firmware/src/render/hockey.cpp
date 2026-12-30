#include "hockey.h"

#include <stdio.h>
#include <string.h>

#include "colors.h"
#include "screens.h"   // HEADER_DIM, WIN_OPP_DIM, drawCountdown, drawGroup, screenOffseason
#include "../model/localtime.h"

namespace {

constexpr int MAX_TEXT_W = FRAME_W - 2;   // render.py ctext() warns above this
constexpr int MAX_PERIOD_W = 30;          // widest period string drawn (SPEC 5.2 / plan Review Focus 5)

bool isAhl(Team t) { return isLeague(t, League::Ahl); }

uint32_t barColor(Team t) { return dimColor(catalog(t).bar, HEADER_DIM); }

// hockey.py team["pipe"]: 2-px vertical stripes, full height of the bar (SPEC 5.1).
void drawPiping(Frame &f, const CatalogEntry &e) {
  for (int i = 0; i < e.pipeCount; i++) f.rect(e.pipe[i].x, 0, e.pipe[i].x + 1, 9, e.pipe[i].color);
}

void drawScores(Frame &f, int us, int opp) {   // hk_scores (both WHITE)
  char b[16];
  snprintf(b, sizeof b, "%d", us);
  drawTextCentered(f, b, 11, COLOR_WHITE, FONT_B12, 1, 16);
  snprintf(b, sizeof b, "%d", opp);
  drawTextCentered(f, b, 11, COLOR_WHITE, FONT_B12, 1, 48);
}

// Period string as drawn: known ones always fit; anything wider than 30 px is blanked.
bool periodFits(const char *per) { return per[0] && textWidth(per) <= MAX_PERIOD_W; }

// AHL teams never show the clock: HockeyTech's game_clock moves only at whistles and goals, so it is often minutes
// stale (SPEC 5.2). Here they show the period alone (the fallback layout); NHL teams show the period and the clock.
void drawClockLine(Frame &f, Team t, const HockeyState &s) {
  if (periodFits(s.per)) drawText(f, s.per, 1, 24, COLOR_YELLOW);
  if (s.clock[0] && !isAhl(t)) drawTextRight(f, s.clock, 62, 24, COLOR_WHITE);
}

// AHL live (Rob 2026-12-11): the period sits between the scores, so the bottom row is free for the shots. It fits
// when it keeps at least 2 blank columns to both B12 scores (hockey.py amerks_period_fits_between); a two-digit score
// against a 3-character period does not, and the period then goes back to the bottom row at x1 with no shots.
bool ahlPeriodBetween(const HockeyState &s) {
  char b[16];
  const int pw = textWidth(s.per);
  const int p0 = FRAME_W / 2 - pw / 2, p1 = p0 + pw - 1;
  snprintf(b, sizeof b, "%d", s.usScore);
  const int lw = textWidth(b, FONT_B12);
  const int l1 = 16 - lw / 2 + lw - 1;
  snprintf(b, sizeof b, "%d", s.oppScore);
  const int r0 = 48 - textWidth(b, FONT_B12) / 2;
  return p0 - l1 - 1 >= 2 && r0 - p1 - 1 >= 2;
}

void drawShootout(Frame &f, const HockeyState &s) {   // hk_shootout: "SO " YELLOW + "us-opp" WHITE, one group
  char score[24];
  snprintf(score, sizeof score, "%d-%d", s.so ? s.soUs : 0, s.so ? s.soOpp : 0);
  char all[32];
  snprintf(all, sizeof all, "SO %s", score);
  int x = FRAME_W / 2 - textWidth(all) / 2;
  x = drawText(f, "SO ", x, 24, COLOR_YELLOW);
  drawText(f, score, x, 24, COLOR_WHITE);
}

void drawEnd(Frame &f, const HockeyState &s) {   // "END 1ST"
  char line[16] = "END";
  if (periodFits(s.per)) snprintf(line, sizeof line, "END %s", s.per);
  drawTextCentered(f, line, 24, COLOR_YELLOW);
}

// hk_final(): the Python mockup passes the literal 0.105 (WIN_OPP_DIM x HEADER_DIM in one rounding step).
constexpr double HK_WIN_OPP_DIM = 0.105;
static_assert(HK_WIN_OPP_DIM - WIN_OPP_DIM * HEADER_DIM < 1e-9 && WIN_OPP_DIM * HEADER_DIM - HK_WIN_OPP_DIM < 1e-9,
              "HK_WIN_OPP_DIM must stay WIN_OPP_DIM x HEADER_DIM");

// hk_next_header(): split header, team bar x0-20 and the opponent label centered on x42. An abbreviation wider than 17 px
// widens the team bar to 2 + width + 1 and the label centers in what is left (team_sheet.py next_card).
void hkNextHeader(Frame &f, Team t, const char *abbr, bool away, uint32_t bg) {
  const CatalogEntry &e = catalog(t);
  const int wide = 2 + textWidth(e.abbr) + 1;
  const int barEnd = wide > 20 ? wide : 20;
  f.rect(0, 0, barEnd, 9, barColor(t));
  f.rect(barEnd + 1, 0, 63, 9, oppBarColor(bg, HEADER_DIM));
  drawText(f, e.abbr, 2, 1, e.text);
  char label[16];
  snprintf(label, sizeof label, "%s %s", away ? "AT" : "VS", abbr);
  if (textWidth(label) > 63 - barEnd - 2) snprintf(label, sizeof label, "%s", abbr);   // drop "AT " / "VS " (SPEC 5.5)
  drawTextCentered(f, label, 1, COLOR_WHITE, FONT_B8, 1, (barEnd + 1 + 63) / 2);
}

// clock_card()'s bottom row: "7:42" + "PM", its B12 digits ending on `bottom`.
void drawClockTime(Frame &f, int hour24, int minute, int bottom) {
  char tm[8];
  snprintf(tm, sizeof tm, "%d:%02d", hour12(hour24), minute);
  const TextPart parts[2] = {{tm, &FONT_B12, COLOR_WHITE, 0}, {isPm(hour24) ? "PM" : "AM", &FONT_B8, COLOR_YELLOW, 3}};
  drawGroup(f, parts, 2, bottom);
}

// Left edge of stripe `i` of `n` equal ones: Python's round(i * 64 / n), which rounds a half to even.
int stripeEdge(int i, int n) {
  const int q = i * FRAME_W / n, rem2 = i * FRAME_W % n * 2;
  return q + (rem2 > n || (rem2 == n && q % 2) ? 1 : 0);
}

}  // namespace

void hkHeader(Frame &f, Team t, const char *oppAbbr, uint32_t oppBg, double oppDim) {
  const CatalogEntry &e = catalog(t);
  f.rect(0, 0, 31, 9, barColor(t));
  f.rect(32, 0, 63, 9, oppBarColor(oppBg, oppDim));
  drawText(f, e.abbr, 2, 1, e.text);
  drawPiping(f, e);
  drawText(f, oppAbbr, 34, 1, COLOR_WHITE);
}

void hkLive(Frame &f, Team t, const HockeyState &s, HkLine line, const char *alt, uint32_t altColor) {
  f.clear();
  hkHeader(f, t, s.oppAbbr, s.oppBg, HEADER_DIM);
  drawScores(f, s.usScore, s.oppScore);

  if (line == HkLine::IntClock && !s.clock[0]) line = HkLine::End;
  if (line == HkLine::Alt && (!alt || !alt[0])) line = HkLine::Clock;
  char sogUs[8], sogOpp[8];
  // AHL: the period sits between the scores for the Clock / Sog / Alt lines, so only the bottom row alternates;
  // the bottom row is the shots (blank when unknown). When a score is too wide the period is on the bottom row at x1
  // instead (Clock) and an alternate line simply replaces it, as it always has.
  bool blankBottom = false;
  if (isAhl(t) && (line == HkLine::Clock || line == HkLine::Sog || line == HkLine::Alt) && strcmp(s.per, "SO")) {
    const bool between = ahlPeriodBetween(s);
    if (between && periodFits(s.per)) drawTextCentered(f, s.per, 13, COLOR_YELLOW, FONT_B8, 1, 32);
    if (line != HkLine::Alt) {
      if (between) {
        line = hkSogText(s, sogUs, sogOpp, sizeof sogUs) ? HkLine::Sog : HkLine::Clock;
        blankBottom = line == HkLine::Clock;
      } else {
        line = HkLine::Clock;
      }
    }
  }
  if (line == HkLine::Sog && !hkSogText(s, sogUs, sogOpp, sizeof sogUs)) line = HkLine::Clock;

  if (line == HkLine::Clock || line == HkLine::Alt || line == HkLine::Sog) {   // PP/PK rails, y11-22
    if (s.pp == PpSide::Us) f.rect(0, 11, 1, 22, COLOR_YELLOW);
    else if (s.pp == PpSide::Opp) f.rect(62, 11, 63, 22, COLOR_RED);
  }

  switch (line) {
    case HkLine::Alt:
      drawTextCentered(f, alt, 24, altColor);
      break;
    case HkLine::Sog:   // hk_live(line="sog"): each count under its score column, "SOG" between
      drawTextCentered(f, sogUs, 24, COLOR_WHITE, FONT_B8, 1, 16);
      drawTextCentered(f, "SOG", 24, COLOR_GRAY);
      drawTextCentered(f, sogOpp, 24, COLOR_WHITE, FONT_B8, 1, 48);
      break;
    case HkLine::End:
      drawEnd(f, s);
      break;
    case HkLine::IntClock:
      drawText(f, "INT", 1, 24, COLOR_YELLOW);
      drawTextRight(f, s.clock, 62, 24, COLOR_WHITE);
      break;
    case HkLine::Clock:
    default:
      if (blankBottom) break;
      if (!strcmp(s.per, "SO")) drawShootout(f, s);
      else drawClockLine(f, t, s);
      break;
  }
}

void hkPpText(const HockeyState &s, char *buf, size_t n, uint32_t &color) {
  if (!buf || n == 0) return;
  buf[0] = 0;
  if (s.pp == PpSide::None) return;
  const bool us = s.pp == PpSide::Us;
  color = us ? COLOR_YELLOW : COLOR_RED;
  if (s.ppClock[0]) snprintf(buf, n, "%s %s", us ? "PP" : "PK", s.ppClock);
  else snprintf(buf, n, "%s", us ? "POWER PLAY" : "PEN KILL");
}

bool hkSogText(const HockeyState &s, char *us, char *opp, size_t n) {
  if (!us || !opp || n == 0) return false;
  us[0] = opp[0] = 0;
  if (!s.sogKnown) return false;
  snprintf(us, n, "%d", s.sogUs);
  snprintf(opp, n, "%d", s.sogOpp);
  return true;
}

int hkAltPick(const bool have[3], uint32_t cycle) {
  if (have[0]) return 0;   // a power play takes the slot to itself; the scorer and SOG wait until it ends
  int count = 0;
  for (int i = 0; i < 3; i++) count += have[i] ? 1 : 0;
  if (count == 0) return -1;
  uint32_t k = cycle % (uint32_t)count;
  for (int i = 0; i < 3; i++) {
    if (!have[i]) continue;
    if (k == 0) return i;
    k--;
  }
  return -1;
}

bool hkScorerText(const char *who, char *buf, size_t n) {
  if (!buf || n == 0) return false;
  buf[0] = 0;
  if (!who || !who[0]) return false;
  const char *use = who;
  if (textWidth(who) > MAX_TEXT_W) {
    const char *h = strrchr(who, '-');
    if (!h || !h[1]) return false;
    use = h + 1;
    if (textWidth(use) > MAX_TEXT_W) return false;
  }
  if (strlen(use) >= n) return false;
  size_t i = 0;
  for (; use[i]; i++) buf[i] = (use[i] >= 'a' && use[i] <= 'z') ? (char)(use[i] - 'a' + 'A') : use[i];
  buf[i] = 0;
  return true;
}

bool hkScorerLine(Team t, const HockeyState &s, char *buf, size_t n, uint32_t &color) {
  if (!hkScorerText(s.who, buf, n)) return false;
  color = catalog(t).text;
  return true;
}

void hkFinal(Frame &f, Team t, const HockeyState &s, HkFinalLine line) {
  const bool win = s.usScore > s.oppScore;
  f.clear();
  hkHeader(f, t, s.oppAbbr, s.oppBg, win ? HK_WIN_OPP_DIM : HEADER_DIM);
  char b[16];
  snprintf(b, sizeof b, "%d", s.usScore);
  drawTextCentered(f, b, 11, win ? COLOR_WHITE : COLOR_GRAY, FONT_B12, 1, 16);
  snprintf(b, sizeof b, "%d", s.oppScore);
  drawTextCentered(f, b, 11, win ? COLOR_GRAY : COLOR_WHITE, FONT_B12, 1, 48);

  char text[32];
  uint32_t color = COLOR_WHITE;
  if (line == HkFinalLine::Status) {
    if (s.fin[0]) snprintf(text, sizeof text, "FINAL %s", s.fin);
    else snprintf(text, sizeof text, "FINAL");
  } else {
    const bool otl = !win && s.fin[0];
    const char *prefix = win ? "W" : (otl ? "OTL" : "L");
    color = win ? COLOR_GREEN : (otl ? COLOR_AMBER : COLOR_GRAY);
    if (s.usRec[0]) {
      snprintf(text, sizeof text, "%s %s", prefix, s.usRec);
      if (textWidth(text) > MAX_TEXT_W) snprintf(text, sizeof text, "%s", s.usRec);   // fit rule: record alone
    } else {
      snprintf(text, sizeof text, "%s", win ? "WIN" : (otl ? "OT LOSS" : "LOSS"));
    }
  }
  drawTextCentered(f, text, 24, color);
}

void hkNext(Frame &f, Team t, const HockeyState &s, int64_t now, HkNextLine line) {
  f.clear();
  hkNextHeader(f, t, s.nextAbbr, !s.nextHome, s.nextBg);
  if (s.nextStart > 0) {
    int64_t rem = s.nextStart - now;
    if (rem < 0) rem = 0;
    drawCountdown(f, (int)(rem / 86400), (int)(rem % 86400 / 3600), (int)(rem % 3600 / 60), (int)(rem % 60));
  }
  switch (line) {
    case HkNextLine::Time: drawTextCentered(f, s.nextTime, 24, COLOR_YELLOW); break;
    case HkNextLine::HomeAway: drawTextCentered(f, s.nextHome ? "HOME" : "AWAY", 24, COLOR_WHITE); break;
    case HkNextLine::GameDay: drawTextCentered(f, "GAME DAY", 24, COLOR_YELLOW); break;
    case HkNextLine::Day:
    default: drawTextCentered(f, s.nextDay, 24, COLOR_WHITE); break;
  }
}

void hkAtGame(Frame &f, Team t, const HockeyState &s) {
  f.clear();
  hkNextHeader(f, t, s.oppAbbr, !s.home, s.oppBg);
  drawTextCentered(f, s.home ? "HOME GAME" : "AWAY GAME", 12, COLOR_WHITE);
  drawTextCentered(f, "UNDERWAY", 22, COLOR_YELLOW);
}

void hkClockCard(Frame &f, Team t, int hour24, int minute) {
  if (t == Team::Bills) {
    screenOffseason(f, hour24, minute);
    return;
  }
  f.clear();
  if (!isTeam(t)) {   // clock_none
    drawTextCentered(f, "SPORTS", 0, COLOR_YELLOW);
    drawTextCentered(f, "BOARD", 9, COLOR_WHITE);
    drawClockTime(f, hour24, minute, 31);
    return;
  }
  const CatalogEntry &e = catalog(t);
  char all[16];
  snprintf(all, sizeof all, "GO %s", e.shortName);
  const int x0 = FRAME_W / 2 - textWidth(all) / 2;
  drawText(f, "GO", x0, 3, e.goSwap ? e.b : e.a);
  drawText(f, e.shortName, x0 + textWidth("GO ") + 1, 3, e.goSwap ? e.a : e.b);
  for (int i = 0; i < e.stripeCount; i++)
    f.rect(stripeEdge(i, e.stripeCount), 13, stripeEdge(i + 1, e.stripeCount) - 1, 14, e.stripes[i]);
  drawClockTime(f, hour24, minute, 29);
}

namespace {

constexpr int SUM_BAR_X1 = 20;   // team bars x0-20 (as the next / at-game header's team bar)
constexpr int SUM_G_X = 40;      // right edge of the G column when both columns show
constexpr int SUM_LAST_X = 62;   // right edge of the SOG column, or of the lone column

bool sumPeriodKnown(const HockeyState &s) { return s.sumPer[0] && (s.sumGoalsKnown || s.sumSogKnown); }

// One table row: the bar (y..y+9), the label centred on it (x2 for three letters), the known numbers.
void sumTeamRow(Frame &f, int y, uint32_t bar, const char *label, uint32_t lettering, const HkSumTable &d, bool us) {
  f.rect(0, y, SUM_BAR_X1, y + 9, bar);
  int x = (SUM_BAR_X1 + 1 - textWidth(label)) / 2;
  if (x < 0) x = 0;
  drawText(f, label, x, y + 1, lettering);
  const bool both = d.goalsKnown && d.sogKnown;
  char b[12];
  if (d.goalsKnown) {
    snprintf(b, sizeof b, "%d", us ? d.goalsUs : d.goalsOpp);
    drawTextRight(f, b, both ? SUM_G_X : SUM_LAST_X, y + 1, COLOR_WHITE);
  }
  if (d.sogKnown) {
    snprintf(b, sizeof b, "%d", us ? d.sogUs : d.sogOpp);
    drawTextRight(f, b, SUM_LAST_X, y + 1, COLOR_WHITE);
  }
}

}  // namespace

bool hkSumTable(const HockeyState &s, bool gameFrame, HkSumTable &out) {
  out = HkSumTable{};
  if (!gameFrame) {
    if (!sumPeriodKnown(s)) return false;
    snprintf(out.scope, sizeof out.scope, "%s", s.sumPer);
    out.goalsKnown = s.sumGoalsKnown;
    out.goalsUs = s.sumGoalsUs;
    out.goalsOpp = s.sumGoalsOpp;
    out.sogKnown = s.sumSogKnown;
    out.sogUs = s.sumSogUs;
    out.sogOpp = s.sumSogOpp;
    return true;
  }
  if (!s.sogKnown && !sumPeriodKnown(s)) return false;
  snprintf(out.scope, sizeof out.scope, "GAME");
  out.goalsKnown = true;
  out.goalsUs = s.usScore;
  out.goalsOpp = s.oppScore;
  out.sogKnown = s.sogKnown;
  out.sogUs = s.sogUs;
  out.sogOpp = s.sogOpp;
  return true;
}

void hkPeriodSummary(Frame &f, Team t, const HockeyState &s, bool gameFrame) {
  f.clear();
  HkSumTable d;
  if (!hkSumTable(s, gameFrame, d)) return;
  const bool both = d.goalsKnown && d.sogKnown;
  drawText(f, d.scope, 2, 1, COLOR_YELLOW);
  if (d.goalsKnown) drawTextRight(f, both ? "G" : "GOALS", both ? SUM_G_X : SUM_LAST_X, 1, COLOR_GRAY);
  if (d.sogKnown) drawTextRight(f, "SOG", SUM_LAST_X, 1, COLOR_GRAY);
  const CatalogEntry &e = catalog(t);
  sumTeamRow(f, 11, barColor(t), e.abbr, e.text, d, true);
  sumTeamRow(f, 22, oppBarColor(s.oppBg, HEADER_DIM), s.oppAbbr, COLOR_WHITE, d, false);
}
