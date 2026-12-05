/** Composable GET /board?mock=1&bills=<case>&sabres=<case>&roc=<case> (dev only; see ALLOW_MOCK). */
import { composeBoard, emptyHockey, type BoardResponse, type HockeyBlock } from "./board";
import { buildBills, emptyResponse } from "./map";
import { MOCKS, MOCK_NAMES } from "./mocks";
import { mapSabres } from "./nhl";
import type { Json } from "./types";

import schedule from "../test/fixtures/nhl/club-schedule-season-BUF.json";
import standings from "../test/fixtures/nhl/standings-now.json";
import landing441 from "../test/fixtures/nhl/landing-2026020441.json";
import landing462 from "../test/fixtures/nhl/landing-2026020462.json";
import landingFut481 from "../test/fixtures/nhl/landing-FUT-2026020481.json";
import landingInt from "../test/fixtures/nhl/landing-INT-462.json";
import landingLive from "../test/fixtures/nhl/landing-LIVE-462.json";

const s = (iso: string): number => Math.floor(Date.parse(iso) / 1000);

/** Schedule copy with game `id` forced to `gameState` (the fixture schedule lists 462 as already OFF). */
function scheduleWith(id: number, gameState: string): Json {
  const sc = structuredClone(schedule) as Json;
  const g = sc.games.find((x: Json) => x.id === id);
  if (g) g.gameState = gameState;
  return sc;
}

const LIVE_NOW = s("2026-12-05T03:15:00Z"); // mid second period of game 462

const SABRES: Record<string, () => HockeyBlock> = {
  none: () => emptyHockey("nhl"),
  pre: () => mapSabres(structuredClone(schedule) as Json, landingFut481, standings, s("2026-12-06T15:00:00Z")),
  live: () => mapSabres(scheduleWith(2026020462, "LIVE"), landingLive, standings, LIVE_NOW),
  int: () => mapSabres(scheduleWith(2026020462, "LIVE"), landingInt, standings, LIVE_NOW),
  final_w: () => mapSabres(structuredClone(schedule) as Json, landing462, standings, s("2026-12-05T06:00:00Z")),
  final_so: () => mapSabres(structuredClone(schedule) as Json, landing441, standings, s("2026-12-02T06:00:00Z")),
};

const ROC: Record<string, () => HockeyBlock> = { none: () => emptyHockey("web") }; // Phase 2 adds more

const BILLS_NONE = "none";

export const VALID = {
  bills: [BILLS_NONE, ...MOCK_NAMES],
  sabres: Object.keys(SABRES),
  roc: Object.keys(ROC),
};

const pick = <T>(table: Record<string, T>, name: string): T | undefined => (Object.hasOwn(table, name) ? table[name] : undefined);

/** Never throws for bad input: returns status 400 with the valid names. */
export function composeMock(params: URLSearchParams): { status: number; body: unknown } {
  const billsName = params.get("bills") ?? BILLS_NONE;
  const sabresName = params.get("sabres") ?? "none";
  const rocName = params.get("roc") ?? "none";

  const billsCase = billsName === BILLS_NONE ? undefined : pick(MOCKS, billsName);
  const sabres = pick(SABRES, sabresName);
  const roc = pick(ROC, rocName);
  if ((billsName !== BILLS_NONE && !billsCase) || !sabres || !roc) {
    return { status: 400, body: { error: "unknown mock case", valid: VALID } };
  }

  // Time base: the Bills case's own clock when given, else the live-game instant.
  const nowMs = billsCase ? Date.parse(billsCase.now) : LIVE_NOW * 1000;
  const bills = billsCase ? buildBills(billsCase, nowMs) : { ...emptyResponse(nowMs), poll: 60 };
  const board: BoardResponse = composeBoard({ bills, sabres: sabres(), roc: roc() }, nowMs);
  return { status: 200, body: board };
}
