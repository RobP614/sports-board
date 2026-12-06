import { env } from "cloudflare:workers";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { emptyHockey } from "../src/board";
import { etDay, etTime } from "../src/et";
import { _resetHtCache, fetchRoc, mapRoc, parseSchedule, pickHtGames, rocPoll, type RocInputs } from "../src/ht";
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
    const now = s("2026-12-02T23:30:00-05:00");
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
      fin: "",
      next: nextOf(r, "1029448"),
      poll: 900,
    });
    expect(b.next?.abbr).toBe("BEL");
  });

  it("3. away shootout win: fin SO, so from the summary's shootout attempts", () => {
    const now = s("2026-11-29T22:00:00-05:00");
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
      event: { id: "1029416-final", type: "WIN", who: "" },
      fin: "SO",
      next: nextOf(r, "1029424"),
      poll: 900,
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
  delays?: Record<string, number>; // call kind -> answer after this many ms (aborts honoured)
}
let ht: HtUp;
const jsonp = (x: unknown): string => `(${JSON.stringify(x)})`;

function htResponse(call: Call, q: (k: string) => string, href: string): Response {
  const kind =
    call.view === "schedule" ? "schedule" : call.feed === "modulekit" ? "standings" : call.tab === "clock" ? "clock" : call.view === "gameSummary" ? "summary" : "";
  if (ht.fail?.has(kind)) return new Response("nope", { status: 404 });
  if (ht.status) return new Response(`denied ${href}`, { status: ht.status });
  if (ht.raw !== undefined) return new Response(ht.raw, { status: 200 });
  let body: string | null = null;
  if (kind === "schedule") body = jsonp(scheduleRaw);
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
    const t = s("2026-12-02T23:30:00-05:00");
    const b = await fetchRoc(t, KEY);
    expect(b).toMatchObject({ state: "post", event: { id: "1029424-final", type: "WIN", who: "" } });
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

  it("fix 1b. a failed summary is backed off too; a required clock failure is not cached", async () => {
    ht.clocks = { "1029424": j(clock424Live) };
    ht.fail = new Set(["summary"]);
    const t = s("2026-12-02T20:00:00-05:00");
    await fetchRoc(t, KEY);
    await fetchRoc(t + 25, KEY);
    expect(summaryCalls()).toBe(1);
    // 1029477 at 18:00 Dec 11: unplayed, inside 3 h of its start -> its clock is required: every build retries and throws
    ht.fail = new Set(["clock"]);
    const g = s("2026-12-11T18:00:00-05:00");
    await expect(fetchRoc(g, KEY)).rejects.toThrow(/^ht clock 1029477: http 404$/);
    await expect(fetchRoc(g + 1, KEY)).rejects.toThrow(/^ht clock 1029477: http 404$/);
    expect(clockCalls("1029477")).toBe(2);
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

  it("fix 3. concurrent builds share in-flight fetches", async () => {
    const now = s("2026-12-11T12:00:00-05:00");
    const [a, b] = await Promise.all([fetchRoc(now, KEY), fetchRoc(now, KEY)]);
    expect(a).toEqual(b);
    expect(scheduleCalls()).toBe(1);
    expect(standingsCalls()).toBe(1);
    expect(clockCalls("1029477")).toBe(1);
  });
});
