#include "hockey.h"

#include <stdio.h>
#include <string.h>

#include "colors.h"
#include "screens.h"   // HEADER_DIM, WIN_OPP_DIM, drawCountdown, drawGroup, screenOffseason
#include "../model/eastern.h"

namespace {

constexpr int MAX_TEXT_W = FRAME_W - 2;   // render.py ctext() warns above this
constexpr int MAX_NEXT_LABEL_W = 41;      // x21-62 minus margins; wider labels lose their AT/VS prefix (SPEC 5.5)
constexpr int MAX_PERIOD_W = 30;          // widest period string drawn (SPEC 5.2 / plan Review Focus 5)

// hockey.py team["pipe"]: 2-px vertical stripes, full height of the bar (SPEC 5.1).
void drawPiping(Frame &f, Team t) {
  switch (t) {
    case Team::Sabres:
      f.rect(28, 0, 29, 9, COLOR_SGOLD);
      break;
    case Team::Amerks:
      f.rect(25, 0, 26, 9, COLOR_WHITE);
      f.rect(28, 0, 29, 9, COLOR_BLUE);
      break;
    default:
      break;   // Bills: timeout dots live in the football header
  }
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

void drawClockLine(Frame &f, const HockeyState &s) {
  if (periodFits(s.per)) drawText(f, s.per, 1, 24, COLOR_YELLOW);
  if (s.clock[0]) drawTextRight(f, s.clock, 62, 24, COLOR_WHITE);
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

// hk_next_header(): split header x0-20 team / x21-63 opponent, label centered on x42.
void hkNextHeader(Frame &f, Team t, const char *abbr, bool away, uint32_t bg) {
  const TeamStyle &ts = teamStyle(t);
  f.rect(0, 0, 20, 9, dimColor(ts.barBase, HEADER_DIM));
  f.rect(21, 0, 63, 9, oppBarColor(bg, HEADER_DIM));
  drawText(f, ts.label, 2, 1, ts.lettering);
  char label[16];
  snprintf(label, sizeof label, "%s %s", away ? "AT" : "VS", abbr);
  if (textWidth(label) > MAX_NEXT_LABEL_W) snprintf(label, sizeof label, "%s", abbr);   // drop "AT " / "VS "
  drawTextCentered(f, label, 1, COLOR_WHITE, FONT_B8, 1, 42);
}

}  // namespace

void hkHeader(Frame &f, Team t, const char *oppAbbr, uint32_t oppBg, double oppDim) {
  const TeamStyle &ts = teamStyle(t);
  f.rect(0, 0, 31, 9, dimColor(ts.barBase, HEADER_DIM));
  f.rect(32, 0, 63, 9, oppBarColor(oppBg, oppDim));
  drawText(f, ts.label, 2, 1, ts.lettering);
  drawPiping(f, t);
  drawText(f, oppAbbr, 34, 1, COLOR_WHITE);
}

void hkLive(Frame &f, Team t, const HockeyState &s, HkLine line, const char *alt, uint32_t altColor) {
  f.clear();
  hkHeader(f, t, s.oppAbbr, s.oppBg, HEADER_DIM);
  drawScores(f, s.usScore, s.oppScore);

  if (line == HkLine::IntClock && !s.clock[0]) line = HkLine::End;
  if (line == HkLine::Alt && (!alt || !alt[0])) line = HkLine::Clock;

  if (line == HkLine::Clock || line == HkLine::Alt) {   // PP/PK rails, y11-22
    if (s.pp == PpSide::Us) f.rect(0, 11, 1, 22, COLOR_YELLOW);
    else if (s.pp == PpSide::Opp) f.rect(62, 11, 63, 22, COLOR_RED);
  }

  switch (line) {
    case HkLine::Alt:
      drawTextCentered(f, alt, 24, altColor);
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
      if (!strcmp(s.per, "SO")) drawShootout(f, s);
      else drawClockLine(f, s);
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

bool hkSogText(const HockeyState &s, char *buf, size_t n) {
  if (!buf || n == 0) return false;
  buf[0] = 0;
  if (!s.sogKnown) return false;
  snprintf(buf, n, "SOG %d-%d", s.sogUs, s.sogOpp);
  return true;
}

int hkAltPick(const bool have[3], uint32_t cycle) {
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
  color = teamStyle(t).lettering;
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
  const bool sabres = t == Team::Sabres;
  const char *word = sabres ? "SABRES" : "AMERKS";
  const uint32_t goColor = teamStyle(t).lettering;   // SGOLD / WHITE
  const uint32_t wordColor = sabres ? COLOR_BLUE : COLOR_RED;
  f.clear();
  char all[16];
  snprintf(all, sizeof all, "GO %s", word);
  const int x0 = FRAME_W / 2 - textWidth(all) / 2;
  drawText(f, "GO", x0, 3, goColor);
  drawText(f, word, x0 + textWidth("GO ") + 1, 3, wordColor);
  if (sabres) {
    f.rect(0, 13, 31, 14, COLOR_BLUE);
    f.rect(32, 13, 63, 14, COLOR_SGOLD);
  } else {
    f.rect(0, 13, 20, 14, COLOR_RED);
    f.rect(21, 13, 42, 14, COLOR_WHITE);
    f.rect(43, 13, 63, 14, COLOR_BLUE);
  }
  char tm[8];
  snprintf(tm, sizeof tm, "%d:%02d", hour12(hour24), minute);
  const TextPart parts[2] = {{tm, &FONT_B12, COLOR_WHITE, 0}, {isPm(hour24) ? "PM" : "AM", &FONT_B8, COLOR_YELLOW, 3}};
  drawGroup(f, parts, 2, 29);
}

namespace {

// "GOALS 1-0" / "SOG  12-8": the label (SOG gets two spaces so the numbers line up with GOALS), dropped to one space and
// then to just the numbers when the row would not fit in 62 px (a double-digit blowout never overflows the panel).
void sumRow(char *buf, size_t n, const char *label, bool wide, int us, int opp) {
  snprintf(buf, n, "%s%s%d-%d", label, wide ? "  " : " ", us, opp);
  if (textWidth(buf) > MAX_TEXT_W && wide) snprintf(buf, n, "%s %d-%d", label, us, opp);
  if (textWidth(buf) > MAX_TEXT_W) snprintf(buf, n, "%d-%d", us, opp);
}

bool sumPeriodKnown(const HockeyState &s) { return s.sumPer[0] && (s.sumGoalsKnown || s.sumSogKnown); }

}  // namespace

bool hkSumRows(const HockeyState &s, bool gameFrame, HkSumRows &rows) {
  rows.head[0] = rows.goals[0] = rows.sog[0] = 0;
  if (!gameFrame) {
    if (!sumPeriodKnown(s)) return false;
    snprintf(rows.head, sizeof rows.head, "%s PERIOD", s.sumPer);
    if (s.sumGoalsKnown) sumRow(rows.goals, sizeof rows.goals, "GOALS", false, s.sumGoalsUs, s.sumGoalsOpp);
    if (s.sumSogKnown) sumRow(rows.sog, sizeof rows.sog, "SOG", true, s.sumSogUs, s.sumSogOpp);
    return true;
  }
  if (!s.sogKnown && !sumPeriodKnown(s)) return false;
  snprintf(rows.head, sizeof rows.head, "GAME TOTAL");
  sumRow(rows.goals, sizeof rows.goals, "GOALS", false, s.usScore, s.oppScore);
  if (s.sogKnown) sumRow(rows.sog, sizeof rows.sog, "SOG", true, s.sogUs, s.sogOpp);
  return true;
}

void hkPeriodSummary(Frame &f, const HockeyState &s, bool gameFrame) {
  f.clear();
  HkSumRows r;
  if (!hkSumRows(s, gameFrame, r)) return;
  drawTextCentered(f, r.head, 1, COLOR_YELLOW);
  if (r.goals[0]) drawTextCentered(f, r.goals, 12, COLOR_WHITE);
  if (r.sog[0]) drawTextCentered(f, r.sog, 23, COLOR_WHITE);
}
