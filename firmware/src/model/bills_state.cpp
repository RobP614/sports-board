#include "bills_state.h"

#include <ArduinoJson.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../render/frame.h"
#include "parse_util.h"

static int clampTo(int v) { return v < 0 ? 0 : (v > 3 ? 3 : v); }

bool parseBillsObject(JsonObjectConst root, BillsState &out) {
  if (root.isNull()) return false;

  BillsState s;
  const char *st = root["state"] | "";
  if (!strcmp(st, "in")) s.state = GameState::In;
  else if (!strcmp(st, "pre")) s.state = GameState::Pre;
  else if (!strcmp(st, "post")) s.state = GameState::Post;
  else if (!strcmp(st, "none")) s.state = GameState::None;
  else return false;

  s.bufScore = root["buf"]["score"] | 0;
  s.bufTo = clampTo(root["buf"]["to"] | 0);
  copyStr(s.bufRec, sizeof s.bufRec, root["buf"]["rec"] | "");

  copyStr(s.oppAbbr, sizeof s.oppAbbr, root["opp"]["abbr"] | "");
  copyStr(s.oppName, sizeof s.oppName, root["opp"]["name"] | "");
  s.oppScore = root["opp"]["score"] | 0;
  s.oppTo = clampTo(root["opp"]["to"] | 0);
  s.oppBg = parseHex(root["opp"]["bg"] | (const char *)nullptr, s.oppBg);
  s.oppFg = parseHex(root["opp"]["fg"] | (const char *)nullptr, s.oppFg);

  s.home = root["home"] | false;
  copyStr(s.q, sizeof s.q, root["q"] | "");
  copyStr(s.clock, sizeof s.clock, root["clock"] | "");
  const char *p = root["poss"] | "";
  s.poss = !strcmp(p, "BUF") ? Poss::Buf : (!strcmp(p, "OPP") ? Poss::Opp : Poss::None);
  copyStr(s.dd, sizeof s.dd, root["dd"] | "");
  copyStr(s.spot, sizeof s.spot, root["spot"] | "");
  s.redzone = root["redzone"] | false;
  s.brk = parseBreak(root["brk"] | "");

  copyStr(s.eventId, sizeof s.eventId, root["event"]["id"] | "");
  copyStr(s.eventType, sizeof s.eventType, root["event"]["type"] | "");
  copyStr(s.eventKind, sizeof s.eventKind, root["event"]["kind"] | "");

  copyStr(s.nextDay, sizeof s.nextDay, root["next"]["day"] | "");
  copyStr(s.nextTime, sizeof s.nextTime, root["next"]["time"] | "");
  copyStr(s.nextOpp, sizeof s.nextOpp, root["next"]["opp"] | "");
  copyStr(s.nextTv, sizeof s.nextTv, root["next"]["tv"] | "");
  s.nextKickoff = root["next"]["kickoff"] | (int64_t)0;

  s.poll = clampPollSeconds(root["poll"] | s.poll);
  s.ts = root["ts"] | (int64_t)0;
  s.stale = root["stale"] | false;
  s.valid = true;
  out = s;
  return true;
}

bool parseBills(const char *json, size_t len, BillsState &out) {
  JsonDocument doc;
  if (!json || deserializeJson(doc, json, len)) return false;
  return parseBillsObject(doc.as<JsonObjectConst>(), out);
}

bool parseBoard(const char *json, size_t len, BillsState &out) {
  JsonDocument doc;
  if (!json || deserializeJson(doc, json, len)) return false;
  JsonObjectConst root = doc.as<JsonObjectConst>();
  if (root.isNull() || !root["bills"].is<JsonObjectConst>()) return false;
  BillsState s;
  if (!parseBillsObject(root["bills"].as<JsonObjectConst>(), s)) return false;
  // The envelope's ts/poll win when present; otherwise the block's own values stay.
  if (root["ts"].is<int64_t>()) s.ts = root["ts"].as<int64_t>();
  if (root["poll"].is<int>()) s.poll = clampPollSeconds(root["poll"].as<int>());
  out = s;
  return true;
}

bool parseBoardAll(const char *json, size_t len, BoardState &out) {
  JsonDocument doc;
  if (!json || deserializeJson(doc, json, len)) return false;
  JsonObjectConst root = doc.as<JsonObjectConst>();
  if (root.isNull()) return false;

  BoardState b;
  if (root["ts"].is<int64_t>()) b.ts = root["ts"].as<int64_t>();
  if (root["poll"].is<int>()) b.poll = clampPollSeconds(root["poll"].as<int>());

  b.stale = root["stale"] | false;
  {
    const Team def[3] = {Team::Amerks, Team::Bills, Team::Sabres};
    bool seen[3] = {false, false, false};
    int n = 0;
    JsonArrayConst ord = root["order"].as<JsonArrayConst>();
    for (JsonVariantConst v : ord) {
      const char *k = v.as<const char *>();
      if (!k) continue;
      int t = !strcmp(k, "bills") ? (int)Team::Bills
            : !strcmp(k, "sabres") ? (int)Team::Sabres
            : !strcmp(k, "roc") ? (int)Team::Amerks : -1;
      if (t < 0 || seen[t] || n >= 3) continue;
      seen[t] = true;
      b.order[n++] = (Team)t;
    }
    for (int i = 0; i < 3 && n < 3; i++)
      if (!seen[(int)def[i]]) b.order[n++] = def[i];
  }

  bool any = false;
  if (root["bills"].is<JsonObjectConst>()) {
    BillsState bs;
    if (parseBillsObject(root["bills"].as<JsonObjectConst>(), bs)) {
      // Same envelope rule as parseBoard: top-level ts/poll win when present.
      if (root["ts"].is<int64_t>()) bs.ts = b.ts;
      if (root["poll"].is<int>()) bs.poll = b.poll;
      b.bills = bs;
      b.billsOk = true;
      any = true;
    }
  }
  if (root["sabres"].is<JsonObjectConst>() && parseHockeyObject(root["sabres"].as<JsonObjectConst>(), b.sabres))
    any = true;
  if (root["roc"].is<JsonObjectConst>() && parseHockeyObject(root["roc"].as<JsonObjectConst>(), b.roc)) any = true;
  if (!any) return false;
  out = b;
  return true;
}

const char *quarterText(const char *q) {
  if (!q) return "";
  if (!strcmp(q, "Q1")) return "1ST";
  if (!strcmp(q, "Q2")) return "2ND";
  if (!strcmp(q, "Q3")) return "3RD";
  if (!strcmp(q, "Q4")) return "4TH";
  if (q[0] == 'O' && q[1] == 'T') return "OT";
  return q;
}

void downLineText(const char *dd, char *out, size_t outSize, int maxWidth) {
  if (outSize == 0) return;
  char buf[48];
  size_t n = 0;
  const char *p = dd ? dd : "";
  while (*p && n < sizeof buf - 5) {
    if (!strncmp(p, " & ", 3)) {
      memcpy(buf + n, " AND ", 5);
      n += 5;
      p += 3;
    } else {
      buf[n++] = *p++;
    }
  }
  buf[n] = 0;
  if (textWidth(buf, FONT_B8) > maxWidth) {
    char *a = strstr(buf, " AND ");
    if (a) memmove(a + 1, a + 5, strlen(a + 5) + 1);   // " AND " -> " "
  }
  copyStr(out, outSize, buf);
}

BillsBreak parseBreak(const char *v) {
  if (!v) return BillsBreak::None;
  if (!strcmp(v, "tv")) return BillsBreak::Tv;
  if (!strcmp(v, "to_buf")) return BillsBreak::ToBuf;
  if (!strcmp(v, "to_opp")) return BillsBreak::ToOpp;
  if (!strcmp(v, "2min")) return BillsBreak::TwoMin;
  if (!strcmp(v, "endq")) return BillsBreak::EndQ;
  return BillsBreak::None;
}

void breakLabel(const BillsState &s, char *out, size_t outSize) {
  if (!out || outSize == 0) return;
  const char *txt = "";
  char end[16];
  switch (s.brk) {
    case BillsBreak::Tv: txt = "TV BREAK"; break;
    case BillsBreak::ToBuf:
    case BillsBreak::ToOpp: txt = "TIMEOUT"; break;
    case BillsBreak::TwoMin: txt = "2 MIN WARN"; break;
    case BillsBreak::EndQ: {
      static const char *const ORD[] = {"1ST", "2ND", "3RD", "4TH"};
      int q = 0;   // 1..4, 5 = OT
      if (s.q[0] == 'Q' && s.q[1] >= '1' && s.q[1] <= '4' && !s.q[2]) q = s.q[1] - '0';
      else if (s.q[0] == 'O' && s.q[1] == 'T') q = 5;
      const bool advanced = s.clock[0] && strcmp(s.clock, "0:00") != 0 && strcmp(s.clock, "00:00") != 0;
      if (advanced && q > 1) q--;
      if (q >= 1 && q <= 4) snprintf(end, sizeof end, "END %s", ORD[q - 1]);
      else if (q == 5) snprintf(end, sizeof end, "END OT");
      else snprintf(end, sizeof end, "END");
      txt = end;
      break;
    }
    default: break;
  }
  copyStr(out, outSize, txt);
}

int clampPollSeconds(int poll) { return poll < 3 ? 3 : (poll > 21600 ? 21600 : poll); }

const char *gameStateName(GameState s) {
  switch (s) {
    case GameState::Pre: return "pre";
    case GameState::In: return "in";
    case GameState::Post: return "post";
    default: return "none";
  }
}
