import { describe, expect, it } from "vitest";
import { composeBoard } from "../src/board";
import { emptyHockey } from "../src/board";
import { buildBills } from "../src/map";
import { cases, expectValidContract } from "./helpers";
import { mapSabres } from "../src/nhl";
import nhlSchedule from "./fixtures/nhl/club-schedule-season-BUF.json";
// Real capture of BUF @ SEA (2026020481), 3rd period 17:45, the minute after BUF's first goal.
import nhlLandingLive from "./fixtures/nhl/live/20261207T031022Z-landing.json";
import nhlStandings from "./fixtures/nhl/standings-now.json";
import type { BillsResponse } from "../src/types";
import { mapRocWeb, parseAmerksGames } from "../src/web_roc";
import amerksExcerpt from "./fixtures/ahl/amerks-games-excerpt.html?raw";

const NOW = Date.parse("2026-12-05T18:00:00Z");

function billsOf(c: (typeof cases)[string]): BillsResponse {
  return buildBills({ scoreboard: c.scoreboard, team: c.team, summary: c.summary }, Date.parse(c.now));
}

const mk = (b: number, s: number, r: number, stale: [boolean, boolean, boolean] = [false, false, false]) => {
  const bills = { ...billsOf(Object.values(cases)[0]), poll: b, ...(stale[0] ? { stale: true } : {}) };
  const sabres = { ...emptyHockey("nhl"), poll: s, ...(stale[1] ? { stale: true } : {}) };
  const roc = { ...emptyHockey("web"), poll: r, ...(stale[2] ? { stale: true } : {}) };
  return composeBoard({ bills, sabres, roc }, NOW);
};

describe("composeBoard", () => {
  it("bills_block_matches_bills_contract", () => {
    const entries = Object.entries(cases);
    expect(entries.length).toBeGreaterThan(0);
    for (const [name, c] of entries) {
      const bills = billsOf(c);
      const board = composeBoard({ bills, sabres: emptyHockey("nhl"), roc: emptyHockey("web") }, NOW);
      expect(board.bills, name).toEqual(bills);
      expect(board.bills, name).toMatchObject(c.expected);
      expectValidContract(board.bills);
    }
  });

  it("order_is_fixed", () => {
    expect(mk(900, 900, 900).order).toEqual(["roc", "bills", "sabres"]);
  });

  it("poll_is_min", () => {
    expect(mk(900, 10, 21600).poll).toBe(10);
    expect(mk(1, 2, 3).poll).toBe(3);
    expect(mk(900, 3, 900).poll).toBe(3);
    expect(mk(99999, 99999, 99999).poll).toBe(21600);
  });

  it("stale_only_when_all_stale", () => {
    expect(mk(10, 10, 10, [true, false, false]).stale).toBeUndefined();
    expect(mk(10, 10, 10, [true, true, false]).stale).toBeUndefined();
    expect(mk(10, 10, 10, [true, true, true]).stale).toBe(true);
  });

  it("emptyHockey_shape", () => {
    expect(emptyHockey("espn")).toEqual({
      state: "none", detail: false, home: false,
      us: { score: 0, rec: "" }, opp: { abbr: "", score: 0, bg: "" },
      per: "", clock: "", brk: false, pp: null, so: null, sog: null, perSum: null, ppc: null, event: null, fin: "", next: null,
      poll: 21600, src: "espn",
    });
  });

  it("ts is seconds, v is 1", () => {
    const b = mk(900, 900, 900);
    expect(b.v).toBe(1);
    expect(b.ts).toBe(Math.floor(NOW / 1000));
  });

  it("size_budget", () => {
    // Worst realistic body: the largest Bills block (live cases carry dd/spot/event) and live hockey blocks with a goal
    // event, plus a pp and the longest strings, in both hockey slots.
    const largest = Object.values(cases)
      .map(billsOf)
      .sort((a, b) => JSON.stringify(b).length - JSON.stringify(a).length)[0];
    expect(largest.state).toBe("in");
    const games = structuredClone(nhlSchedule);
    games.games.find((g: { id: number }) => g.id === 2026020481)!.gameState = "LIVE";
    const live = mapSabres(games, nhlLandingLive, nhlStandings, Math.floor(Date.parse("2026-12-07T03:10:30Z") / 1000));
    expect(live.event?.type).toBe("GOAL");
    const worst = { ...live, pp: { side: "opp" as const, clock: "10:00" }, so: { us: 10, opp: 10 }, event: { ...live.event!, who: "X".repeat(16) }, stale: true };
    const board = composeBoard({ bills: largest, sabres: worst, roc: { ...worst, src: "ht", ppc: { us: 10, opp: 10, usGoals: 10, oppGoals: 10 } } }, NOW);
    const size = JSON.stringify(board).length;
    expect(size).toBeLessThanOrEqual(2048);
  });

  it("roc_web_block_composes", () => {
    const nowS = Math.floor(Date.parse("2026-12-05T18:00:00-05:00") / 1000);
    const roc = mapRocWeb(parseAmerksGames(amerksExcerpt, nowS), nowS);
    const board = composeBoard({ bills: { ...billsOf(Object.values(cases)[0]), poll: 900 }, sabres: emptyHockey("nhl"), roc }, nowS * 1000);
    expect(board.roc).toEqual(roc);
    expect(board.roc).toMatchObject({ src: "web", state: "in", detail: false });
    expect(board.poll).toBe(roc.poll);
    expect(JSON.stringify(board).length).toBeLessThanOrEqual(2048);
  });
});
