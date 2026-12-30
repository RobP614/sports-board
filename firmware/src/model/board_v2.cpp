#include "board_v2.h"

#include <ArduinoJson.h>
#include <new>

#include "parse_util.h"

void TeamBlock::reset(Team t) {
  team = t;
  gid[0] = nextGid[0] = 0;
  start = 0;
  if (isNfl()) new (&nfl) BillsState();
  else new (&hk) HockeyState();
}

TeamBlock *BoardState::add(Team t) {
  if (TeamBlock *b = find(t)) return b;
  if (n >= MAX_TEAMS || !isTeam(t)) return nullptr;
  blocks[n].reset(t);
  return &blocks[n++];
}

void BoardState::clear() {   // add() resets a block before it is used
  ts = 0;
  poll = 30;
  stale = false;
  n = 0;
}

TeamList BoardState::list() const {
  TeamList l;
  for (int i = 0; i < n; i++) l.add(blocks[i].team);
  return l;
}

bool BoardState::anyValid() const {
  for (int i = 0; i < n; i++)
    if (blocks[i].valid()) return true;
  return false;
}

const BillsState &billsOf(const BoardState &b) {
  static const BillsState none;
  const TeamBlock *t = b.find(Team::Bills);
  return t ? t->nfl : none;
}

const HockeyState &hockeyOf(const BoardState &b, Team t) {
  static const HockeyState none;
  const TeamBlock *k = isHockey(t) ? b.find(t) : nullptr;
  return k ? k->hk : none;
}

bool parseBoardV2(const char *json, size_t len, BoardState &out) {
  JsonDocument doc;
  if (!json || deserializeJson(doc, json, len)) return false;
  JsonObjectConst root = doc.as<JsonObjectConst>();
  if ((root["v"] | 0) != 2 || !root["teams"].is<JsonArrayConst>()) return false;

  out.ts = root["ts"] | (int64_t)0;
  out.poll = clampPollSeconds(root["poll"] | 30);
  out.stale = root["stale"] | false;
  out.n = 0;
  for (JsonVariantConst v : root["teams"].as<JsonArrayConst>()) {
    JsonObjectConst o = v.as<JsonObjectConst>();
    const Team t = teamById(o["id"] | "");
    if (t == Team::None || out.find(t)) continue;
    TeamBlock *b = out.add(t);
    if (!b) break;
    if (!(b->isNfl() ? parseBillsObject(o, b->nfl) : parseHockeyObject(o, b->hk))) {
      out.n--;
      continue;
    }
    if (b->isNfl()) b->nfl.ts = out.ts;
    copyStr(b->gid, sizeof b->gid, o["gid"] | "");
    copyStr(b->nextGid, sizeof b->nextGid, o["next"]["gid"] | "");
    b->start = o["start"] | (int64_t)0;
  }
  return true;
}
