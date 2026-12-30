#pragma once
// Test access to a board's blocks by team, and the old three-team /board body (its saved replies are still test data for
// the block parsers).
#include <ArduinoJson.h>
#include <string.h>

#include "model/board_merge.h"

// The three original teams, in the order of the firmware's former Team enum (which used to decide ties).
static const TeamList THREE = {Team::Bills, Team::Sabres, Team::Amerks};

// The team's block; an empty board gets the three original teams' (invalid) blocks first.
inline TeamBlock &blockOf(BoardState &b, Team t) {
  if (b.n == 0)
    for (Team x : THREE) b.add(x);
  return *b.add(t);
}
inline HockeyState &hockeyOf(BoardState &b, Team t) { return blockOf(b, t).hk; }
inline BillsState &BILLS(BoardState &b) { return blockOf(b, Team::Bills).nfl; }
inline HockeyState &SABRES(BoardState &b) { return blockOf(b, Team::Sabres).hk; }
inline HockeyState &AMERKS(BoardState &b) { return blockOf(b, Team::Amerks).hk; }
inline const BillsState &BILLS(const BoardState &b) { return billsOf(b); }
inline const HockeyState &SABRES(const BoardState &b) { return hockeyOf(b, Team::Sabres); }
inline const HockeyState &AMERKS(const BoardState &b) { return hockeyOf(b, Team::Amerks); }

inline uint32_t &freshOf(KeptBoard &k, Team t) { return k.freshMs[&blockOf(k.b, t) - k.b.blocks]; }
inline uint32_t &emptySinceOf(KeptBoard &k, Team t) { return k.emptySinceMs[&blockOf(k.b, t) - k.b.blocks]; }

inline void mergeBoard(KeptBoard &k, const BoardState &fresh, uint32_t nowMs, int64_t now) {
  mergeBoard(k, fresh, THREE.t, THREE.n, nowMs, now);
}

// GET /board: blocks "bills" / "sabres" / "roc" (each parsed alone, invalid when missing or bad) in the order of "order"
// (unknown and repeated keys skipped, missing teams appended in the default order). False when no block is valid.
inline bool parseBoardAll(const char *json, size_t len, BoardState &out) {
  JsonDocument doc;
  if (!json || deserializeJson(doc, json, len)) return false;
  JsonObjectConst root = doc.as<JsonObjectConst>();
  if (root.isNull()) return false;
  BoardState b;
  if (root["ts"].is<int64_t>()) b.ts = root["ts"].as<int64_t>();
  if (root["poll"].is<int>()) b.poll = clampPollSeconds(root["poll"].as<int>());
  b.stale = root["stale"] | false;
  for (JsonVariantConst v : root["order"].as<JsonArrayConst>()) {
    const char *k = v | "";
    if (!strcmp(k, "bills")) b.add(Team::Bills);
    if (!strcmp(k, "sabres")) b.add(Team::Sabres);
    if (!strcmp(k, "roc")) b.add(Team::Amerks);
  }
  for (Team t : {Team::Amerks, Team::Bills, Team::Sabres}) b.add(t);
  if (parseBillsObject(root["bills"].as<JsonObjectConst>(), BILLS(b))) {
    if (root["ts"].is<int64_t>()) BILLS(b).ts = b.ts;   // the envelope wins, as in parseBoard
    if (root["poll"].is<int>()) BILLS(b).poll = b.poll;
  }
  parseHockeyObject(root["sabres"].as<JsonObjectConst>(), SABRES(b));
  parseHockeyObject(root["roc"].as<JsonObjectConst>(), AMERKS(b));
  if (!b.anyValid()) return false;
  out = b;
  return true;
}
