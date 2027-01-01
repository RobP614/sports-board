/** NFL playoff round names (`next.round`, SPEC 7.1.1). Fixtures: ESPN's 2025 postseason, trimmed; all games final. */
import { describe, expect, it } from "vitest";
import { buildBills, buildBillsGame, parseGame, roundOf } from "../src/map";
import { nflTeam } from "../src/v2";
import type { Json } from "../src/types";
import { caseByName, expectValidContract } from "./helpers";

import wildCard from "./fixtures/espn-scoreboard-20260111-wildcard.json";
import divisional from "./fixtures/espn-scoreboard-20260117-divisional.json";
import championship from "./fixtures/espn-scoreboard-20260125-championship.json";
import superBowl from "./fixtures/espn-scoreboard-20260208-superbowl.json";
import schedule3 from "./fixtures/espn-schedule-buf-2025-postseason.json";
import flex from "./fixtures/espn-scoreboard-20270101-flex.json";
import espnTeam from "./fixtures/espn-team-buf-raw.json";

const events = (board: Json): Json[] => structuredClone(board.events);
const without = (ev: Json): Json => {
  delete ev.competitions[0].notes;
  return ev;
};
/** A final turned into the same game before kickoff. */
const pre = (ev: Json): Json => {
  const e = structuredClone(ev);
  e.competitions[0].status.type = { name: "STATUS_SCHEDULED", state: "pre", completed: false };
  if (e.status) e.status = structuredClone(e.competitions[0].status);
  return e;
};
const nowFor = (ev: Json): number => Date.parse(ev.date) - 2 * 86_400_000;

const byName: Array<[string, Json, string]> = [
  ["Bills at Jaguars", events(wildCard)[0], "WILD CARD"],
  ["49ers at Eagles", events(wildCard)[1], "WILD CARD"],
  ["Bills at Broncos", events(divisional)[0], "DIVISIONAL"],
  ["AFC Championship", events(championship)[0], "AFC TITLE"],
  ["NFC Championship", events(championship)[1], "NFC TITLE"],
  ["Super Bowl LX", events(superBowl)[0], "SUPER BOWL"],
  ["schedule: wild card", schedule3.events[0], "WILD CARD"],
  ["schedule: divisional", schedule3.events[1], "DIVISIONAL"],
];

describe("roundOf", () => {
  for (const [label, ev, round] of byName) {
    it(`${label}: by headline`, () => {
      expect(roundOf(ev)).toBe(round);
    });
  }

  it("by week number when the notes are gone (the championship week cannot name its conference by number)", () => {
    const numbered: Array<[Json, string]> = [
      [events(wildCard)[0], "WILD CARD"],
      [events(divisional)[0], "DIVISIONAL"],
      [events(championship)[0], "AFC TITLE"],
      [events(superBowl)[0], "SUPER BOWL"],
      [structuredClone(schedule3.events[0]), "WILD CARD"],
      [structuredClone(schedule3.events[1]), "DIVISIONAL"],
    ];
    for (const [ev, round] of numbered) expect(roundOf(without(ev))).toBe(round);
  });

  it("week 4 (Pro Bowl) and other numbers give nothing", () => {
    for (const number of [0, 4, 6, 18, undefined, "x"]) {
      const ev = without(events(wildCard)[0]);
      ev.week = { number };
      expect(roundOf(ev)).toBe("");
    }
    const ev = events(wildCard)[0];
    ev.week = { number: 4 };
    ev.competitions[0].notes = [{ headline: "Pro Bowl Games" }];
    expect(roundOf(ev)).toBe("");
  });

  it("reads every note, not only the first", () => {
    const ev = events(divisional)[0];
    ev.week = { number: 9 };
    ev.competitions[0].notes = [{ headline: "Flex Game: 1/9 or 1/10" }, {}, { headline: "AFC Divisional Playoffs" }];
    expect(roundOf(ev)).toBe("DIVISIONAL");
  });

  it("the Super Bowl by name, never its numeral; Wildcard as one word", () => {
    const ev = events(superBowl)[0];
    ev.competitions[0].notes = [{ headline: "SUPER BOWL LXI" }];
    expect(roundOf(ev)).toBe("SUPER BOWL");
    ev.competitions[0].notes = [{ headline: "AFC Wildcard Playoffs" }];
    expect(roundOf(ev)).toBe("WILD CARD");
  });

  it("the regular-season flex note gives no round", () => {
    expect(flex.events[0].competitions[0].notes[0].headline).toMatch(/^Flex Game/);
    expect(roundOf(flex.events[0])).toBe("");
  });

  it("a known season type that is not 3 wins over a matching headline", () => {
    const board = events(divisional)[0];
    board.season.type = 2;
    expect(roundOf(board)).toBe("");
    const sched = structuredClone(schedule3.events[0]) as Json;
    sched.seasonType.type = 2;
    expect(roundOf(sched)).toBe("");
    sched.seasonType.type = "1";
    expect(roundOf(sched)).toBe("");
  });

  it('the season type may be the string "3"', () => {
    const board = without(events(divisional)[0]);
    board.season.type = "3";
    expect(roundOf(board)).toBe("DIVISIONAL");
    const sched = without(structuredClone(schedule3.events[0]));
    (sched as Json).seasonType.type = "3";
    expect(roundOf(sched)).toBe("WILD CARD");
  });

  it("without a season type the headline names the round, and the week number alone does not", () => {
    const ev = events(divisional)[0];
    delete ev.season;
    expect(roundOf(ev)).toBe("DIVISIONAL");
    expect(roundOf(without(ev))).toBe("");
  });

  it("odd input never throws", () => {
    for (const notes of [null, undefined, "Super Bowl", 7, {}, [null], [1, "x"], [{ headline: null }], [{ headline: 42 }], [{ headline: ["Super Bowl"] }]]) {
      const ev = events(divisional)[0];
      ev.competitions[0].notes = notes;
      expect(roundOf(ev)).toBe("DIVISIONAL"); // by week number
      ev.season.type = 2;
      expect(roundOf(ev)).toBe("");
    }
    for (const ev of [undefined, null, {}, [], "x", 3, { competitions: null }, { competitions: [null] }, { season: { type: 3 }, week: null }]) {
      expect(roundOf(ev)).toBe("");
    }
  });

  it("parseGame carries it", () => {
    expect(parseGame(events(divisional)[0])?.round).toBe("DIVISIONAL");
    expect(parseGame(flex.events[0])?.round).toBe("");
  });
});

describe("next.round in the replies", () => {
  const game = pre(events(divisional)[0]);
  const now = nowFor(game);
  const onBoard = { scoreboard: { events: [game] } };
  /** No Bills game on the scoreboard: the next one comes from the team's next event or the schedule. */
  const teamWith = (ev: Json): Json => ({ team: { ...(espnTeam as Json).team, nextEvent: ev ? [ev] : [] } });

  it("/board and /bills (v1): the game on the scoreboard", () => {
    const out = buildBills(onBoard, now);
    expect(out.next).toMatchObject({ abbr: "DEN", round: "DIVISIONAL" });
    expectValidContract(out);
  });

  it("v1: from the team's next event and from the schedule", () => {
    const ev = pre(schedule3.events[0]);
    for (const inputs of [
      { scoreboard: { events: [] }, team: teamWith(ev) },
      { scoreboard: { events: [] }, team: teamWith(null), schedule: { events: [ev] } },
    ]) {
      const out = buildBills(inputs, nowFor(ev));
      expect(out.next).toMatchObject({ abbr: "JAX", round: "WILD CARD" });
      expectValidContract(out);
    }
  });

  it("v2 passes it through", () => {
    const team = nflTeam("nfl.buf", buildBillsGame(onBoard, now));
    expect(team.next).toMatchObject({ abbr: "DEN", round: "DIVISIONAL" });
  });

  it("no round key without a round: the regular season replies are unchanged", () => {
    const c = caseByName("pregame-week");
    const built = buildBillsGame({ scoreboard: c.scoreboard, team: c.team, summary: c.summary }, Date.parse(c.now));
    const tbd = pre(flex.events[0]);
    for (const b of [built, buildBillsGame({ scoreboard: { events: [tbd] } }, nowFor(tbd))]) {
      expect(b.bills.next).not.toBeNull();
      expect(Object.keys(b.bills.next!)).toEqual(["day", "time", "opp", "abbr", "bg", "tv", "kickoff"]);
      expect(nflTeam("nfl.buf", b).next).not.toHaveProperty("round");
      expect(JSON.stringify([b.bills, nflTeam("nfl.buf", b)])).not.toContain('"round"');
    }
  });
});
