import { env } from "cloudflare:workers";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { emptyHockey } from "../src/board";
import { etDay, etTime } from "../src/et";
import { _resetHtCache, fetchRoc, mapRoc, parseSchedule, perSumFromClock, pickHtGames, ppcFromClock, rocPoll, sogFromClock, type RocInputs } from "../src/ht";
import { oppBg } from "../src/teams";
import type { Json } from "../src/types";

import scheduleRaw from "./fixtures/ahl/schedule-323.json";
import standingsRaw from "./fixtures/ahl/standings.json";
import clock409 from "./fixtures/ahl/game-1029409-gc-clock.json";
import clock416 from "./fixtures/ahl/game-1029416-gc-clock.json";
import clock416SoLive from "./fixtures/ahl/game-1029416-gc-clock-SO-LIVE.json";
import clock424 from "./fixtures/ahl/game-1029424-gc-clock.json";
import clock424Live from "./fixtures/ahl/game-1029424-gc-clock-LIVE.json";
import clock424Int from "./fixtures/ahl/game-1029424-gc-clock-INT.json";
import clock448 from "./fixtures/ahl/game-1029448-gc-clock.json";
import clock477 from "./fixtures/ahl/game-1029477-gc-clock.json";
import sum409 from "./fixtures/ahl/game-1029409-statview-gameSummary.json";
import sum416 from "./fixtures/ahl/game-1029416-statview-gameSummary.json";
import sum424 from "./fixtures/ahl/game-1029424-statview-gameSummary.json";
import sum448 from "./fixtures/ahl/game-1029448-statview-gameSummary.json";

const s = (iso: string): number => Math.floor(Date.parse(iso) / 1000);
const rows = () => parseSchedule(structuredClone(scheduleRaw) as Json, s("2026-12-05T20:00:00-05:00"));
const byId = (id: string) => rows().find((r) => r.gameId === id)!;

describe("parseSchedule", () => {
  it("parses all rows chronologically with inferred years", () => {
    const r = rows();
    expect(r).toHaveLength(72);
    expect(r[0].gameId).toBe("1029077");
    expect(r[0].dateKey).toBe("2026-10-02");
    expect(r[71].dateKey).toBe("2027-04-10");
  });
  it("reads a final home game", () => {
    expect(byId("1029448")).toMatchObject({ home: true, oppCode: "BEL", final: true, fin: "", usGoals: 3, oppGoals: 4 });
  });
  it("reads SO finals and away rows", () => {
    expect(byId("1029416")).toMatchObject({ fin: "SO", home: false, usGoals: 3, oppGoals: 2 });
    expect(byId("1029477")).toMatchObject({ final: false, home: false, oppCode: "HFD" });
  });
  it("guesses start from the time string", () => {
    expect(byId("1029477").guessStartS).toBe(s("2026-12-11T19:00:00-05:00"));
    expect(byId("1029494").guessStartS).toBe(s("2026-12-12T18:05:00-05:00"));
  });
  it("reads EDT times with the EDT offset", () => {
    expect(byId("1030043").guessStartS).toBe(s("2027-03-16T19:00:00-04:00"));
  });
  it("a live-looking row (clock status, numeric goals) is not final", () => {
    const j = structuredClone(scheduleRaw) as Json;
    const item = j[0].sections[0].data.find((x: Json) => x.row.game_id === "1029477");
    item.row.game_status = "08:05 3rd";
    item.row.home_goal_count = "2";
    item.row.visiting_goal_count = "1";
    const r = parseSchedule(j, s("2026-12-05T20:00:00-05:00")).find((x) => x.gameId === "1029477")!;
    expect(r.final).toBe(false);
    expect(r.fin).toBe("");
    expect(r.guessStartS).toBe(s("2026-12-11T19:00:00-05:00")); // unparseable time -> 19:00 ET
  });
  it("tolerates unknown opponent, numeric goals and missing prop", () => {
    const j = structuredClone(scheduleRaw) as Json;
    const data = j[0].sections[0].data;
    data[0].prop.visiting_team_city.teamLink = "99999";
    data[1].row.home_goal_count = 5;
    data[1].row.visiting_goal_count = 2;
    delete data[2].prop;
    const r = parseSchedule(j, s("2026-12-05T20:00:00-05:00"));
    expect(r).toHaveLength(72);
    expect(r[0].oppCode).toBe("");
    expect(r[2].oppCode).toBe("");
    const home1 = data[1].prop.home_team_city.teamLink === "323";
    expect(home1 ? r[1].usGoals : r[1].oppGoals).toBe(5);
  });
  it("throws on an unrecognised shape", () => {
    expect(() => parseSchedule({} as Json, 0)).toThrow();
    expect(() => parseSchedule([{ foo: 1 }] as Json, 0)).toThrow();
  });
});

describe("pickHtGames", () => {
  const pick = (iso: string) => {
    const p = pickHtGames(rows(), s(iso));
    return { current: p.current?.gameId ?? null, next: p.next?.gameId ?? null };
  };
  it("game day evening: finished game is current", () => {
    expect(pick("2026-12-05T20:00:00-05:00")).toEqual({ current: "1029448", next: "1029477" });
  });
  it("post window until 06:00 ET", () => {
    expect(pick("2026-12-06T05:30:00-05:00")).toEqual({ current: "1029448", next: "1029477" });
    expect(pick("2026-12-06T07:00:00-05:00")).toEqual({ current: null, next: "1029477" });
  });
  it("pre: today's unplayed game is current", () => {
    expect(pick("2026-12-11T12:00:00-05:00")).toEqual({ current: "1029477", next: "1029494" });
  });
  it("back-to-back: after midnight yesterday's final stays current, today's game is next", () => {
    const j = structuredClone(scheduleRaw) as Json;
    const item = j[0].sections[0].data.find((x: Json) => x.row.game_id === "1029416");
    item.row.game_status = "7:05 pm EST";
    item.row.home_goal_count = "-";
    item.row.visiting_goal_count = "-";
    const now = s("2026-11-29T03:00:00-05:00");
    const p = pickHtGames(parseSchedule(j, now), now);
    expect(p.current?.gameId).toBe("1029409");
    expect(p.next?.gameId).toBe("1029416");
  });
});

/* ---------- mapRoc ---------- */

const j = (x: unknown): Json => structuredClone(x) as Json;
/** The schedule as it looked at `iso`: rows captured as finals after that day are turned back into unplayed rows. */
const rowsAt = (iso: string, unplayed: string[] = []) => {
  const raw = j(scheduleRaw);
  for (const item of raw[0].sections[0].data) {
    if (!unplayed.includes(item.row.game_id)) continue;
    item.row.game_status = "7:00 pm EST";
    item.row.home_goal_count = "-";
    item.row.visiting_goal_count = "-";
  }
  return parseSchedule(raw, s(iso));
};
const rowOf = (r: ReturnType<typeof rows>, id: string) => r.find((x) => x.gameId === id)!;
const nextOf = (r: ReturnType<typeof rows>, id: string, start?: number) => {
  const row = rowOf(r, id);
  const st = start ?? row.guessStartS;
  return { start: st, day: etDay(st), time: etTime(st), home: row.home, abbr: row.oppCode, bg: oppBg("ahl", row.oppCode) };
};
const inputs = (over: Partial<RocInputs>): RocInputs => ({
  rows: [],
  clock: null,
  nextClock: null,
  summary: null,
  standings: j(standingsRaw),
  ...over,
});
const REC = "14-8-0-1";

describe("mapRoc", () => {
  it("1. pre, away, game day: clock start, poll 60 inside 3 h, 900 before", () => {
    const now = s("2026-12-11T12:00:00-05:00");
    const r = rows();
    const start = s("2026-12-11T19:00:00-05:00");
    const b = mapRoc(inputs({ rows: r, clock: j(clock477) }), now);
    expect(b).toEqual({
      ...emptyHockey("ht"),
      state: "pre",
      detail: true,
      home: false,
      us: { score: 0, rec: REC },
      opp: { abbr: "HFD", score: 0, bg: oppBg("ahl", "HFD") },
      next: nextOf(r, "1029477", start),
      poll: 900,
    });
    expect(mapRoc(inputs({ rows: r, clock: j(clock477) }), s("2026-12-11T17:00:00-05:00")).poll).toBe(60);
  });

  it("2. away final, win: WIN event, next = the following game", () => {
    const now = s("2026-12-02T21:50:00-05:00"); // 10 min after the statview end time (9:40 pm EST)
    const r = rowsAt("2026-12-02T23:30:00-05:00", ["1029424", "1029448"]);
    const b = mapRoc(inputs({ rows: r, clock: j(clock424), summary: j(sum424) }), now);
    expect(b).toEqual({
      ...emptyHockey("ht"),
      state: "post",
      detail: true,
      home: false,
      us: { score: 4, rec: REC },
      opp: { abbr: "CLE", score: 2, bg: oppBg("ahl", "CLE") },
      event: { id: "1029424-final", type: "WIN", who: "" },
      sog: { us: 29, opp: 23 }, // final shots from the gc-clock totals (13+11+5 / 2+11+10)
      fin: "",
      endTs: s("2026-12-02T21:40:00-05:00"),
      next: nextOf(r, "1029448"),
      poll: 60, // in the win window
    });
    expect(b.next?.abbr).toBe("BEL");
    // 11:30 pm, past the 45 min window: no WIN event, 900 s
    const later = mapRoc(inputs({ rows: r, clock: j(clock424), summary: j(sum424) }), s("2026-12-02T23:30:00-05:00"));
    expect(later).toMatchObject({ event: null, endTs: s("2026-12-02T21:40:00-05:00"), poll: 900 });
  });

  it("3. away shootout win: fin SO, so from the summary's shootout attempts", () => {
    const now = s("2026-11-29T19:00:00-05:00"); // 21 min after the statview end time (6:39 pm EST): the first replay
    const r = rowsAt("2026-11-29T22:00:00-05:00", ["1029416", "1029424", "1029448"]);
    const b = mapRoc(inputs({ rows: r, clock: j(clock416), summary: j(sum416) }), now);
    expect(b).toEqual({
      ...emptyHockey("ht"),
      state: "post",
      detail: true,
      home: false,
      us: { score: 3, rec: REC },
      opp: { abbr: "TOR", score: 2, bg: oppBg("ahl", "TOR") },
      so: { us: 2, opp: 1 },
      sog: { us: 33, opp: 19 }, // OT shots (period "4") included
      event: { id: "1029416-final-r1", type: "WIN", who: "" },
      fin: "SO",
      endTs: s("2026-11-29T18:39:00-05:00"),
      next: nextOf(r, "1029424"),
      poll: 60,
    });
  });

  it("4. away loss: no event", () => {
    const now = s("2026-11-28T22:00:00-05:00");
    const r = rowsAt("2026-11-28T22:00:00-05:00", ["1029409", "1029416", "1029424", "1029448"]);
    const b = mapRoc(inputs({ rows: r, clock: j(clock409), summary: j(sum409) }), now);
    expect(b).toEqual({
      ...emptyHockey("ht"),
      state: "post",
      detail: true,
      home: false,
      us: { score: 2, rec: REC },
      opp: { abbr: "TOR", score: 7, bg: oppBg("ahl", "TOR") },
      sog: { us: 24, opp: 23 },
      endTs: s("2026-11-28T18:35:00-05:00"), // statview details.endTime "6:35 pm EST"
      next: nextOf(r, "1029416"),
      poll: 900,
    });
  });

  it("5. home final, loss: detail false, no event", () => {
    const now = s("2026-12-05T20:30:00-05:00");
    const r = rows();
    const b = mapRoc(inputs({ rows: r, clock: j(clock448), summary: j(sum448) }), now);
    expect(b).toEqual({
      ...emptyHockey("ht"),
      state: "post",
      detail: false,
      home: true,
      us: { score: 3, rec: REC },
      opp: { abbr: "BEL", score: 4, bg: oppBg("ahl", "BEL") },
      endTs: s("2026-12-05T19:45:00-05:00"), // home: no statview, so the clock's 5:05 pm start + 2 h 40 min
      // no sog: a home game carries no detail, even though its clock has shots
      next: nextOf(r, "1029477"),
      poll: 900,
    });
    expect(b.next?.abbr).toBe("HFD");
  });

  it("5b. a home win has no WIN event", () => {
    const c = j(clock448);
    c.GC.Clock.home_goal_count = "5";
    const b = mapRoc(inputs({ rows: rows(), clock: c, summary: j(sum448) }), s("2026-12-05T20:30:00-05:00"));
    expect(b.us.score).toBe(5);
    expect(b.event).toBeNull();
  });

  it("6. live away: period, clock, latest goal, poll 20", () => {
    const now = s("2026-12-02T20:30:00-05:00");
    const r = rowsAt("2026-12-02T20:30:00-05:00", ["1029424", "1029448"]);
    // At 2nd 8:05 left (11:55 elapsed) every goal of the game (last at 2nd 10:42) has been scored: the full summary applies.
    const b = mapRoc(inputs({ rows: r, clock: j(clock424Live), summary: j(sum424) }), now);
    expect(b).toEqual({
      ...emptyHockey("ht"),
      state: "in",
      detail: true,
      home: false,
      us: { score: 4, rec: REC },
      opp: { abbr: "CLE", score: 2, bg: oppBg("ahl", "CLE") },
      per: "2ND",
      clock: "8:05",
      brk: false,
      sog: { us: 29, opp: 23 },
      ppc: { us: 6, opp: 5, usGoals: 0, oppGoals: 1 },
      event: { id: "1029424-155634", type: "GOAL", who: "MCDONOUGH" },
      next: nextOf(r, "1029448"),
      poll: 20,
    });
  });

  it("7. intermission: brk true, clock empty", () => {
    const now = s("2026-12-02T19:45:00-05:00");
    const r = rowsAt("2026-12-02T19:45:00-05:00", ["1029424", "1029448"]);
    // End of the 1st: only the goals scored by then (period 1).
    const sum = j(sum424);
    sum.periods = sum.periods.map((p: Json) => (p.info.id === "1" ? p : { ...p, goals: [] }));
    const b = mapRoc(inputs({ rows: r, clock: j(clock424Int), summary: sum }), now);
    expect(b).toEqual({
      ...emptyHockey("ht"),
      state: "in",
      detail: true,
      home: false,
      us: { score: 2, rec: REC },
      opp: { abbr: "CLE", score: 0, bg: oppBg("ahl", "CLE") },
      per: "1ST",
      clock: "",
      brk: true,
      sog: { us: 29, opp: 23 },
      perSum: { per: "1ST", goals: { us: 2, opp: 0 }, sog: { us: 13, opp: 2 } },
      ppc: { us: 6, opp: 5, usGoals: 0, oppGoals: 1 },
      event: { id: "1029424-155621", type: "GOAL", who: "JONES" },
      next: nextOf(r, "1029448"),
      poll: 20,
    });
  });

  it("8. live home: detail false, no live fields, poll 300 then 120 after 2 h 15 min", () => {
    const c = j(clock448);
    Object.assign(c.GC.Clock, { status: "2", final: "0", period: "2", period_name: "2nd", progress: "10:00 2nd", game_clock: "00:10:00", home_goal_count: "2", visiting_goal_count: "1" });
    const start = s("2026-12-05T17:05:00-05:00");
    const r = rows();
    const b = mapRoc(inputs({ rows: r, clock: c, summary: j(sum448) }), start + 3600);
    expect(b).toEqual({
      ...emptyHockey("ht"),
      state: "in",
      detail: false,
      home: true,
      us: { score: 2, rec: REC },
      opp: { abbr: "BEL", score: 1, bg: oppBg("ahl", "BEL") },
      next: nextOf(r, "1029477"),
      poll: 300,
    });
    expect(mapRoc(inputs({ rows: r, clock: c }), start + 2 * 3600 + 20 * 60).poll).toBe(120);
  });

  it("9. no games: the empty block", () => {
    expect(mapRoc(inputs({ standings: null }), s("2026-12-05T20:00:00-05:00"))).toEqual(emptyHockey("ht"));
    const b = mapRoc(inputs({ rows: rows(), standings: null }), s("2027-06-01T12:00:00-04:00"));
    expect(b).toEqual(emptyHockey("ht"));
    expect(b.poll).toBe(21600);
  });

  it("10. no clock on game day: schedule row and its guessed start", () => {
    const now = s("2026-12-12T12:00:00-05:00");
    const r = rows();
    const b = mapRoc(inputs({ rows: r }), now);
    expect(b).toEqual({
      ...emptyHockey("ht"),
      state: "pre",
      detail: true,
      home: false,
      us: { score: 0, rec: REC },
      opp: { abbr: "SPR", score: 0, bg: oppBg("ahl", "SPR") },
      next: nextOf(r, "1029494"),
      poll: 900,
    });
    expect(b.next?.start).toBe(rowOf(r, "1029494").guessStartS);
    expect(b.next?.start).toBe(s("2026-12-12T18:05:00-05:00"));
  });

  it("10b. no clock after a final: schedule row gives post and its score", () => {
    const b = mapRoc(inputs({ rows: rows() }), s("2026-12-05T20:30:00-05:00"));
    expect(b).toMatchObject({ state: "post", detail: false, home: true, us: { score: 3 }, opp: { abbr: "BEL", score: 4 }, event: null });
  });

  it("ignores a clock or summary for another game", () => {
    const now = s("2026-12-02T20:30:00-05:00");
    const r = rowsAt("2026-12-02T20:30:00-05:00", ["1029424", "1029448"]);
    const b = mapRoc(inputs({ rows: r, clock: j(clock448), summary: j(sum448) }), now);
    expect(b).toMatchObject({ state: "pre", us: { score: 0 }, opp: { abbr: "CLE", score: 0 }, event: null });
  });

  it("next.start comes from the next game's clock when it is for that game", () => {
    const now = s("2026-12-05T20:30:00-05:00");
    const nc = j(clock477);
    nc.GC.Clock.game_date_iso_8601 = "2026-12-11T19:15:00-05:00";
    const b = mapRoc(inputs({ rows: rows(), clock: j(clock448), nextClock: nc }), now);
    expect(b.next?.start).toBe(s("2026-12-11T19:15:00-05:00"));
    expect(b.next?.time).toBe("7:15 PM");
    // A next clock for another game is ignored.
    const other = mapRoc(inputs({ rows: rows(), clock: j(clock448), nextClock: j(clock424) }), now);
    expect(other.next?.start).toBe(rowOf(rows(), "1029477").guessStartS);
  });

  it("live shootout: per SO, so from the attempts so far, latest regulation goal", () => {
    const now = s("2026-11-29T18:30:00-05:00");
    const r = rowsAt("2026-11-29T18:30:00-05:00", ["1029416", "1029424", "1029448"]);
    // Two attempts each so far: TOR miss, miss; ROC miss, goal.
    const sum = j(sum416);
    sum.shootoutDetails.homeTeamShots = sum.shootoutDetails.homeTeamShots.slice(0, 2);
    sum.shootoutDetails.visitingTeamShots = sum.shootoutDetails.visitingTeamShots.slice(0, 2);
    const b = mapRoc(inputs({ rows: r, clock: j(clock416SoLive), summary: sum }), now);
    expect(b).toEqual({
      ...emptyHockey("ht"),
      state: "in",
      detail: true,
      home: false,
      us: { score: 2, rec: REC },
      opp: { abbr: "TOR", score: 2, bg: oppBg("ahl", "TOR") },
      per: "SO",
      clock: "",
      brk: false,
      so: { us: 1, opp: 0 },
      sog: { us: 33, opp: 19 },
      ppc: { us: 4, opp: 4, usGoals: 0, oppGoals: 0 },
      event: { id: "1029416-155567", type: "GOAL", who: "KUNTAR" },
      next: nextOf(r, "1029424"),
      poll: 20,
    });
  });

  it("live shootout labelled OT by the clock: shootout details make it SO", () => {
    const c = j(clock416SoLive);
    Object.assign(c.GC.Clock, { period_name: "OT", progress: "00:00 OT" });
    const now = s("2026-11-29T18:30:00-05:00");
    const r = rowsAt("2026-11-29T18:30:00-05:00", ["1029416"]);
    const b = mapRoc(inputs({ rows: r, clock: c, summary: j(sum416) }), now);
    expect(b.per).toBe("SO");
    expect(b.so).toEqual({ us: 2, opp: 1 });
  });

  it("OT periods and clock formats", () => {
    const now = s("2026-12-02T21:30:00-05:00");
    const r = rowsAt("2026-12-02T21:30:00-05:00", ["1029424", "1029448"]);
    const at = (period: string, game_clock: string) => {
      const c = j(clock424Live);
      Object.assign(c.GC.Clock, { period, period_name: "OT", game_clock });
      return mapRoc(inputs({ rows: r, clock: c }), now);
    };
    expect(at("4", "00:04:40")).toMatchObject({ per: "OT", clock: "4:40", brk: false });
    expect(at("5", "00:00:45")).toMatchObject({ per: "2OT", clock: "0:45" });
    expect(at("6", "00:12:00")).toMatchObject({ per: "3OT", clock: "12:00" });
  });
});

describe("sogFromClock", () => {
  const live = (): Json => (clock424Live as Json).GC.Clock;

  it("sums the periods per side, ours by home", () => {
    // home {1:2, 2:11, 3:10} = 23, visiting {1:13, 2:11, 3:5} = 29
    expect(sogFromClock(live(), true)).toEqual({ us: 23, opp: 29 });
    expect(sogFromClock(live(), false)).toEqual({ us: 29, opp: 23 });
  });

  it("missing shots_on_goal, or a missing side or period list: null", () => {
    const c = structuredClone(live());
    delete c.shots_on_goal;
    expect(sogFromClock(c, false)).toBeNull();
    expect(sogFromClock(null, false)).toBeNull();
    expect(sogFromClock({ shots_on_goal: { home: { "1": 2 } } }, false)).toBeNull();
    expect(sogFromClock({ shots_on_goal: { home: {}, visiting: {} } }, false)).toBeNull();
  });

  it("any non-numeric value: null (never a 0-0 from missing data)", () => {
    const c = structuredClone(live());
    c.shots_on_goal.home["2"] = "";
    expect(sogFromClock(c, false)).toBeNull();
    c.shots_on_goal.home["2"] = null;
    expect(sogFromClock(c, false)).toBeNull();
    c.shots_on_goal.home["2"] = "x";
    expect(sogFromClock(c, false)).toBeNull();
  });

  it("mapRoc: live away gives sog and pp null; no shots in the clock gives sog null", () => {
    const now = s("2026-12-02T20:30:00-05:00");
    const r = rowsAt("2026-12-02T20:30:00-05:00", ["1029424", "1029448"]);
    const b = mapRoc(inputs({ rows: r, clock: j(clock424Live), summary: j(sum424) }), now);
    expect(b.sog).toEqual({ us: 29, opp: 23 });
    expect(b.pp).toBeNull();
    const c = j(clock424Live);
    delete c.GC.Clock.shots_on_goal;
    expect(mapRoc(inputs({ rows: r, clock: c, summary: j(sum424) }), now).sog).toBeNull();
  });
});

describe("ppcFromClock (Amerks power-play counts)", () => {
  const live = (): Json => (clock424Live as Json).GC.Clock;
  const liveNow = s("2026-12-02T20:30:00-05:00");
  const liveRows = () => rowsAt("2026-12-02T20:30:00-05:00", ["1029424", "1029448"]);

  it("away live gc-clock: counts ours first (ROC visiting: total 6 vs 5, PP goals 0 vs 1)", () => {
    // fixture power_play: total {home "5", visiting "6"}, goals {home "1", visiting "0"}
    expect(ppcFromClock(live(), false)).toEqual({ us: 6, opp: 5, usGoals: 0, oppGoals: 1 });
    expect(ppcFromClock(live(), true)).toEqual({ us: 5, opp: 6, usGoals: 1, oppGoals: 0 });
    expect(mapRoc(inputs({ rows: liveRows(), clock: j(clock424Live), summary: j(sum424) }), liveNow).ppc).toEqual({ us: 6, opp: 5, usGoals: 0, oppGoals: 1 });
  });

  it('"" or a missing field gives null (never a made-up 0)', () => {
    for (const edit of [
      (c: Json) => (c.power_play.total.home = ""),
      (c: Json) => (c.power_play.goals.visiting = ""),
      (c: Json) => delete c.power_play.goals.home,
      (c: Json) => delete c.power_play.total,
      (c: Json) => delete c.power_play,
      (c: Json) => (c.power_play.total.visiting = "x"),
      (c: Json) => (c.power_play.total.visiting = "1.5"),
      (c: Json) => (c.power_play.total.visiting = null),
      (c: Json) => (c.power_play.total.visiting = -1),
    ]) {
      const c = structuredClone(live());
      edit(c);
      expect(ppcFromClock(c, false)).toBeNull();
    }
    expect(ppcFromClock(null, false)).toBeNull();
    const c = j(clock424Live);
    c.GC.Clock.power_play.total.home = "";
    expect(mapRoc(inputs({ rows: liveRows(), clock: c, summary: j(sum424) }), liveNow).ppc).toBeNull();
  });

  it("numeric integers are accepted", () => {
    const c = structuredClone(live());
    c.power_play = { total: { home: 2, visiting: 3 }, goals: { home: 0, visiting: 1 } };
    expect(ppcFromClock(c, false)).toEqual({ us: 3, opp: 2, usGoals: 1, oppGoals: 0 });
  });

  it("a live home game gives null (no live detail)", () => {
    const c = j(clock448); // fixture power_play: total 3/3, goals 1/1
    Object.assign(c.GC.Clock, { status: "2", final: "0", period: "2", period_name: "2nd", progress: "10:00 2nd", game_clock: "00:10:00" });
    const b = mapRoc(inputs({ rows: rows(), clock: c, summary: j(sum448) }), s("2026-12-05T18:05:00-05:00"));
    expect(b.state).toBe("in");
    expect(b.home).toBe(true);
    expect(b.ppc).toBeNull();
  });

  it("pre and post give null", () => {
    const pre = mapRoc(inputs({ rows: rows(), clock: j(clock477) }), s("2026-12-11T12:00:00-05:00"));
    expect(pre.state).toBe("pre");
    expect(pre.ppc).toBeNull();
    const r = rowsAt("2026-12-02T23:30:00-05:00", ["1029424", "1029448"]);
    const post = mapRoc(inputs({ rows: r, clock: j(clock424), summary: j(sum424) }), s("2026-12-02T21:50:00-05:00"));
    expect(post.state).toBe("post");
    expect(post.ppc).toBeNull();
  });
});

describe("rocPoll", () => {
  const st = s("2026-12-11T19:00:00-05:00");
  it("follows SPEC §7.3", () => {
    expect(rocPoll("in", false, st, st + 60)).toBe(20);
    expect(rocPoll("in", true, st, st + 8099)).toBe(300);
    expect(rocPoll("in", true, st, st + 8100)).toBe(120);
    expect(rocPoll("pre", false, st, st - 3 * 3600)).toBe(60);
    expect(rocPoll("pre", true, st, st - 3 * 3600 - 1)).toBe(900);
    expect(rocPoll("post", false, st, st + 4 * 3600)).toBe(900);
    expect(rocPoll("none", false, NaN, st)).toBe(21600);
  });
});

/* ---------- I/O ---------- */

const KEY = "test-key-not-real";
type Call = { feed: string; view: string; tab: string; gameId: string; key: string };
interface HtUp {
  calls: Call[];
  clocks: Record<string, Json>;
  summaries: Record<string, Json>;
  raw?: string; // every call answers this 200 body
  status?: number; // every call answers this status
  hang?: boolean;
  fail?: Set<string>; // call kinds ("schedule" | "standings" | "clock" | "summary") answering 404
  failStatus?: number; // status for the `fail` kinds instead of 404
  delays?: Record<string, number>; // call kind -> answer after this many ms (aborts honoured)
  schedule?: Json; // schedule body instead of the fixture
}
let ht: HtUp;
const jsonp = (x: unknown): string => `(${JSON.stringify(x)})`;

function htResponse(call: Call, q: (k: string) => string, href: string): Response {
  const kind =
    call.view === "schedule" ? "schedule" : call.feed === "modulekit" ? "standings" : call.tab === "clock" ? "clock" : call.view === "gameSummary" ? "summary" : "";
  if (ht.fail?.has(kind)) return new Response("nope", { status: ht.failStatus ?? 404 });
  if (ht.status) return new Response(`denied ${href}`, { status: ht.status });
  if (ht.raw !== undefined) return new Response(ht.raw, { status: 200 });
  let body: string | null = null;
  if (kind === "schedule") body = jsonp(ht.schedule ?? scheduleRaw);
  else if (kind === "standings" && q("type") === "standings") body = JSON.stringify(standingsRaw);
  else if (kind === "clock" && ht.clocks[call.gameId]) body = JSON.stringify(ht.clocks[call.gameId]);
  else if (kind === "summary" && ht.summaries[call.gameId]) body = jsonp(ht.summaries[call.gameId]);
  return body === null ? new Response("not found", { status: 404 }) : new Response(body, { status: 200 });
}

function installHtStub(): void {
  vi.stubGlobal(
    "fetch",
    vi.fn((input: RequestInfo | URL, init?: RequestInit) => {
      const u = new URL(typeof input === "string" ? input : input instanceof URL ? input.href : input.url);
      const q = (k: string) => u.searchParams.get(k) ?? "";
      const call = { feed: q("feed"), view: q("view"), tab: q("tab"), gameId: q("game_id"), key: q("key") };
      ht.calls.push(call);
      const kind = call.view === "schedule" ? "schedule" : call.tab === "clock" ? "clock" : call.view === "gameSummary" ? "summary" : "standings";
      const delay = ht.hang ? Infinity : (ht.delays?.[kind] ?? 0);
      if (!delay) return Promise.resolve(htResponse(call, q, u.href));
      return new Promise<Response>((resolve, reject) => {
        const t = Number.isFinite(delay) ? setTimeout(() => resolve(htResponse(call, q, u.href)), delay) : undefined;
        init?.signal?.addEventListener("abort", () => {
          clearTimeout(t);
          reject(new Error(`network error for ${u.href}`));
        });
      });
    }),
  );
}
const clockCalls = (id?: string) => ht.calls.filter((c) => c.tab === "clock" && (id === undefined || c.gameId === id)).length;
const summaryCalls = () => ht.calls.filter((c) => c.view === "gameSummary").length;
const standingsCalls = () => ht.calls.filter((c) => c.feed === "modulekit").length;
const scheduleCalls = () => ht.calls.filter((c) => c.view === "schedule").length;

describe("fetchRoc", () => {
  beforeEach(() => {
    _resetHtCache();
    ht = { calls: [], clocks: { "1029477": j(clock477) }, summaries: {} };
    installHtStub();
  });
  afterEach(() => {
    vi.unstubAllGlobals();
    vi.restoreAllMocks();
  });

  it("1. pre block for 2026-12-11 12:00 ET (the mapRoc case 1 block), using the vitest key binding", async () => {
    expect(env.HOCKEYTECH_KEY).toBe(KEY);
    const now = s("2026-12-11T12:00:00-05:00");
    const b = await fetchRoc(now, env.HOCKEYTECH_KEY);
    const r = rows();
    expect(b).toEqual({
      ...emptyHockey("ht"),
      state: "pre",
      detail: true,
      home: false,
      us: { score: 0, rec: REC },
      opp: { abbr: "HFD", score: 0, bg: oppBg("ahl", "HFD") },
      next: nextOf(r, "1029477", s("2026-12-11T19:00:00-05:00")),
      poll: 900,
    });
    // schedule + standings + this game's clock; the following game (Dec 12, > 24 h away) gets no clock call (R-P1)
    expect(ht.calls).toHaveLength(3);
    expect(clockCalls("1029477")).toBe(1);
    expect(clockCalls("1029494")).toBe(0);
    expect(ht.calls.every((c) => c.key === KEY)).toBe(true);
  });

  it("2. no key rejects without a request", async () => {
    await expect(fetchRoc(s("2026-12-11T12:00:00-05:00"), undefined)).rejects.toThrow();
    await expect(fetchRoc(s("2026-12-11T12:00:00-05:00"), "")).rejects.toThrow();
    expect(ht.calls).toHaveLength(0);
  });

  it("3. 'Invalid key.' (HTTP 200) rejects; the key and URL never reach the message or the console", async () => {
    const spies = (["log", "warn", "error", "info", "debug"] as const).map((m) => vi.spyOn(console, m));
    ht.raw = "Invalid key.";
    const err = await fetchRoc(s("2026-12-11T12:00:00-05:00"), KEY).then(
      () => null,
      (e: unknown) => e as Error,
    );
    expect(err).toBeInstanceOf(Error);
    expect(err!.message).toBe("ht schedule: not JSON");
    for (const text of [err!.message, String(err!.stack), JSON.stringify(err), String((err as { cause?: unknown }).cause ?? "")]) {
      expect(text).not.toContain(KEY);
      expect(text).not.toContain("lscluster");
    }
    for (const spy of spies) expect(JSON.stringify(spy.mock.calls)).not.toContain(KEY);
  });

  it("3b. HTTP errors and network failures name the call only", async () => {
    ht.status = 403;
    await expect(fetchRoc(s("2026-12-11T12:00:00-05:00"), KEY)).rejects.toThrow(/^ht schedule: http 403$/);
    ht.status = undefined;
    ht.hang = true;
    _resetHtCache(); // the 403 backs the schedule off for 30 min
    const err = await fetchRoc(s("2026-12-11T12:00:00-05:00"), KEY).catch((e: Error) => e);
    expect((err as Error).message).toBe("ht schedule: timeout");
    expect(String((err as Error).stack)).not.toContain(KEY);
  });

  it("3c. a required clock (game window) failing rejects with a key-free message", async () => {
    ht.clocks = {}; // clock answers 404
    await expect(fetchRoc(s("2026-12-11T18:00:00-05:00"), KEY)).rejects.toThrow(/^ht clock 1029477: http 404$/);
    // outside the game window the clock is best-effort: the schedule row still gives the pre block
    _resetHtCache();
    const b = await fetchRoc(s("2026-12-11T09:00:00-05:00"), KEY);
    expect(b.state).toBe("pre");
    expect(b.next?.abbr).toBe("HFD");
  });

  it("4. idle day: 24 hourly builds on 2026-12-08 make <= 10 upstream requests", async () => {
    const t0 = s("2026-12-08T00:00:00-05:00");
    for (let i = 0; i < 24; i++) {
      const b = await fetchRoc(t0 + i * 3600, KEY);
      expect(b.next?.abbr).toBe("HFD");
    }
    expect(ht.calls.length).toBeLessThanOrEqual(10);
    expect(clockCalls()).toBe(0);
  });

  it("5. live away game: clock cached 20 s", async () => {
    ht.clocks = { "1029424": j(clock424Live) };
    ht.summaries = { "1029424": j(sum424) };
    const t = s("2026-12-02T20:00:00-05:00");
    const b = await fetchRoc(t, KEY);
    expect(b).toMatchObject({ state: "in", home: false, us: { score: 4 }, opp: { abbr: "CLE", score: 2 }, per: "2ND", clock: "8:05" });
    expect(b.event?.type).toBe("GOAL");
    await fetchRoc(t + 10, KEY);
    expect(clockCalls("1029424")).toBe(1);
    await fetchRoc(t + 25, KEY);
    expect(clockCalls("1029424")).toBe(2);
  });

  it("5b. live home game: clock cached 300 s, no summary", async () => {
    const c = j(clock448);
    Object.assign(c.GC.Clock, { status: "2", started: "1", final: "0", period: "2", game_clock: "00:08:05", progress: "08:05 2nd" });
    ht.clocks = { "1029448": c };
    ht.summaries = { "1029448": j(sum448) };
    const t = s("2026-12-05T18:00:00-05:00");
    expect((await fetchRoc(t, KEY)).state).toBe("in");
    await fetchRoc(t + 299, KEY);
    expect(clockCalls("1029448")).toBe(1);
    await fetchRoc(t + 300, KEY);
    expect(clockCalls("1029448")).toBe(2);
    expect(summaryCalls()).toBe(0);
  });

  it("6. summary once per our-goal-count change, not per build", async () => {
    const live = (ours: string) => {
      const c = j(clock424Live);
      c.GC.Clock.visiting_goal_count = ours;
      return c;
    };
    ht.summaries = { "1029424": j(sum424) };
    const t = s("2026-12-02T20:00:00-05:00");
    ht.clocks = { "1029424": live("0") };
    await fetchRoc(t, KEY);
    expect(summaryCalls()).toBe(0); // no goals of ours yet
    ht.clocks = { "1029424": live("4") };
    await fetchRoc(t + 25, KEY);
    await fetchRoc(t + 50, KEY);
    await fetchRoc(t + 75, KEY);
    expect(clockCalls()).toBe(4);
    expect(summaryCalls()).toBe(1);
    ht.clocks = { "1029424": live("5") };
    await fetchRoc(t + 100, KEY);
    await fetchRoc(t + 125, KEY);
    expect(summaryCalls()).toBe(2);
  });

  it("post away final: summary fetched (goal count keyed), clock cached 6 h", async () => {
    ht.clocks = { "1029424": j(clock424) };
    ht.summaries = { "1029424": j(sum424) };
    const t = s("2026-12-02T21:50:00-05:00"); // 10 min after the statview end time
    const b = await fetchRoc(t, KEY);
    expect(b).toMatchObject({ state: "post", event: { id: "1029424-final", type: "WIN", who: "" }, endTs: s("2026-12-02T21:40:00-05:00") });
    // The 60 s post poll inside the win window adds no HockeyTech call: every body is cached 6 h.
    for (let k = 1; k <= 45; k++) await fetchRoc(t + k * 60, KEY);
    expect((await fetchRoc(t + 15 * 60, KEY)).event?.id).toBe("1029424-final-r1");
    await fetchRoc(t + 3 * 3600, KEY);
    expect(clockCalls("1029424")).toBe(1);
    expect(summaryCalls()).toBe(1);
  });

  it("pre clock: 6 h TTL is cut short once the start is within 3 h", async () => {
    await fetchRoc(s("2026-12-11T12:00:00-05:00"), KEY);
    await fetchRoc(s("2026-12-11T15:59:00-05:00"), KEY);
    expect(clockCalls("1029477")).toBe(1);
    await fetchRoc(s("2026-12-11T16:01:00-05:00"), KEY);
    expect(clockCalls("1029477")).toBe(2);
    await fetchRoc(s("2026-12-11T16:01:59-05:00"), KEY);
    expect(clockCalls("1029477")).toBe(2);
    await fetchRoc(s("2026-12-11T16:02:01-05:00"), KEY);
    expect(clockCalls("1029477")).toBe(3);
  });

  it("next game's clock only when it starts within 24 h (R-P1)", async () => {
    ht.clocks = { "1029448": j(clock448), "1029477": j(clock477) };
    // Dec 5 20:00 ET: 1029448 final is current; next 1029477 is Dec 11 (> 24 h)
    await fetchRoc(s("2026-12-05T20:00:00-05:00"), KEY);
    expect(clockCalls("1029448")).toBe(1);
    expect(clockCalls("1029477")).toBe(0);
    // Dec 10 20:00 ET: no current; 1029477 is within 24 h -> its clock is the described game's
    _resetHtCache();
    const b = await fetchRoc(s("2026-12-10T20:00:00-05:00"), KEY);
    expect(clockCalls("1029477")).toBe(1);
    expect(b.next?.start).toBe(s("2026-12-11T19:00:00-05:00"));
  });

  it("fix 1. a failing best-effort call is skipped for 10 min (standings 404 on a live game)", async () => {
    ht.clocks = { "1029424": j(clock424Live) };
    ht.summaries = { "1029424": j(sum424) };
    ht.fail = new Set(["standings"]);
    const t = s("2026-12-02T20:00:00-05:00");
    for (const dt of [0, 25, 50]) expect((await fetchRoc(t + dt, KEY)).us.rec).toBe("");
    expect(standingsCalls()).toBe(1);
    expect(clockCalls("1029424")).toBe(3); // the required live clock is unaffected
    await fetchRoc(t + 599, KEY);
    expect(standingsCalls()).toBe(1);
    ht.fail = undefined;
    expect((await fetchRoc(t + 600, KEY)).us.rec).toBe(REC);
    expect(standingsCalls()).toBe(2);
  });

  it("fix 1b. a failed summary is backed off too; a required clock failure is backed off without a request", async () => {
    ht.clocks = { "1029424": j(clock424Live) };
    ht.fail = new Set(["summary"]);
    const t = s("2026-12-02T20:00:00-05:00");
    await fetchRoc(t, KEY);
    await fetchRoc(t + 25, KEY);
    expect(summaryCalls()).toBe(1);
    // 1029477 at 18:00 Dec 11: unplayed, inside 3 h of its start -> its clock is required: it throws, then backs off
    ht.fail = new Set(["clock"]);
    const g = s("2026-12-11T18:00:00-05:00");
    await expect(fetchRoc(g, KEY)).rejects.toThrow(/^ht clock 1029477: http 404$/);
    await expect(fetchRoc(g + 1, KEY)).rejects.toThrow(/^ht clock 1029477: backing off$/);
    expect(clockCalls("1029477")).toBe(1);
  });

  it("fix 2. slow schedule + clock: the summary is skipped to stay inside the 2.5 s budget, and retried next build", async () => {
    ht.clocks = { "1029424": j(clock424Live) };
    ht.summaries = { "1029424": j(sum424) };
    ht.delays = { schedule: 1100, clock: 1100 };
    const t = s("2026-12-02T20:00:00-05:00");
    const t0 = Date.now();
    const b = await fetchRoc(t, KEY);
    expect(Date.now() - t0).toBeLessThan(2500);
    expect(b).toMatchObject({ state: "in", us: { score: 4 }, opp: { score: 2 }, per: "2ND", clock: "8:05", event: null });
    expect(summaryCalls()).toBe(0);
    ht.delays = undefined;
    expect((await fetchRoc(t + 5, KEY)).event?.type).toBe("GOAL"); // not marked failed
    expect(summaryCalls()).toBe(1);
  });

  it("fix 2b. a hanging summary is cut at the budget, not at 1.5 s past it", async () => {
    ht.clocks = { "1029424": j(clock424Live) };
    ht.summaries = { "1029424": j(sum424) };
    ht.delays = { schedule: 1400, summary: 10_000 };
    const t = s("2026-12-02T20:00:00-05:00");
    const t0 = Date.now();
    const b = await fetchRoc(t, KEY);
    expect(Date.now() - t0).toBeLessThan(2700);
    expect(b).toMatchObject({ state: "in", clock: "8:05", event: null });
    expect(summaryCalls()).toBe(1);
    ht.delays = undefined;
    expect((await fetchRoc(t + 5, KEY)).event?.type).toBe("GOAL"); // budget cut-off is not a failure
  });

  it("budget param: with 1600 ms the summary-skip threshold is relative to the passed budget", async () => {
    ht.clocks = { "1029424": j(clock424Live) };
    ht.summaries = { "1029424": j(sum424) };
    ht.delays = { schedule: 700, clock: 500 }; // ~400 ms left of 1600: under the 500 ms summary minimum
    const t = s("2026-12-02T20:00:00-05:00");
    const t0 = Date.now();
    const b = await fetchRoc(t, KEY, 1600);
    expect(Date.now() - t0).toBeLessThan(1600);
    expect(b).toMatchObject({ state: "in", event: null });
    expect(summaryCalls()).toBe(0);
    // The same delays with the default 2.5 s budget leave time for the summary.
    _resetHtCache();
    ht.calls = [];
    expect((await fetchRoc(t, KEY)).event?.type).toBe("GOAL");
    expect(summaryCalls()).toBe(1);
  });

  it("budget param: a hanging call is cut by the passed budget", async () => {
    ht.delays = { schedule: 10_000 };
    const t0 = Date.now();
    await expect(fetchRoc(s("2026-12-11T12:00:00-05:00"), KEY, 600)).rejects.toThrow(/^ht schedule: timeout$/);
    expect(Date.now() - t0).toBeLessThan(900);
  });

  it("fix 3 (superseded by final fix F1). concurrent builds no longer share in-flight fetches: each makes its own calls", async () => {
    const now = s("2026-12-11T12:00:00-05:00");
    const [a, b] = await Promise.all([fetchRoc(now, KEY), fetchRoc(now, KEY)]);
    expect(a).toEqual(b);
    expect(scheduleCalls()).toBe(2);
  });
});

/* ---------- final whole-branch review fixes ---------- */

/** The schedule body before 1029448 (Dec 5, 17:05 home vs BEL) was played. */
const schedule448Unplayed = (): Json => {
  const raw = j(scheduleRaw);
  const item = raw[0].sections[0].data.find((x: Json) => x.row.game_id === "1029448");
  Object.assign(item.row, { game_status: "5:05 pm EST", home_goal_count: "-", visiting_goal_count: "-" });
  return raw;
};
const clock448As = (state: "pre" | "in" | "post"): Json => {
  const c = j(clock448);
  if (state === "pre") Object.assign(c.GC.Clock, { status: "1", started: "0", final: "0", period: "1", game_clock: "00:20:00", progress: " 5:05 PM", home_goal_count: "0", visiting_goal_count: "0" });
  if (state === "in") Object.assign(c.GC.Clock, { status: "2", started: "1", final: "0", period: "2", game_clock: "00:08:05", progress: "08:05 2nd", home_goal_count: "2", visiting_goal_count: "1" });
  return c;
};
/** sum424 without ROC's 4th goal (155634 McDonough, 2nd 8:02): the summary lagging the clock by one goal. */
const sum424Lagging = (): Json => {
  const sm = j(sum424);
  for (const p of sm.periods) p.goals = p.goals.filter((g: Json) => g.game_goal_id !== "155634");
  return sm;
};
const live424 = (ours: string): Json => {
  const c = j(clock424Live);
  c.GC.Clock.visiting_goal_count = ours;
  return c;
};

describe("final review fixes (fetchRoc)", () => {
  beforeEach(() => {
    _resetHtCache();
    ht = { calls: [], clocks: { "1029477": j(clock477) }, summaries: {} };
    installHtStub();
  });
  afterEach(() => {
    vi.unstubAllGlobals();
    vi.restoreAllMocks();
  });

  it("F1. a first load that never settles does not block a later fetchRoc(…, 1600)", async () => {
    const now = s("2026-12-11T12:00:00-05:00");
    const inner = globalThis.fetch;
    let n = 0;
    vi.stubGlobal(
      "fetch",
      vi.fn((input: RequestInfo | URL, init?: RequestInit) => {
        n++;
        if (n === 1) return new Promise<Response>(() => undefined); // the first schedule call never settles, abort or not
        return inner(input, init);
      }),
    );
    void fetchRoc(now, KEY, 1600).catch(() => undefined);
    const t0 = Date.now();
    const got = await Promise.race([
      fetchRoc(now, KEY, 1600).then(
        (b) => b.state,
        (e: Error) => `rejected: ${e.message}`,
      ),
      new Promise<string>((r) => setTimeout(() => r("blocked"), 2500)),
    ]);
    expect(got).toBe("pre");
    expect(Date.now() - t0).toBeLessThan(1700);
    expect(scheduleCalls()).toBe(1); // the later build's own schedule request (the stuck one never reached the stub)
  });

  it("F2. 'Invalid key.': 180 builds 20 s apart (1 h) make <= 3 schedule requests, then back off without a request", async () => {
    ht.raw = "Invalid key.";
    const t0 = s("2026-12-08T12:00:00-05:00");
    const msgs = new Set<string>();
    for (let i = 0; i < 180; i++) msgs.add(((await fetchRoc(t0 + i * 20, KEY, 1600).catch((e: Error) => e)) as Error).message);
    expect(scheduleCalls()).toBeLessThanOrEqual(3);
    expect(ht.calls.length).toBeLessThanOrEqual(6); // standings is not hit while the schedule backs off
    expect([...msgs].sort()).toEqual(["ht schedule: backing off", "ht schedule: not JSON"]);
  });

  it("F2b. HTTP 500 backs off 10 min, HTTP 403 30 min", async () => {
    const t0 = s("2026-12-08T12:00:00-05:00");
    ht.status = 500;
    await expect(fetchRoc(t0, KEY)).rejects.toThrow(/^ht schedule: http 500$/);
    await expect(fetchRoc(t0 + 599, KEY)).rejects.toThrow(/^ht schedule: backing off$/);
    expect(scheduleCalls()).toBe(1);
    ht.status = 403;
    await expect(fetchRoc(t0 + 600, KEY)).rejects.toThrow(/^ht schedule: http 403$/);
    expect(scheduleCalls()).toBe(2);
    await expect(fetchRoc(t0 + 600 + 1799, KEY)).rejects.toThrow(/^ht schedule: backing off$/);
    expect(scheduleCalls()).toBe(2);
    ht.status = undefined;
    expect((await fetchRoc(t0 + 600 + 1800, KEY)).next?.abbr).toBe("HFD");
    expect(scheduleCalls()).toBe(3);
  });

  it("F2c. a failing schedule reuses the last cached one (any age up to 24 h) and is retried only after the backoff", async () => {
    const t0 = s("2026-12-08T12:00:00-05:00");
    await fetchRoc(t0, KEY);
    ht.status = 500;
    const t1 = t0 + 7 * 3600; // past the 6 h TTL
    expect((await fetchRoc(t1, KEY)).next?.abbr).toBe("HFD");
    expect(scheduleCalls()).toBe(2);
    expect((await fetchRoc(t1 + 599, KEY)).next?.abbr).toBe("HFD");
    expect(scheduleCalls()).toBe(2);
    expect((await fetchRoc(t1 + 600, KEY)).next?.abbr).toBe("HFD");
    expect(scheduleCalls()).toBe(3);
    // older than 24 h: no reuse
    _resetHtCache();
    ht.status = undefined;
    await fetchRoc(t0, KEY);
    ht.status = 500;
    await expect(fetchRoc(t0 + 24 * 3600, KEY)).rejects.toThrow(/^ht schedule: http 500$/);
  });

  it("F2d. a failing required clock backs off too: 10 min for a home game, 20 s (doubling) for an away game", async () => {
    ht.fail = new Set(["clock"]);
    ht.schedule = schedule448Unplayed();
    const h = s("2026-12-05T16:00:00-05:00"); // 65 min before BEL at home: the clock is required
    await expect(fetchRoc(h, KEY)).rejects.toThrow(/^ht clock 1029448: http 404$/);
    await expect(fetchRoc(h + 20, KEY)).rejects.toThrow(/^ht clock 1029448: backing off$/);
    await expect(fetchRoc(h + 599, KEY)).rejects.toThrow(/^ht clock 1029448: backing off$/);
    expect(clockCalls("1029448")).toBe(1);
    ht.clocks = { "1029448": clock448As("pre") };
    ht.fail = undefined;
    expect((await fetchRoc(h + 600, KEY)).state).toBe("pre");
    expect(clockCalls("1029448")).toBe(2);
    // away (1029477, 1 h before HFD): 20 s
    ht.schedule = undefined;
    ht.fail = new Set(["clock"]);
    const g = s("2026-12-11T18:00:00-05:00");
    await expect(fetchRoc(g, KEY)).rejects.toThrow(/^ht clock 1029477: http 404$/);
    await expect(fetchRoc(g + 19, KEY)).rejects.toThrow(/^ht clock 1029477: backing off$/);
    await expect(fetchRoc(g + 20, KEY)).rejects.toThrow(/^ht clock 1029477: http 404$/);
    expect(clockCalls("1029477")).toBe(2);
  });

  it("F3. a summary lagging the clock: its latest goal now, refetched after 60 s, then the new goal (6 h once caught up)", async () => {
    const t = s("2026-12-02T20:00:00-05:00");
    ht.clocks = { "1029424": live424("4") };
    ht.summaries = { "1029424": sum424Lagging() };
    expect((await fetchRoc(t, KEY)).event).toEqual({ id: "1029424-155632", type: "GOAL", who: "KUNTAR" });
    ht.summaries = { "1029424": j(sum424) };
    expect((await fetchRoc(t + 40, KEY)).event?.id).toBe("1029424-155632");
    expect(summaryCalls()).toBe(1);
    expect((await fetchRoc(t + 60, KEY)).event).toEqual({ id: "1029424-155634", type: "GOAL", who: "MCDONOUGH" });
    expect(summaryCalls()).toBe(2);
    await fetchRoc(t + 200, KEY);
    expect(summaryCalls()).toBe(2);
  });

  it("F3b. a failing summary keeps the previous summary's event and is retried after 60 s", async () => {
    const t = s("2026-12-02T20:00:00-05:00");
    ht.clocks = { "1029424": live424("3") };
    ht.summaries = { "1029424": sum424Lagging() };
    expect((await fetchRoc(t, KEY)).event?.id).toBe("1029424-155632");
    ht.clocks = { "1029424": live424("4") };
    ht.fail = new Set(["summary"]);
    expect((await fetchRoc(t + 25, KEY)).event?.id).toBe("1029424-155632");
    expect(summaryCalls()).toBe(2);
    expect((await fetchRoc(t + 50, KEY)).event?.id).toBe("1029424-155632");
    expect(summaryCalls()).toBe(2);
    ht.fail = undefined;
    ht.summaries = { "1029424": j(sum424) };
    expect((await fetchRoc(t + 85, KEY)).event?.id).toBe("1029424-155634");
    expect(summaryCalls()).toBe(3);
  });

  /** sum424 with its latest goal under another id: the 4th goal was taken back and another one scored. */
  const sum424Replaced = (id: string): Json => {
    const sm = j(sum424);
    for (const p of sm.periods) for (const g of p.goals) if (g.game_goal_id === "155634") g.game_goal_id = id;
    return sm;
  };

  it("F3c. a goal taken back, then a new one: the event has the new goal's id, not the cached one", async () => {
    const t = s("2026-12-02T20:00:00-05:00");
    const at = async (dt: number, ours: string, sm: Json) => {
      ht.clocks = { "1029424": live424(ours) };
      ht.summaries = { "1029424": sm };
      return (await fetchRoc(t + dt, KEY)).event?.id;
    };
    expect(await at(0, "3", sum424Lagging())).toBe("1029424-155632");
    expect(await at(25, "4", j(sum424))).toBe("1029424-155634");
    expect(await at(50, "3", sum424Lagging())).toBe("1029424-155632");
    expect(summaryCalls()).toBe(2); // the goal before is still cached
    expect(await at(75, "4", sum424Replaced("155700"))).toBe("1029424-155700");
    expect(summaryCalls()).toBe(3);
    // Back to no goal of ours at all, then one: the same.
    await at(100, "0", sum424Lagging());
    expect(await at(125, "4", sum424Replaced("155701"))).toBe("1029424-155701");
    expect(summaryCalls()).toBe(4);
  });

  it("F3d. the count fell while another isolate was asked: the live summary is refreshed after 5 min", async () => {
    const t = s("2026-12-02T20:00:00-05:00");
    ht.clocks = { "1029424": live424("4") };
    ht.summaries = { "1029424": j(sum424) };
    expect((await fetchRoc(t, KEY)).event?.id).toBe("1029424-155634");
    ht.summaries = { "1029424": sum424Replaced("155700") };
    expect((await fetchRoc(t + 299, KEY)).event?.id).toBe("1029424-155634");
    expect((await fetchRoc(t + 300, KEY)).event?.id).toBe("1029424-155700");
    expect(summaryCalls()).toBe(2);
    // The refresh fails: the event stays.
    ht.fail = new Set(["summary"]);
    expect((await fetchRoc(t + 600, KEY)).event?.id).toBe("1029424-155700");
    expect(summaryCalls()).toBe(3);
  });

  it("F3e. a summary that still lists a goal the clock no longer counts is asked for again after 60 s", async () => {
    const t = s("2026-12-02T20:00:00-05:00");
    ht.clocks = { "1029424": live424("3") };
    ht.summaries = { "1029424": j(sum424) };
    await fetchRoc(t, KEY);
    ht.summaries = { "1029424": sum424Lagging() };
    expect((await fetchRoc(t + 60, KEY)).event?.id).toBe("1029424-155632");
  });

  it("F3f. a live away game built every 20 s for 2.5 h asks for the summary at most 32 times; the final keeps its 6 h", async () => {
    const t = s("2026-12-02T19:05:00-05:00");
    ht.clocks = { "1029424": live424("4") };
    ht.summaries = { "1029424": j(sum424) };
    for (let dt = 0; dt < 9000; dt += 20) await fetchRoc(t + dt, KEY);
    expect(summaryCalls()).toBeLessThanOrEqual(32);
    const live = summaryCalls();
    ht.clocks = { "1029424": j(clock424) };
    for (let dt = 9000; dt < 9000 + 3600; dt += 60) await fetchRoc(t + dt, KEY);
    expect(summaryCalls()).toBeLessThanOrEqual(live + 1);
  });

  it("F4. a home game night built every 20 s: pre 3 h + 2.5 h live + 30 min post <= 70 HockeyTech calls; to 06:00 adds only 6-hourly refreshes", async () => {
    const start = s("2026-12-05T17:05:00-05:00");
    const end = start + 9000;
    ht.schedule = schedule448Unplayed();
    let last = "";
    let inWindow = -1;
    for (let t = start - 3 * 3600; t < s("2026-12-06T06:00:00-05:00"); t += 20) {
      if (t >= end + 1800 && inWindow < 0) inWindow = ht.calls.length;
      ht.clocks = { "1029448": clock448As(t < start ? "pre" : t < end ? "in" : "post") };
      if (t >= end) ht.schedule = undefined; // the final reaches the schedule with the clock
      last = (await fetchRoc(t, KEY, 1600)).state;
    }
    expect(last).toBe("post");
    expect(inWindow).toBeLessThanOrEqual(70); // 36 pre clocks + 30 live + 1 final + schedule 2 + standings 1
    expect(ht.calls.length).toBeLessThanOrEqual(inWindow + 4); // overnight: standings, schedule, final clock at 6 h
    expect(clockCalls("1029448")).toBeLessThanOrEqual(68);
    expect(summaryCalls()).toBe(0);
  });

  it("F5. post until 06:00 survives midnight when the cached schedule predates the final (15 min refresh)", async () => {
    ht.schedule = schedule448Unplayed();
    ht.clocks = { "1029448": clock448As("in") };
    expect((await fetchRoc(s("2026-12-05T19:00:00-05:00"), KEY)).state).toBe("in");
    expect((await fetchRoc(s("2026-12-05T19:30:00-05:00"), KEY)).state).toBe("in"); // < 2.5 h past the start: 6 h TTL
    expect(scheduleCalls()).toBe(1);
    ht.schedule = undefined; // the schedule now shows the final
    ht.clocks = { "1029448": clock448As("post") };
    const b = await fetchRoc(s("2026-12-06T00:30:00-05:00"), KEY);
    expect(b).toMatchObject({ state: "post", home: true, us: { score: 3 }, opp: { abbr: "BEL", score: 4 } });
    expect(scheduleCalls()).toBe(2);
  });

  it("F8. every real HockeyTech request logs 'ht call <name>' (key-free); cache hits log nothing", async () => {
    const log = vi.spyOn(console, "log");
    const now = s("2026-12-11T12:00:00-05:00");
    await fetchRoc(now, KEY);
    const lines = log.mock.calls.map((c) => c.join(" ")).sort();
    expect(lines).toEqual(["ht call clock 1029477", "ht call schedule", "ht call standings"]);
    await fetchRoc(now + 60, KEY);
    expect(log).toHaveBeenCalledTimes(3);
    expect(JSON.stringify(log.mock.calls)).not.toContain(KEY);
    expect(JSON.stringify(log.mock.calls)).not.toContain("lscluster");
  });
});

describe("final review fix A (live away clock blips)", () => {
  beforeEach(() => {
    _resetHtCache();
    // the schedule as it was before 1029424 (Dec 2 at CLE) went final: its clock is a required call
    const sched = j(scheduleRaw);
    Object.assign(sched[0].sections[0].data.find((x: Json) => x.row.game_id === "1029424").row, { game_status: "7:00 pm EST", home_goal_count: "-", visiting_goal_count: "-" });
    ht = { calls: [], clocks: { "1029424": j(clock424Live) }, summaries: { "1029424": j(sum424) }, schedule: sched };
    installHtStub();
  });
  afterEach(() => {
    vi.unstubAllGlobals();
    vi.restoreAllMocks();
  });
  const t = s("2026-12-02T20:00:00-05:00");

  it("A1. one 500 on a live away clock: that build reuses the <= 60 s cached clock (src ht, detail true); 20 s later it fetches again", async () => {
    expect(await fetchRoc(t, KEY, 1600)).toMatchObject({ src: "ht", state: "in", detail: true, clock: "8:05" });
    ht.fail = new Set(["clock"]);
    ht.failStatus = 500;
    expect(await fetchRoc(t + 20, KEY, 1600)).toMatchObject({ src: "ht", state: "in", detail: true, clock: "8:05" });
    expect(clockCalls("1029424")).toBe(2);
    ht.fail = undefined;
    expect(await fetchRoc(t + 40, KEY, 1600)).toMatchObject({ src: "ht", state: "in", detail: true });
    expect(clockCalls("1029424")).toBe(3);
    // success reset the streak: the next failure backs off 20 s again
    ht.fail = new Set(["clock"]);
    await fetchRoc(t + 60, KEY, 1600);
    await fetchRoc(t + 79, KEY, 1600);
    expect(clockCalls("1029424")).toBe(4);
    await fetchRoc(t + 80, KEY, 1600);
    expect(clockCalls("1029424")).toBe(5);
  });

  it("A2. consecutive failures back off 20 -> 40 -> 80 s (cap 300); without a fresh cached clock the build throws", async () => {
    await fetchRoc(t, KEY, 1600);
    ht.fail = new Set(["clock"]);
    ht.failStatus = 503;
    const at = async (dt: number) => fetchRoc(t + dt, KEY, 1600).then((b) => b.src, (e: Error) => e.message);
    expect(await at(20)).toBe("ht"); // fail #1 -> 20 s
    expect(clockCalls()).toBe(2);
    expect(await at(39)).toBe("ht"); // backing off, cache 39 s old
    expect(clockCalls()).toBe(2);
    expect(await at(40)).toBe("ht"); // fail #2 -> 40 s
    expect(clockCalls()).toBe(3);
    expect(await at(79)).toBe("ht clock 1029424: backing off"); // cache 79 s old: no reuse
    expect(clockCalls()).toBe(3);
    expect(await at(80)).toBe("ht clock 1029424: http 503"); // fail #3 -> 80 s
    expect(clockCalls()).toBe(4);
    expect(await at(159)).toBe("ht clock 1029424: backing off");
    expect(clockCalls()).toBe(4);
    await at(160); // fail #4 -> 160 s
    await at(319);
    expect(clockCalls()).toBe(5);
    await at(320); // fail #5 -> 300 s (cap)
    await at(619);
    expect(clockCalls()).toBe(6);
    await at(620);
    expect(clockCalls()).toBe(7);
  });

  it("A3. a bad-key signature on the away clock still backs off 30 min; a home game's required clock still 10 min", async () => {
    await fetchRoc(t, KEY, 1600);
    ht.fail = new Set(["clock"]);
    ht.failStatus = 403;
    await fetchRoc(t + 20, KEY, 1600);
    await fetchRoc(t + 20 + 1799, KEY, 1600).catch(() => undefined);
    expect(clockCalls()).toBe(2);
    await fetchRoc(t + 20 + 1800, KEY, 1600).catch(() => undefined);
    expect(clockCalls()).toBe(3);
    // home: 1029448 live at 18:00 Dec 5
    _resetHtCache();
    ht.calls = [];
    ht.schedule = schedule448Unplayed();
    ht.fail = undefined;
    ht.clocks = { "1029448": clock448As("in") };
    const h = s("2026-12-05T18:00:00-05:00");
    await fetchRoc(h, KEY, 1600);
    ht.fail = new Set(["clock"]);
    ht.failStatus = 500;
    await fetchRoc(h + 300, KEY, 1600).catch(() => undefined);
    await fetchRoc(h + 300 + 599, KEY, 1600).catch(() => undefined);
    expect(clockCalls("1029448")).toBe(2);
    await fetchRoc(h + 900, KEY, 1600).catch(() => undefined);
    expect(clockCalls("1029448")).toBe(3);
  });
});

describe("final review fixes (mapRoc)", () => {
  it("F6. empty shootoutDetails arrays (hasShootout false) do not force SO", () => {
    const now = s("2026-12-02T21:30:00-05:00");
    const r = rowsAt("2026-12-02T21:30:00-05:00", ["1029424", "1029448"]);
    const c = j(clock424Live);
    Object.assign(c.GC.Clock, { period: "4", period_name: "OT", progress: "04:40 OT", game_clock: "00:04:40" });
    const sm = j(sum424);
    sm.hasShootout = false;
    sm.shootoutDetails = { homeTeamShots: [], visitingTeamShots: [], winningTeam: null };
    expect(mapRoc(inputs({ rows: r, clock: c, summary: sm }), now)).toMatchObject({ per: "OT", clock: "4:40", so: null });
    sm.hasShootout = true;
    expect(mapRoc(inputs({ rows: r, clock: c, summary: sm }), now).per).toBe("SO");
  });

  it("F7. an unknown opponent's upstream team_code is used only when it is 2-4 capital letters", () => {
    const now = s("2026-12-02T20:00:00-05:00");
    const r = rowsAt("2026-12-02T20:00:00-05:00", ["1029424", "1029448"]).map((x) => (x.gameId === "1029424" ? { ...x, oppCode: "" } : x));
    const at = (team_code: unknown) => {
      const c = j(clock424Live);
      c.GC.Clock.home_team = { ...c.GC.Clock.home_team, team_code };
      return mapRoc(inputs({ rows: r, clock: c }), now).opp.abbr;
    };
    expect(at("XYZ")).toBe("XYZ");
    expect(at("CL")).toBe("CL");
    expect(at("<b>CLE</b>")).toBe("");
    expect(at("cle")).toBe("");
    expect(at("ABCDE")).toBe("");
    expect(at(42)).toBe("");
  });
});

describe("perSumFromClock (intermission period summary)", () => {
  const int = (): Json => structuredClone((clock424Int as Json).GC.Clock);

  it("1st-period goals and shots from the INT clock, ours first (ROC is visiting)", () => {
    // scoring home {1:0} visiting {1:2}; shots home {1:2} visiting {1:13}; the later keys in the fixture are ignored.
    expect(perSumFromClock(int(), "1ST", false)).toEqual({ per: "1ST", goals: { us: 2, opp: 0 }, sog: { us: 13, opp: 2 } });
    expect(perSumFromClock(int(), "1ST", true)).toEqual({ per: "1ST", goals: { us: 0, opp: 2 }, sog: { us: 2, opp: 13 } });
  });

  it("uses the clock's period key", () => {
    const c = int();
    c.period = "2";
    expect(perSumFromClock(c, "2ND", false)).toEqual({ per: "2ND", goals: { us: 2, opp: 2 }, sog: { us: 11, opp: 11 } });
  });

  it("missing keys give null pieces, never zeros", () => {
    const c = int();
    delete c.shots_on_goal.home["1"];
    expect(perSumFromClock(c, "1ST", false)).toEqual({ per: "1ST", goals: { us: 2, opp: 0 }, sog: null });
    const d = int();
    delete d.scoring.visiting["1"];
    expect(perSumFromClock(d, "1ST", false)).toEqual({ per: "1ST", goals: null, sog: { us: 13, opp: 2 } });
    const e = int();
    delete e.scoring;
    delete e.shots_on_goal;
    expect(perSumFromClock(e, "1ST", false)).toBeNull();
    const f = int();
    f.scoring.home["1"] = "";
    f.shots_on_goal.visiting["1"] = "x";
    expect(perSumFromClock(f, "1ST", false)).toBeNull();
    expect(perSumFromClock(null, "1ST", false)).toBeNull();
  });

  it("an unknown period label or key gives null", () => {
    expect(perSumFromClock(int(), "", false)).toBeNull();
    expect(perSumFromClock(int(), "SO", false)).toBeNull();
    const c = int();
    c.period = "";
    expect(perSumFromClock(c, "1ST", false)).toBeNull();
  });

  it("mapRoc: only in a break; live play has none", () => {
    const now = s("2026-12-02T19:45:00-05:00");
    const r = rowsAt("2026-12-02T19:45:00-05:00", ["1029424", "1029448"]);
    expect(mapRoc(inputs({ rows: r, clock: j(clock424Int), summary: j(sum424) }), now).perSum).toEqual({
      per: "1ST",
      goals: { us: 2, opp: 0 },
      sog: { us: 13, opp: 2 },
    });
    const live = mapRoc(inputs({ rows: rowsAt("2026-12-02T20:30:00-05:00", ["1029424", "1029448"]), clock: j(clock424Live), summary: j(sum424) }), s("2026-12-02T20:30:00-05:00"));
    expect(live.brk).toBe(false);
    expect(live.perSum).toBeNull();
  });
});
