/** Composable GET /board?mock=1&bills=<case>&sabres=<case>&roc=<case> (dev only; see ALLOW_MOCK). */
import { composeBoard, emptyHockey, type BoardResponse, type GameIds, type HockeyBlock } from "./board";
import { buildBills, emptyResponse } from "./map";
import { MOCKS, MOCK_NAMES } from "./mocks";
import { mapRoc, parseSchedule, type RocInputs } from "./ht";
import { mapSabres } from "./nhl";
import { mapRocWeb, parseAmerksGames } from "./web_roc";
import type { Json } from "./types";

import schedule from "../test/fixtures/nhl/club-schedule-season-BUF.json";
import standings from "../test/fixtures/nhl/standings-now.json";
import landing441 from "../test/fixtures/nhl/landing-2026020441.json";
import landing462 from "../test/fixtures/nhl/landing-2026020462.json";
import landingFut481 from "../test/fixtures/nhl/landing-FUT-2026020481.json";
// Real captures of BUF @ SEA (2026020481, 2026-12-06): a minute after the first BUF goal (3rd, 17:45) and the 2nd intermission.
import landingLive from "../test/fixtures/nhl/live/20261207T031022Z-landing.json";
import landingInt from "../test/fixtures/nhl/live/20261207T024913Z-landing.json";

import ahlSchedule from "../test/fixtures/ahl/schedule-323.json";
import ahlStandings from "../test/fixtures/ahl/standings.json";
import clock416 from "../test/fixtures/ahl/game-1029416-gc-clock.json";
import clock424 from "../test/fixtures/ahl/game-1029424-gc-clock.json";
import clock424Live from "../test/fixtures/ahl/game-1029424-gc-clock-LIVE.json";
import clock424Int from "../test/fixtures/ahl/game-1029424-gc-clock-INT.json";
import clock448 from "../test/fixtures/ahl/game-1029448-gc-clock.json";
import clock477 from "../test/fixtures/ahl/game-1029477-gc-clock.json";
import sum416 from "../test/fixtures/ahl/game-1029416-statview-gameSummary.json";
import sum424 from "../test/fixtures/ahl/game-1029424-statview-gameSummary.json";
import sum448 from "../test/fixtures/ahl/game-1029448-statview-gameSummary.json";
// Plain import: wrangler.toml has a [[rules]] type = "Text" rule for *.html (works in vitest and `wrangler deploy`).
import amerksHtml from "../test/fixtures/ahl/amerks-games-excerpt.html";

const s = (iso: string): number => Math.floor(Date.parse(iso) / 1000);

/** Schedule copy with game `id` forced to `gameState` (the fixture schedule lists 462 as already OFF). */
function scheduleWith(id: number, gameState: string): Json {
  const sc = structuredClone(schedule) as Json;
  const g = sc.games.find((x: Json) => x.id === id);
  if (g) g.gameState = gameState;
  return sc;
}

export const LIVE_NOW = s("2026-12-05T03:15:00Z"); // the board's ts stamp for mocks without a Bills case

export interface NhlCase {
  nowS: number;
  schedule: Json;
  landing: Json;
  standings: Json;
}

const nhlCase = (now: string, landing: Json, sched: Json = structuredClone(schedule) as Json): NhlCase => ({
  nowS: s(now),
  schedule: sched,
  landing,
  standings,
});

/** The Sabres cases as upstream inputs (null = no game); /v2 maps the same inputs for any NHL team (mocks_v2.ts). */
export const NHL_CASES: Record<string, () => NhlCase | null> = {
  none: () => null,
  pre: () => nhlCase("2026-12-06T15:00:00Z", landingFut481),
  live: () => nhlCase("2026-12-07T03:10:30Z", landingLive, scheduleWith(2026020481, "LIVE")),
  int: () => nhlCase("2026-12-07T02:50:00Z", landingInt, scheduleWith(2026020481, "LIVE")),
  final_w: () => nhlCase("2026-12-05T04:45:00Z", landing462), // inside the win window
  final_so: () => nhlCase("2026-12-02T06:00:00Z", landing441),
};

const sabresBlock = (c: NhlCase | null): HockeyBlock => (c ? mapSabres(c.schedule, c.landing, c.standings, c.nowS) : emptyHockey("nhl"));

const clone = (x: unknown): Json => structuredClone(x) as Json;

/** The Amerks schedule as it looked at `nowS`: the listed games (captured as finals later) are turned back into unplayed rows. */
function rocRows(nowS: number, unplayed: string[] = []) {
  const raw = clone(ahlSchedule);
  for (const item of raw[0].sections[0].data) {
    if (!unplayed.includes(item.row.game_id)) continue;
    item.row.game_status = "7:00 pm EST";
    item.row.home_goal_count = "-";
    item.row.visiting_goal_count = "-";
  }
  return parseSchedule(raw, nowS);
}

const rocBlock = (nowS: number, unplayed: string[], over: Partial<RocInputs>, ids?: GameIds): HockeyBlock =>
  mapRoc({ rows: rocRows(nowS, unplayed), clock: null, nextClock: null, summary: null, standings: clone(ahlStandings), ...over }, nowS, ids);

/** Intermission after the 1st: only the first period's goals have been scored. */
function summaryAfterFirst(): Json {
  const sum = clone(sum424);
  sum.periods = sum.periods.map((p: Json) => (p.info.id === "1" ? p : { ...p, goals: [] }));
  return sum;
}

function liveHomeClock(): Json {
  const c = clone(clock448);
  Object.assign(c.GC.Clock, { status: "2", final: "0", period: "2", period_name: "2nd", progress: "10:00 2nd", game_clock: "00:10:00", home_goal_count: "2", visiting_goal_count: "1" });
  return c;
}

export interface RocCase {
  nowS: number;
  /** `ids`, when given, is filled with the upstream ids (/v2). */
  block: (ids?: GameIds) => HockeyBlock;
}

const rocCase = (now: string, unplayed: string[], over: () => Partial<RocInputs>): RocCase => {
  const nowS = s(now);
  return { nowS, block: (ids) => rocBlock(nowS, unplayed, over(), ids) };
};

export const ROC_CASES: Record<string, RocCase> = {
  none: { nowS: 0, block: () => emptyHockey("web") },
  pre_away: rocCase("2026-12-11T12:00:00-05:00", [], () => ({ clock: clone(clock477) })),
  live_away: rocCase("2026-12-02T20:30:00-05:00", ["1029424", "1029448"], () => ({ clock: clone(clock424Live), summary: clone(sum424) })),
  int_away: rocCase("2026-12-02T19:45:00-05:00", ["1029424", "1029448"], () => ({ clock: clone(clock424Int), summary: summaryAfterFirst() })),
  // 10 min after the end: inside the win window (WIN event)
  final_w: rocCase("2026-12-02T21:50:00-05:00", ["1029424", "1029448"], () => ({ clock: clone(clock424), summary: clone(sum424) })),
  final_so: rocCase("2026-11-29T22:00:00-05:00", ["1029416", "1029424", "1029448"], () => ({ clock: clone(clock416), summary: clone(sum416) })),
  final_home: rocCase("2026-12-05T20:30:00-05:00", [], () => ({ clock: clone(clock448), summary: clone(sum448) })),
  live_home: rocCase("2026-12-05T18:05:00-05:00", [], () => ({ clock: liveHomeClock(), summary: clone(sum448) })),
  // the capture time of the amerks.com excerpt
  web_next: {
    nowS: s("2026-12-05T11:00:00-05:00"),
    block: (ids) => {
      const now = s("2026-12-05T11:00:00-05:00");
      return mapRocWeb(parseAmerksGames(amerksHtml, now), now, ids);
    },
  },
};

export const BILLS_NONE = "none";

export const VALID = {
  bills: [BILLS_NONE, ...MOCK_NAMES],
  sabres: Object.keys(NHL_CASES),
  roc: Object.keys(ROC_CASES),
};

export const pick = <T>(table: Record<string, T>, name: string): T | undefined => (Object.hasOwn(table, name) ? table[name] : undefined);

/** Never throws for bad input: returns status 400 with the valid names. */
export function composeMock(params: URLSearchParams): { status: number; body: unknown } {
  const billsName = params.get("bills") ?? BILLS_NONE;
  const sabresName = params.get("sabres") ?? "none";
  const rocName = params.get("roc") ?? "none";

  const billsCase = billsName === BILLS_NONE ? undefined : pick(MOCKS, billsName);
  const sabres = pick(NHL_CASES, sabresName);
  const roc = pick(ROC_CASES, rocName);
  if ((billsName !== BILLS_NONE && !billsCase) || !sabres || !roc) {
    return { status: 400, body: { error: "unknown mock case", valid: VALID } };
  }

  // Time base: the Bills case's own clock when given, else the live-game instant.
  const nowMs = billsCase ? Date.parse(billsCase.now) : LIVE_NOW * 1000;
  const bills = billsCase ? buildBills(billsCase, nowMs) : { ...emptyResponse(nowMs), poll: 60 };
  const board: BoardResponse = composeBoard({ bills, sabres: sabresBlock(sabres()), roc: roc.block() }, nowMs);
  return { status: 200, body: board };
}
