#include "hockey_state.h"

#include <string.h>

#include "bills_state.h"
#include "parse_util.h"

bool parseHockeyObject(JsonObjectConst root, HockeyState &out) {
  if (root.isNull()) return false;

  HockeyState s;
  const char *st = root["state"] | "";
  if (!strcmp(st, "in")) s.state = GameState::In;
  else if (!strcmp(st, "pre")) s.state = GameState::Pre;
  else if (!strcmp(st, "post")) s.state = GameState::Post;
  else if (!strcmp(st, "none")) s.state = GameState::None;
  else return false;

  s.detail = root["detail"] | false;
  s.home = root["home"] | false;

  s.usScore = root["us"]["score"] | 0;
  copyStr(s.usRec, sizeof s.usRec, root["us"]["rec"] | "");
  copyStr(s.oppAbbr, sizeof s.oppAbbr, root["opp"]["abbr"] | "");
  s.oppScore = root["opp"]["score"] | 0;
  s.oppBg = parseHex(root["opp"]["bg"] | (const char *)nullptr, s.oppBg);

  copyStr(s.per, sizeof s.per, root["per"] | "");
  copyStr(s.clock, sizeof s.clock, root["clock"] | "");
  s.brk = root["brk"] | false;

  if (root["pp"].is<JsonObjectConst>()) {
    const char *side = root["pp"]["side"] | "";
    s.pp = !strcmp(side, "us") ? PpSide::Us : (!strcmp(side, "opp") ? PpSide::Opp : PpSide::None);
    if (s.pp != PpSide::None) copyStr(s.ppClock, sizeof s.ppClock, root["pp"]["clock"] | "");
  }

  if (root["so"].is<JsonObjectConst>()) {
    s.so = true;
    s.soUs = root["so"]["us"] | 0;
    s.soOpp = root["so"]["opp"] | 0;
  }

  if (root["sog"].is<JsonObjectConst>() && root["sog"]["us"].is<int>() && root["sog"]["opp"].is<int>()) {
    s.sogUs = root["sog"]["us"];
    s.sogOpp = root["sog"]["opp"];
    s.sogKnown = s.sogUs >= 0 && s.sogOpp >= 0;
  }

  if (root["perSum"].is<JsonObjectConst>()) {
    JsonObjectConst ps = root["perSum"];
    const char *pl = ps["per"] | "";
    const bool labelOk = !strcmp(pl, "1ST") || !strcmp(pl, "2ND") || !strcmp(pl, "3RD") || !strcmp(pl, "OT");
    const auto pair = [](JsonObjectConst o, int &us, int &opp) {
      if (!o["us"].is<int>() || !o["opp"].is<int>()) return false;
      us = o["us"];
      opp = o["opp"];
      return us >= 0 && opp >= 0;
    };
    if (labelOk) {
      s.sumGoalsKnown = ps["goals"].is<JsonObjectConst>() && pair(ps["goals"], s.sumGoalsUs, s.sumGoalsOpp);
      s.sumSogKnown = ps["sog"].is<JsonObjectConst>() && pair(ps["sog"], s.sumSogUs, s.sumSogOpp);
      // An unknown label or no usable count is no summary at all: a period with nothing to show is skipped.
      if (s.sumGoalsKnown || s.sumSogKnown) copyStr(s.sumPer, sizeof s.sumPer, pl);
      else s.sumGoalsUs = s.sumGoalsOpp = s.sumSogUs = s.sumSogOpp = 0;
    }
  }

  if (root["ppc"].is<JsonObjectConst>()) {
    JsonObjectConst pc = root["ppc"];
    if (pc["us"].is<int>() && pc["opp"].is<int>() && pc["usGoals"].is<int>() && pc["oppGoals"].is<int>()) {
      const int a = pc["us"], b = pc["opp"], c = pc["usGoals"], d = pc["oppGoals"];
      if (a >= 0 && b >= 0 && c >= 0 && d >= 0) {
        s.ppcKnown = true;
        s.ppcUs = a;
        s.ppcOpp = b;
        s.ppcUsGoals = c;
        s.ppcOppGoals = d;
      }
    }
  }

  copyStr(s.eventId, sizeof s.eventId, root["event"]["id"] | "");
  copyStr(s.eventType, sizeof s.eventType, root["event"]["type"] | "");
  copyStr(s.who, sizeof s.who, root["event"]["who"] | "");
  copyStr(s.fin, sizeof s.fin, root["fin"] | "");
  s.endTs = readEndTs(root["endTs"]);

  if (root["next"].is<JsonObjectConst>()) {
    s.hasNext = true;
    s.nextStart = root["next"]["start"] | (int64_t)0;
    copyStr(s.nextDay, sizeof s.nextDay, root["next"]["day"] | "");
    copyStr(s.nextTime, sizeof s.nextTime, root["next"]["time"] | "");
    s.nextHome = root["next"]["home"] | false;
    copyStr(s.nextAbbr, sizeof s.nextAbbr, root["next"]["abbr"] | "");
    s.nextBg = parseHex(root["next"]["bg"] | (const char *)nullptr, s.nextBg);
  }

  s.poll = clampPollSeconds(root["poll"] | s.poll);
  copyStr(s.src, sizeof s.src, root["src"] | "");
  s.stale = root["stale"] | false;
  s.valid = true;
  out = s;
  return true;
}
