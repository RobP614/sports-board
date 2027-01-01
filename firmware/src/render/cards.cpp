#include "cards.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../model/localtime.h"
#include "colors.h"
#include "config.h"
#include "hockey.h"
#include "screens.h"

namespace {

bool isAhl(Team t) { return isLeague(t, League::Ahl); }

// Bills Live / Peek / Final / Today / Next. The selector is given inputs that never pick a system screen.
void billsCard(Frame &f, const Card &c, const KeptBoard &k, const TeamView &v, int64_t now, uint32_t ms,
               uint32_t slotStartMs) {
  const BillsState &s = billsOf(k.b);
  SelectInput in;
  in.now = now;
  in.phaseMs = ms;
  in.liveStale = v.stale;
  in.downPhase = ms % (LIVE_CLOCK_MS + LIVE_DOWN_MS) >= LIVE_CLOCK_MS;
  int64_t remaining = s.nextKickoff - now;
  if (remaining < 0) remaining = 0;
  const uint32_t el = ms - slotStartMs;   // the Today / Next bottom lines open on their first step
  switch (c.kind) {
    case CardKind::Live:
      renderScreen(f, chooseScreen(s, in), s, in);
      break;
    case CardKind::Peek:
      if (v.brk) screenHalftime(f, s);
      else if (v.stale) screenLiveStale(f, s);
      else screenLive(f, s, false);   // rails on, no red-zone bar, no down line
      break;
    case CardKind::Final: screenFinal(f, s); break;
    case CardKind::Today: screenGameDay(f, s, remaining, gameDayLineAt(el)); break;
    case CardKind::Next:
      if (now == 0) {
        screenNextGameStatic(f, s);
      } else {
        screenNextGame(f, s, (int)(remaining / 86400), (int)(remaining % 86400 / 3600), (int)(remaining % 3600 / 60),
                       (int)(remaining % 60), nextLineAt(s, el));
      }
      break;
    default: f.clear(); break;   // the Bills have no AtGame card
  }
}

void hockeyLive(Frame &f, Team t, const HockeyState &kept, const TeamView &v, const AltTracker &alt, uint32_t ms,
                uint32_t slotStartMs) {
  // An AHL power play is inferred from the ppc counts (the relay's pp is always null for them), never with a time.
  HockeyState ahl;
  if (isAhl(t)) {
    ahl = kept;
    ahl.pp = alt.inferredPp(t);
    ahl.ppClock[0] = 0;
  }
  const HockeyState &s = isAhl(t) ? ahl : kept;
  if (v.brk) {
    HockeyState h = s;
    if (v.stale) h.clock[0] = 0;   // a frozen intermission clock is not shown: IntClock falls back to End
    // END 1ST 2 s -> INT + clock 2 s -> period summary 4 s -> game summary 4 s (SPEC 5.2), from the start of this card's
    // slot, so it always opens at END. A summary frame without data drops out of the cycle.
    HkSumTable sum;
    const bool haveP = hkSumTable(s, false, sum);
    const bool haveG = hkSumTable(s, true, sum);
    const uint32_t cycle = HK_INT_END_MS + HK_INT_CLOCK_MS + (haveP ? HK_INT_SUM_MS : 0) + (haveG ? HK_INT_SUM_MS : 0);
    uint32_t ph = (uint32_t)(ms - slotStartMs) % cycle;
    if (ph < HK_INT_END_MS) {
      hkLive(f, t, h, HkLine::End, "", 0);
      return;
    }
    ph -= HK_INT_END_MS;
    if (ph < HK_INT_CLOCK_MS) {
      hkLive(f, t, h, HkLine::IntClock, "", 0);
      return;
    }
    ph -= HK_INT_CLOCK_MS;
    hkPeriodSummary(f, t, s, !(haveP && ph < HK_INT_SUM_MS));
    return;
  }
  if (!strcmp(s.per, "SO")) {
    hkLive(f, t, s, HkLine::Clock, "", 0);
    return;
  }
  if (v.stale) {
    HockeyState h = s;
    h.clock[0] = 0;
    hkLive(f, t, h, HkLine::Clock, "", 0);
    return;
  }
  const uint32_t now = ms;
  if (alt.oppGoal(t, now)) {
    char line[16];
    snprintf(line, sizeof line, "%s GOAL", s.oppAbbr);
    hkLive(f, t, s, HkLine::Alt, line, COLOR_GRAY);
    return;
  }
  // The alternate slot: PP/PK alone while it applies, else our last scorer and SOG in turn (SPEC 5.2).
  char lines[2][24] = {"", ""};
  uint32_t colors[2] = {0, 0};
  hkPpText(s, lines[0], sizeof lines[0], colors[0]);
  if (alt.scorer(t, now)) hkScorerLine(t, s, lines[1], sizeof lines[1], colors[1]);
  // AHL teams show their shots on the status row all the time, so SOG is not in their rotation (SPEC 5.2).
  const bool have[3] = {lines[0][0] != 0, lines[1][0] != 0, s.sogKnown && !isAhl(t)};
  const int pick = hkAltPick(have, ms / (HK_ALT_CLOCK_MS + HK_ALT_LINE_MS));
  if (pick < 0 || ms % (HK_ALT_CLOCK_MS + HK_ALT_LINE_MS) < HK_ALT_CLOCK_MS) hkLive(f, t, s, HkLine::Clock, "", 0);
  else if (pick == 2) hkLive(f, t, s, HkLine::Sog, "", 0);
  else hkLive(f, t, s, HkLine::Alt, lines[pick], colors[pick]);
}

// Final card (SPEC 5.4, 8.5): status / record 4 s / 3 s on the global ms. In the post-game hold with the game's shots
// known: the final card 4 s, then the GAME table (final score + SOG) 4 s, from the slot start; the final card's line
// takes turns per cycle (status, then record). Unknown shots: the final card only (a GOALS-only table would repeat the
// score).
void hockeyFinal(Frame &f, Team t, const HockeyState &s, const TeamView &v, uint32_t ms, uint32_t slotStartMs) {
  if (v.held && s.sogKnown) {
    const uint32_t cycleMs = HK_HOLD_FINAL_MS + HK_HOLD_SUM_MS;
    const uint32_t el = ms - slotStartMs;
    if (el % cycleMs >= HK_HOLD_FINAL_MS) {
      hkPeriodSummary(f, t, s, true);
      return;
    }
    hkFinal(f, t, s, (el / cycleMs) % 2 == 0 ? HkFinalLine::Status : HkFinalLine::Record);
    return;
  }
  hkFinal(f, t, s, ms % (HK_FINAL_STATUS_MS + HK_FINAL_RECORD_MS) < HK_FINAL_STATUS_MS ? HkFinalLine::Status
                                                                                      : HkFinalLine::Record);
}

void hockeyPeek(Frame &f, Team t, const HockeyState &s, const TeamView &v) {
  if (v.brk) {
    hkLive(f, t, s, HkLine::End, "", 0);
  } else if (v.stale) {
    HockeyState h = s;
    h.clock[0] = 0;
    hkLive(f, t, h, HkLine::Clock, "", 0);
  } else {
    hkLive(f, t, s, HkLine::Clock, "", 0);
  }
}

// ---------------------------------------------------------------- weather (tools/mockups/weather.py, 1:1)
constexpr int WX_FEELS_MIN_DIFF = 3;   // feels-like shown when at least this far from the temperature
constexpr int WX_WIND_GAP = 3;         // between "WIND", the speed and "MPH": with the font's space the line is 65 px
constexpr int FC_ICON_X = 22, FC_HI_R = 48, FC_LO_R = 62;

void drawIcon(Frame &f, WxIcon kind, int x, int y, int scale = 1) {
  const Icon &icon = WX_ICONS[(int)kind];
  for (int i = 0; i < icon.count; i++) {
    const IconPx &p = icon.px[i];
    f.rect(x + p.x * scale, y + p.y * scale, x + p.x * scale + scale - 1, y + p.y * scale + scale - 1, p.color);
  }
}

// The icon at 2x, the temperature in B16 (B12 when wider than 23 px), degree and F in grey when they fit, and one line:
// page 1 the wind, page 2 the feels-like temperature or the humidity (neither known: page 1 stays).
void weatherNow(Frame &f, const LocalWx &w, int page) {
  f.clear();
  drawIcon(f, wmoKind(w.code, w.day), 1, 1, 2);
  char temp[8];
  snprintf(temp, sizeof temp, "%d", w.temp);
  const bool big = textWidth(temp, FONT_B16, 1, 2) <= 23;
  const Font &font = big ? FONT_B16 : FONT_B12;
  const int sp = big ? 2 : 1;
  int wide = textWidth(temp, font, 1, sp) + 2 + 2 + 1 + 5;
  const bool unit = wide <= 34;
  if (!unit) wide = textWidth(temp, font, 1, sp);
  const int x = drawText(f, temp, 30 + (34 - wide) / 2, 2, COLOR_WHITE, font, 1, sp);   // wide <= 34 for any parsed value
  if (unit) drawText(f, "*F", x, 2, COLOR_GRAY);

  char line[24] = "";
  if (page == 1) {
    if (w.haveFeels && abs(w.feels - w.temp) >= WX_FEELS_MIN_DIFF) snprintf(line, sizeof line, "FEELS %d", w.feels);
    else if (w.haveRh) snprintf(line, sizeof line, "HUMID %u%%", (unsigned)w.rh);
  }
  if (!line[0] && w.haveWind) {
    char speed[8];
    snprintf(speed, sizeof speed, "%d", w.wind);
    const TextPart full[3] = {{"WIND", &FONT_B8, COLOR_WHITE, 0},
                              {speed, &FONT_B8, COLOR_WHITE, WX_WIND_GAP},
                              {"MPH", &FONT_B8, COLOR_WHITE, WX_WIND_GAP}};
    if (textWidth("WIND") + textWidth(speed) + textWidth("MPH") + 2 * WX_WIND_GAP <= FRAME_W - 2) {
      drawGroup(f, full, 3, 30);
      return;
    }
    snprintf(line, sizeof line, "WIND %d", w.wind);   // three digits
  }
  drawTextCentered(f, line[0] ? line : "WIND --", 23, COLOR_WHITE);
}

// A row per day. Page 1: day, icon, high, low (a wide low pushes the high left, and a high close to the icon drops it).
// Page 2, when a chance of precipitation is known for any day: the rain icon (snow on a snow day) and the chance.
void forecast(Frame &f, const LocalWx &w, int page) {
  f.clear();
  bool anyPop = false;
  for (int i = 0; i < w.days; i++) anyPop = anyPop || w.daily[i].pop >= 0;
  for (int i = 0; i < w.days; i++) {
    const WxDay &d = w.daily[i];
    const int y = 1 + i * 11;
    const WxIcon kind = wmoKind(d.code, true);
    drawText(f, d.dow, 1, y, COLOR_GRAY);
    if (page == 1 && anyPop) {
      char pop[8] = "--";
      if (d.pop >= 0) snprintf(pop, sizeof pop, "%d%%", d.pop);
      drawIcon(f, kind == WxIcon::Snow ? WxIcon::Snow : WxIcon::Rain, FC_ICON_X, y - 1);
      drawTextRight(f, pop, FC_LO_R, y, COLOR_WHITE);
      continue;
    }
    char hi[8] = "--", lo[8] = "--";
    if (d.haveHi) snprintf(hi, sizeof hi, "%d", d.hi);
    if (d.haveLo) snprintf(lo, sizeof lo, "%d", d.lo);
    int hiR = FC_LO_R + 1 - textWidth(lo) - 3;
    if (hiR > FC_HI_R) hiR = FC_HI_R;
    if (hiR + 1 - textWidth(hi) >= FC_ICON_X + ICON_W + 1) drawIcon(f, kind, FC_ICON_X, y - 1);
    drawTextRight(f, hi, hiR, y, COLOR_WHITE);
    drawTextRight(f, lo, FC_LO_R, y, COLOR_TEAL);
  }
}

// ---------------------------------------------------------------- sun and moon (tools/mockups/weather.py, 1:1)
constexpr int SKY_VALUE_R = 62, MOON_X = 3, MOON_Y = 12, MOON_D = 18;

// A row of the sun page: the label, and the time at the right. A time that would touch the label loses its space and M
// ("10:46 PM" -> "10:46P").
void sunRow(Frame &f, const char *label, uint32_t color, const char *value, int y) {
  drawText(f, label, 1, y, color);
  char time[12];
  snprintf(time, sizeof time, "%s", value);
  char *space = strchr(time, ' ');
  if (space && SKY_VALUE_R + 1 - textWidth(time) < 1 + textWidth(label) + 1) {
    space[0] = space[1];
    space[1] = 0;
  }
  drawTextRight(f, time, SKY_VALUE_R, y, COLOR_WHITE);
}

// The moon's disc, lit on the right while it grows (as seen from the north), the unlit part dark grey. Under 4 % nothing
// is lit, over 97 % everything; a crescent is never thinner than 2 px. Single precision: the chip has that in hardware.
void moonDisc(Frame &f, int x, int y, int d, int pct, bool waxing) {
  const float r = d / 2.0f;
  const float k = 1.0f - 2.0f * (pct / 100.0f);
  for (int j = 0; j < d; j++) {
    const float yy = j + 0.5f - r;
    const float hw = sqrtf(fmaxf(0.0f, r * r - yy * yy));
    const float edge = fminf(k * hw, hw - 2.0f);
    for (int i = 0; i < d; i++) {
      const float xx = i + 0.5f - r;
      if (fabsf(xx) > hw + 0.15f) continue;
      const bool lit = pct > 3 && (pct > 97 || (waxing ? xx : -xx) > edge);
      f.set(x + i, y + j, lit ? COLOR_MOON : COLOR_DGRAY);
    }
  }
}

// Page 1 the sun, page 2 the moon.
void skyCard(Frame &f, const SkyView &v, int page) {
  f.clear();
  f.rect(0, 0, FRAME_W - 1, 9, COLOR_NAVY);
  if (page == 0) {
    drawTextCentered(f, "SUN", 1, COLOR_YELLOW);
    sunRow(f, "RISE", COLOR_YELLOW, v.rise, 12);
    sunRow(f, "SET", COLOR_AMBER, v.set, 23);
    return;
  }
  drawTextCentered(f, "MOON", 1, COLOR_MOON);
  moonDisc(f, MOON_X, MOON_Y, MOON_D, v.moonPct, v.waxing);
  if (v.moonPct == 0 || v.moonPct >= 100) {   // one word beside the disc
    const char *word = v.moonPct ? "FULL" : "NEW";
    drawText(f, word, 24 + (39 - textWidth(word)) / 2, 17, COLOR_WHITE);
    return;
  }
  char pct[8];
  snprintf(pct, sizeof pct, "%u%%", (unsigned)v.moonPct);
  drawText(f, pct, 26 + (36 - textWidth(pct)) / 2, 12, COLOR_WHITE);
  const char *word = v.waxing ? "WAXING" : "WANING";
  drawText(f, word, 24 + (39 - textWidth(word)) / 2, 23, COLOR_GRAY);
}

// ---------------------------------------------------------------- weather alerts (tools/mockups/weather.py, 1:1)
constexpr double ALERT_RAIL_DIM = 0.35;   // the rails in the dim part of their pulse

// Every word of the National Weather Service's event names wider than ALERT_ROW_W, and its short form.
const struct {
  const char *word, *shortForm;
} NWS_SHORT[] = {{"THUNDERSTORM", "T-STORM"},  {"TEMPERATURE", "TEMP"},    {"CONDITIONS", "CONDX"},
                 {"ADMINISTRATIVE", "ADMIN"},  {"ENFORCEMENT", "ENFORCE"}, {"RADIOLOGICAL", "RADIATION"},
                 {"STAGNATION", "STAGNANT"},   {"EARTHQUAKE", "QUAKE"},    {"EVACUATION", "EVACUATE"},
                 {"HYDROLOGIC", "HYDRO"},      {"DEPRESSION", "DEPRESSN"}, {"STATEMENT", "STATEMNT"}};

// Two 2 px rails in the level's color. Page 0: the event, the last row (WARNING, WATCH, ADVISORY) in that color. Page 1:
// when it ends.
void alertCard(Frame &f, const Alert &a, int64_t now, int page, bool bright) {
  f.clear();
  const uint32_t color = a.level == AlertLevel::Warning ? COLOR_RED
                         : a.level == AlertLevel::Watch ? COLOR_AMBER
                                                        : COLOR_YELLOW;
  const uint32_t rail = bright ? color : dimColor(color, ALERT_RAIL_DIM);
  f.rect(0, 0, 1, FRAME_H - 1, rail);
  f.rect(FRAME_W - 2, 0, FRAME_W - 1, FRAME_H - 1, rail);
  if (page == 0) {
    char rows[3][32];
    const int n = alertRows(a.event, rows);
    for (int i = 0; i < n; i++)
      drawTextCentered(f, rows[i], 1 + (3 - n) * 5 + i * 11, i == n - 1 ? color : COLOR_WHITE);
    return;
  }
  char rows[3][16];
  alertWhen(a, now, rows);
  for (int i = 0; i < 3; i++) drawTextCentered(f, rows[i], 1 + i * 11, i ? COLOR_WHITE : COLOR_GRAY);
}

void hockeyNext(Frame &f, Team t, const HockeyState &s, int64_t now, uint32_t ms, bool today) {
  HkNextLine steps[3];
  int n = 0;
  steps[n++] = today ? HkNextLine::GameDay : HkNextLine::Day;
  steps[n++] = HkNextLine::Time;
  if (isAhl(t)) steps[n++] = HkNextLine::HomeAway;
  hkNext(f, t, s, now, steps[(ms / NEXT_LINE_MS) % (uint32_t)n]);
}

}  // namespace

void AltTracker::update(const KeptBoard &k, const EventEnd &e, uint32_t nowMs) {
  const TeamList teams = k.b.list();
  keepOnly(teams.t, teams.n);
  static const HockeyState none;
  const HockeyState *ahl = &none;
  for (int i = 0; i < k.b.n; i++) {
    const Team t = k.b.blocks[i].team;
    if (!isHockey(t)) continue;
    Track &tr = t_.get(t);
    const HockeyState &s = k.b.blocks[i].hk;
    if (isAhl(t)) ahl = &s;
    if (!s.valid || s.state != GameState::In) {
      tr.seen = false;
      continue;
    }
    const bool shootout = s.so || !strcmp(s.per, "SO");
    if (tr.seen && !shootout && !strcmp(tr.prevAbbr, s.oppAbbr) && s.oppScore > tr.prevOpp) {
      tr.goalOn = true;
      tr.goalStartMs = nowMs;
    }
    tr.seen = true;
    snprintf(tr.prevAbbr, sizeof tr.prevAbbr, "%s", s.oppAbbr);
    tr.prevOpp = s.oppScore;
  }
  ahlPp_.step(*ahl, nowMs);
  for (const Team t : teams) {   // over is over: the stamps come round again after 49 days
    Track *tr = t_.find(t);
    if (!tr) continue;
    if (!oppGoal(t, nowMs)) tr->goalOn = false;
    if (!scorer(t, nowMs)) tr->scorerOn = false;
  }
  Track *scored = e.valid && e.anim == AnimId::HockeyGoal ? t_.find(e.team) : nullptr;
  if (scored) {
    scored->scorerOn = true;
    scored->scorerEndMs = e.endMs;
  }
}

bool AltTracker::oppGoal(Team t, uint32_t nowMs) const {
  const Track *tr = t_.find(t);
  return tr && tr->goalOn && (uint32_t)(nowMs - tr->goalStartMs) < HK_OPP_GOAL_MS;
}

bool AltTracker::scorer(Team t, uint32_t nowMs) const {
  const Track *tr = t_.find(t);
  return tr && tr->scorerOn && (uint32_t)(nowMs - tr->scorerEndMs) < HK_SCORER_WINDOW_MS;
}

void SlotClock::update(const Card &c, bool brk, uint32_t nowMs, uint32_t slot) {
  const bool same = have_ && sameCard(c, cur_) && brk == brk_ && slot == slot_ && (int32_t)(nowMs - start_) >= 0;
  if (!same) start_ = nowMs;
  cur_ = c;
  brk_ = brk;
  slot_ = slot;
  have_ = true;
}

int alertRows(const char *event, char rows[3][32]) {
  int n = 0;
  const char *s = event ? event : "";
  while (*s) {
    while (*s == ' ') s++;
    if (!*s) break;
    const size_t len = strcspn(s, " ");
    char word[32];
    size_t take = len < sizeof word ? len : sizeof word - 1;
    for (size_t i = 0; i < take; i++) word[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 'a' + 'A') : s[i];
    word[take] = 0;
    s += len;
    for (const auto &e : NWS_SHORT)
      if (!strcmp(word, e.word)) snprintf(word, sizeof word, "%s", e.shortForm);
    while (textWidth(word) > ALERT_ROW_W) word[strlen(word) - 1] = 0;   // not in the table: cut, never past the rails
    if (n) {
      char joined[64];
      snprintf(joined, sizeof joined, "%s %s", rows[n - 1], word);
      if (textWidth(joined) <= ALERT_ROW_W) {   // that wide is far shorter than a row's buffer
        memcpy(rows[n - 1], joined, sizeof rows[0] - 1);
        rows[n - 1][sizeof rows[0] - 1] = 0;
        continue;
      }
    }
    // A fourth row takes the third one's place: the first two and the last stay.
    if (n < 3) n++;
    memcpy(rows[n - 1], word, sizeof word);
  }
  return n;
}

void alertWhen(const Alert &a, int64_t now, char rows[3][16]) {
  const bool ahead = a.from > now;
  const int64_t t = ahead ? a.from : a.until;
  if (!t) {
    snprintf(rows[0], sizeof rows[0], "UNTIL");
    snprintf(rows[1], sizeof rows[1], "FURTHER");
    snprintf(rows[2], sizeof rows[2], "NOTICE");
    return;
  }
  snprintf(rows[0], sizeof rows[0], "%s", ahead ? "FROM" : "UNTIL");
  formatTime12(t, rows[1], sizeof rows[1]);
  const LocalTime today = toLocal(now);
  int days = 0;   // calendar days ahead in the board's zone; 7 = more than 6
  while (days < 7 && t >= localToEpoch(today.year, today.month, today.day, 0, 0, 0, days + 1)) days++;
  char day[16];   // "SUN 12/6"
  formatDay(t, day, sizeof day);
  if (days == 0) snprintf(rows[2], sizeof rows[2], "TODAY");
  else if (days < 7) snprintf(rows[2], sizeof rows[2], "%.3s", day);
  else snprintf(rows[2], sizeof rows[2], "%.11s", day + 4);
}

WxIcon wmoKind(int code, bool day) {
  if (code == 0 || code == 1) return day ? WxIcon::Clear : WxIcon::ClearNight;
  if (code == 2) return day ? WxIcon::Partly : WxIcon::PartlyNight;
  if (code == 45 || code == 48) return WxIcon::Fog;
  if (code >= 51 && code <= 57) return WxIcon::Drizzle;
  if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) return WxIcon::Rain;
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return WxIcon::Snow;
  if (code >= 95 && code <= 99) return WxIcon::Thunder;
  return WxIcon::Cloudy;   // 3 overcast, and anything unknown
}

void renderCard(Frame &f, const Card &c, const KeptBoard &k, const PhaseTracker &p, const AltTracker &alt, int64_t now,
                uint32_t ms, uint32_t slotStartMs, const LocalWx *wx, const SkyView *sky, const AlertShow *alerts) {
  if (c.kind == CardKind::Alert || c.kind == CardKind::AlertNew) {
    const uint32_t el = ms - slotStartMs;
    const Alert *a = alerts && now ? alerts->at(el) : nullptr;
    const bool bright = c.kind != CardKind::AlertNew || el % ALERT_PULSE_MS < ALERT_PULSE_ON_MS;
    if (!a) f.clear();
    else alertCard(f, *a, now, el % IDLE_ALERT_MS / ALERT_PAGE_MS, bright);
    return;
  }
  if (c.kind == CardKind::Sky) {
    if (!sky || !sky->have) f.clear();
    else skyCard(f, *sky, (uint32_t)(ms - slotStartMs) / SKY_PAGE_MS % 2);
    return;
  }
  if (c.kind == CardKind::Weather || c.kind == CardKind::Forecast) {
    const int page = (uint32_t)(ms - slotStartMs) / WX_PAGE_MS % 2;
    if (!wx || !wx->have) f.clear();
    else if (c.kind == CardKind::Weather) weatherNow(f, *wx, page);
    else forecast(f, *wx, page);
    return;
  }
  if (c.kind == CardKind::None || (c.kind != CardKind::Clock && !isTeam(c.team))) {
    f.clear();
    return;
  }
  if (c.kind == CardKind::Clock) {
    const LocalTime lt = toLocal(now);
    hkClockCard(f, c.team, lt.hour, lt.minute);
    return;
  }
  const TeamView &v = p.view(c.team);
  if (isLeague(c.team, League::Nfl)) {
    billsCard(f, c, k, v, now, ms, slotStartMs);
    return;
  }
  const HockeyState &s = hockeyOf(k.b, c.team);
  switch (c.kind) {
    case CardKind::Live: hockeyLive(f, c.team, s, v, alt, ms, slotStartMs); break;
    case CardKind::Peek: hockeyPeek(f, c.team, s, v); break;
    case CardKind::Final: hockeyFinal(f, c.team, s, v, ms, slotStartMs); break;
    case CardKind::Today: hockeyNext(f, c.team, s, now, ms, true); break;
    case CardKind::Next: hockeyNext(f, c.team, s, now, ms, false); break;
    case CardKind::AtGame: hkAtGame(f, c.team, s); break;
    default: f.clear(); break;
  }
}
