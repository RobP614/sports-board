/** GET /v2/board (SPEC §7.7): the picked teams' blocks. */
import { createExecutionContext, waitOnExecutionContext } from "cloudflare:test";
import { env } from "cloudflare:workers";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import worker from "../src/index";
import { _resetBlockMemory, freshKey, lastGoodKey } from "../src/blocks";
import { emptyHockey, type BoardResponse, type HockeyBlock } from "../src/board";
import { ESPN_URLS, _resetEspnMemo } from "../src/espn";
import { ESPN_NHL } from "../src/espn_nhl";
import { CATALOG } from "../src/gen/catalog";
import { _resetHtCache } from "../src/ht";
import { NHL, _resetNhlMemo } from "../src/nhl";
import { buildBillsGame } from "../src/map";
import type { BillsResponse } from "../src/types";
import { composeV2, nflTeam, pickTeams, type V2Board, type V2Team } from "../src/v2";
import { AMERKS_URL, _resetWebCache } from "../src/web_roc";
import { caseByName } from "./helpers";

import espnSchedule from "./fixtures/espn-schedule-buf-raw.json";
import schedBuf from "./fixtures/nhl/club-schedule-season-BUF.json";
import standingsBuf from "./fixtures/nhl/standings-now.json";
import landing462 from "./fixtures/nhl/landing-2026020462.json";
import landing481Live from "./fixtures/nhl/live/20261207T031022Z-landing.json";
import schedChi from "./fixtures/nhl-any/schedule-CHI.json";
import schedVgk from "./fixtures/nhl-any/schedule-VGK.json";
import schedLak from "./fixtures/nhl-any/schedule-LAK.json";
import schedUta from "./fixtures/nhl-any/schedule-UTA.json";
import schedTbl from "./fixtures/nhl-any/schedule-TBL.json";
import schedNsh from "./fixtures/nhl-any/schedule-NSH.json";
import standingsAny from "./fixtures/nhl-any/standings.json";
import timeTbd from "./fixtures/espn-time-tbd-20270101.json";
import sixTeams from "./fixtures/v2/six-teams.json";
import board1229 from "./fixtures/nhl-any/espn-scoreboard.json";
import live628 from "./fixtures/nhl-any/landing-LIVE-628.json";
import htSchedule from "./fixtures/ahl/schedule-323.json";
import htStandings from "./fixtures/ahl/standings.json";
import htClock477 from "./fixtures/ahl/game-1029477-gc-clock.json";
import htClock424Live from "./fixtures/ahl/game-1029424-gc-clock-LIVE.json";
import htClock424Final from "./fixtures/ahl/game-1029424-gc-clock.json";
import htSum424 from "./fixtures/ahl/game-1029424-statview-gameSummary.json";
import amerksExcerpt from "./fixtures/ahl/amerks-games-excerpt.html?raw";

const s = (iso: string): number => Math.floor(Date.parse(iso) / 1000);
const clone = <T>(x: T): T => structuredClone(x);

/* ---------- upstream stub: URL -> body; anything else 404 ---------- */

let bodies: Map<string, unknown>;
let ht: ((u: URL) => unknown) | null;
let amerks: string | null;
let calls: string[];
const count = (url: string) => calls.filter((u) => u === url).length;

function stub(): void {
  vi.stubGlobal("fetch", async (input: RequestInfo | URL) => {
    const url = typeof input === "string" ? input : input instanceof URL ? input.href : input.url;
    calls.push(url);
    if (url.startsWith("https://lscluster.hockeytech.com/")) {
      const b = ht?.(new URL(url));
      return b === undefined || b === null ? new Response("not found", { status: 404 }) : new Response(JSON.stringify(b));
    }
    if (url === AMERKS_URL) return amerks === null ? new Response("not found", { status: 404 }) : new Response(amerks);
    if (bodies.has(url)) return Response.json(bodies.get(url));
    return new Response("not found", { status: 404 });
  });
}

function useBills(name: string, patch?: (c: ReturnType<typeof caseByName>) => void): void {
  const c = caseByName(name);
  patch?.(c);
  bodies.set(ESPN_URLS.scoreboard, c.scoreboard);
  bodies.set(ESPN_URLS.team, c.team);
  bodies.set(ESPN_URLS.schedule, espnSchedule);
  if (c.summary) bodies.set(ESPN_URLS.summary(String(c.scoreboard.events[0].id)), c.summary);
}

function useNhl(code: string, schedule: unknown): void {
  bodies.set(NHL.scheduleOf(code), schedule);
}

function htFeeds(clocks: Record<string, unknown>, summaries: Record<string, unknown> = {}): void {
  ht = (u) => {
    const q = (k: string) => u.searchParams.get(k);
    if (q("view") === "schedule") return htSchedule;
    if (q("type") === "standings") return htStandings;
    if (q("tab") === "clock") return clocks[q("game_id")!] ?? null;
    if (q("view") === "gameSummary") return summaries[q("game_id")!] ?? null;
    return null;
  };
}

async function get(path: string): Promise<Response> {
  const ctx = createExecutionContext();
  const res = await worker.fetch(new Request(`https://relay.test${path}`), env, ctx);
  await waitOnExecutionContext(ctx);
  return res;
}
const v2 = async (teams: string): Promise<V2Board> => (await get(`/v2/board?teams=${teams}`)).json();
const board = async (): Promise<BoardResponse> => (await get("/board")).json();
const byId = (b: V2Board, id: string): V2Team => b.teams.find((t) => t.id === id)!;
const hockey = (b: V2Board, id: string) => byId(b, id) as Extract<V2Team, { league: "nhl" | "ahl" }>;
const nfl = (b: V2Board) => byId(b, "nfl.buf") as Extract<V2Team, { league: "nfl" }>;

/** Forget every cached block and upstream copy (a new isolate). */
async function coldStart(): Promise<void> {
  _resetBlockMemory();
  _resetHtCache();
  _resetWebCache();
  _resetEspnMemo();
  _resetNhlMemo();
  const keys = [...CATALOG.map((t) => `v2-${t.id}`), "bills", "sabres", "roc"];
  for (const k of keys) {
    await caches.default.delete(freshKey(k));
    await caches.default.delete(lastGoodKey(k));
  }
}

/** Only the fresh copies expire: the last-good copies and the NHL data stay. */
async function expireFresh(ids: string[]): Promise<void> {
  const { _expireBlockFresh } = await import("../src/blocks");
  _expireBlockFresh();
  for (const id of ids) await caches.default.delete(freshKey(`v2-${id}`));
}

const at = (iso: string): void => {
  vi.setSystemTime(Date.parse(iso));
};

beforeEach(async () => {
  bodies = new Map();
  ht = null;
  amerks = null;
  calls = [];
  stub();
  vi.useFakeTimers({ toFake: ["Date"] });
  await coldStart();
});
afterEach(() => {
  vi.unstubAllGlobals();
  vi.useRealTimers();
});

/* ---------- query ---------- */

describe("team list", () => {
  const ids = (raw: string | null) => pickTeams(raw).map((t) => t.id);

  it("comma-separated, lower-cased, unknown and repeated ids dropped, order kept, first 6", () => {
    expect(ids("NHL.VGK,nope,nfl.buf, nhl.chi ,nhl.vgk,,ahl.roc")).toEqual(["nhl.vgk", "nfl.buf", "nhl.chi", "ahl.roc"]);
    expect(ids("x,nhl.ana,nhl.bos,nhl.buf,nhl.cgy,nhl.car,nhl.chi,nhl.col")).toEqual(["nhl.ana", "nhl.bos", "nhl.buf", "nhl.cgy", "nhl.car", "nhl.chi"]);
    expect(ids(null)).toEqual([]);
    expect(ids("")).toEqual([]);
  });

  it("object property names are just unknown ids", () => {
    expect(ids("__proto__,constructor,toString,hasOwnProperty,valueOf")).toEqual([]);
  });

  it.each([null, "", "nope,also.nope", "__proto__"])("no team (%s): 200, empty list, poll 900, no upstream call", async (teams) => {
    at("2026-12-30T00:30:00Z");
    const res = await get(teams === null ? "/v2/board" : `/v2/board?teams=${teams}`);
    expect(res.status).toBe(200);
    expect(await res.json()).toEqual({ v: 2, ts: s("2026-12-30T00:30:00Z"), poll: 900, teams: [] });
    expect(calls).toEqual([]);
  });

  it.each([
    ["10 KB of junk", "a".repeat(10_000)],
    ["10 KB of commas", ",".repeat(10_000)],
    ["10 KB of repeats", "nhl.chi,".repeat(1300)],
    ["upper case", "NHL.CHI,NFL.BUF,AHL.ROC"],
    ["40 ids", CATALOG.slice(0, 40).map((t) => t.id).join(",") + ",nhl.chi,nhl.vgk,nhl.lak,nhl.uta,nhl.tbl,nhl.nsh"],
    ["encoded commas", "nhl.chi%2Cnhl.vgk%2cnhl.lak"],
    ["broken escapes", "%ZZ,%,nhl.chi,%C3"],
    ["repeated parameter", "nhl.chi&teams=nhl.vgk&teams[]=x&__proto__=1"],
  ])("hostile query (%s): 200 and at most 6 teams, even with every upstream down", async (_name, teams) => {
    at("2026-12-30T00:30:00Z");
    const res = await get(`/v2/board?teams=${teams}`);
    expect(res.status).toBe(200);
    const b = (await res.json()) as V2Board;
    expect(b.v).toBe(2);
    expect(b.teams.length).toBeLessThanOrEqual(6);
    expect(new Set(b.teams.map((t) => t.id)).size).toBe(b.teams.length);
  });

  it("the reply lists the teams in the order asked", async () => {
    at("2026-12-30T00:30:00Z");
    const b = await v2("nhl.vgk,nfl.buf,ahl.roc,nhl.chi");
    expect(b.teams.map((t) => [t.id, t.league])).toEqual([
      ["nhl.vgk", "nhl"],
      ["nfl.buf", "nfl"],
      ["ahl.roc", "ahl"],
      ["nhl.chi", "nhl"],
    ]);
  });
});

describe("routes and headers", () => {
  it("the same headers as /board", async () => {
    at("2026-12-30T00:30:00Z");
    const a = await get("/board");
    const b = await get("/v2/board?teams=nhl.chi");
    expect([...b.headers]).toEqual([...a.headers]);
    const c = await get("/v2/board/?teams=nhl.chi");
    expect(c.status).toBe(200);
  });

  it("/ lists /v2/board", async () => {
    const body = (await (await get("/")).json()) as { endpoints: string[] };
    expect(body.endpoints).toContain("/v2/board?teams=<ids>");
  });
});

/* ---------- a game with no time yet ---------- */

describe("NFL next game whose time is not set", () => {
  const nextOf = (ev: unknown) =>
    nflTeam("nfl.buf", buildBillsGame({ scoreboard: { events: [] }, team: { team: { nextEvent: [ev] } } }, Date.parse("2027-01-05T17:00:00Z"))).next;

  it("carries the day and TBD as text, so the board does not print the midnight placeholder", () => {
    expect(nextOf(timeTbd.schedule)).toMatchObject({ gid: "espn:401873181", start: 1799557200, home: true, abbr: "NYJ", day: "SUN 1/10", time: "TBD" });
  });

  it("no text once the time is set: the board makes its own", () => {
    const next = nextOf({ ...timeTbd.schedule, timeValid: true, competitions: [{ ...timeTbd.schedule.competitions[0], timeValid: true }] });
    expect(next).not.toHaveProperty("day");
    expect(next).not.toHaveProperty("time");
  });
});

/* ---------- failures ---------- */

describe("one team's upstream failing", () => {
  it("cold: a stale empty block with poll 60 for that team, the other fresh, no top-level stale", async () => {
    at("2026-12-30T00:13:36Z");
    useNhl("TBL", schedTbl);
    bodies.set(NHL.standings, standingsAny);
    bodies.set(NHL.landing(2026020628), live628);
    const b = await v2("nhl.tbl,nhl.chi");
    expect(hockey(b, "nhl.tbl")).toMatchObject({ state: "in", us: { score: 1 } });
    expect(hockey(b, "nhl.tbl").stale).toBeUndefined();
    expect(hockey(b, "nhl.chi")).toEqual({ id: "nhl.chi", league: "nhl", gid: "", start: 0, ...emptyHockey("nhl"), poll: 60, stale: true });
    expect(b.stale).toBeUndefined();
    expect(b.poll).toBe(10);
  });

  it("warm: the last good block, stale, poll <= 300", async () => {
    at("2026-12-30T00:13:36Z");
    useNhl("TBL", schedTbl);
    useNhl("NSH", schedNsh);
    bodies.set(NHL.standings, standingsAny);
    bodies.set(NHL.landing(2026020628), live628);
    const good = await v2("nhl.tbl,nhl.nsh");
    await expireFresh(["nhl.tbl", "nhl.nsh"]);
    _resetNhlMemo();
    bodies.delete(NHL.scheduleOf("NSH")); // and no ESPN scoreboard either
    at("2026-12-30T00:14:36Z");
    const b = await v2("nhl.tbl,nhl.nsh");
    expect(hockey(b, "nhl.tbl")).toEqual(hockey(good, "nhl.tbl"));
    expect(hockey(b, "nhl.nsh")).toEqual({ ...hockey(good, "nhl.nsh"), stale: true });
    expect(b.stale).toBeUndefined();
  });

  it("top-level stale only when every team is stale", async () => {
    at("2026-12-30T00:30:00Z");
    const b = await v2("nhl.chi,nfl.buf,ahl.roc");
    expect(b.stale).toBe(true);
    expect(b.poll).toBe(60);
    expect(b.teams.every((t) => t.stale === true && t.poll === 60 && t.gid === "" && t.start === 0)).toBe(true);
    expect(nfl(b)).toMatchObject({ state: "none", us: { score: 0, to: 0, rec: "" }, poss: null, next: null });
    expect(nfl(b)).not.toHaveProperty("buf");
    expect(nfl(b)).not.toHaveProperty("ts");
    expect(nfl(b)).not.toHaveProperty("v");
  });
});

describe("NHL sources", () => {
  it("ESPN when the NHL API fails, for a team whose codes differ, one scoreboard for all", async () => {
    at("2026-12-30T00:30:00Z");
    bodies.set(ESPN_NHL.scoreboard, board1229);
    const b = await v2("nhl.tbl,nhl.sjs,nhl.njd,nhl.uta");
    expect(b.teams.map((t) => t.gid)).toEqual(["espn:401893021", "espn:401893025", "espn:401893027", "espn:401893027"]);
    expect(b.teams.every((t) => t.league === "nhl" && t.src === "espn" && !t.stale)).toBe(true);
    expect(hockey(b, "nhl.tbl").opp.abbr).toBe("NSH");
    expect(hockey(b, "nhl.uta").next).toMatchObject({ gid: "espn:401893027", abbr: "NJD", home: true });
    expect(count(ESPN_NHL.scoreboard)).toBe(1);
  });

  it("two picked teams in one game: mirrored, same gid, one landing fetch", async () => {
    at("2026-12-30T01:40:00Z");
    useNhl("CHI", schedChi);
    useNhl("VGK", schedVgk);
    bodies.set(NHL.standings, standingsAny);
    bodies.set(NHL.landing(2026020631), {
      id: 2026020631,
      gameState: "LIVE",
      periodDescriptor: { number: 2, periodType: "REG", maxRegulationPeriods: 3 },
      clock: { timeRemaining: "08:42", inIntermission: false },
      awayTeam: { abbrev: "VGK", score: 2, sog: 14 },
      homeTeam: { abbrev: "CHI", score: 3, sog: 11 },
    });
    const b = await v2("nhl.chi,nhl.vgk");
    const chi = hockey(b, "nhl.chi");
    const vgk = hockey(b, "nhl.vgk");
    expect(chi).toMatchObject({ gid: "nhl:2026020631", start: s("2026-12-30T01:00:00Z"), home: true, us: { score: 3 }, opp: { abbr: "VGK", score: 2 } });
    expect(vgk).toMatchObject({ gid: "nhl:2026020631", start: s("2026-12-30T01:00:00Z"), home: false, us: { score: 2 }, opp: { abbr: "CHI", score: 3 } });
    expect(chi.next).toEqual({ gid: "nhl:2026020651", start: s("2027-01-01T20:00:00Z"), home: true, abbr: "BOS", bg: expect.any(String) });
    expect(count(NHL.landing(2026020631))).toBe(1);
    expect(count(NHL.standings)).toBe(1);
  });

  it("LAK and UTA from the NHL API", async () => {
    at("2026-12-29T06:00:00Z");
    useNhl("LAK", schedLak);
    useNhl("UTA", schedUta);
    bodies.set(NHL.standings, standingsAny);
    bodies.set(NHL.landing(2026020625), { id: 2026020625, gameState: "OFF", awayTeam: { abbrev: "LAK", score: 3 }, homeTeam: { abbrev: "VAN", score: 2 } });
    const b = await v2("nhl.lak,nhl.uta");
    expect(hockey(b, "nhl.lak")).toMatchObject({ state: "post", gid: "nhl:2026020625", us: { score: 3, rec: "17-17-3" }, opp: { abbr: "VAN" } });
    expect(hockey(b, "nhl.uta")).toMatchObject({ state: "pre", gid: "nhl:2026020634", us: { rec: "20-15-5" }, next: { abbr: "NJD", home: true } });
  });
});

/* ---------- finals ---------- */

describe("finals", () => {
  /** CHI's 2026-12-29 game, over, 4-2. */
  function chiFinal(): unknown {
    const sc = clone(schedChi) as any;
    const g = sc.games.find((x: any) => x.id === 2026020631);
    g.gameState = "OFF";
    g.homeTeam.score = 4;
    g.awayTeam.score = 2;
    return sc;
  }

  it.each([
    ["02:00 ET", "2026-12-30T07:00:00Z"],
    ["07:00 ET", "2026-12-30T12:00:00Z"],
    ["10:59 ET", "2026-12-30T15:59:00Z"],
  ])("/v2 still has the final at %s", async (_n, iso) => {
    at(iso);
    useNhl("CHI", chiFinal());
    bodies.set(NHL.standings, standingsAny);
    const b = await v2("nhl.chi");
    expect(hockey(b, "nhl.chi")).toMatchObject({ state: "post", us: { score: 4 }, next: { abbr: "BOS" } });
  });

  it("/v2 drops it at 11:00 EST (06:00 in Hawaii)", async () => {
    at("2026-12-30T16:00:00Z");
    useNhl("CHI", chiFinal());
    bodies.set(NHL.standings, standingsAny);
    expect(hockey(await v2("nhl.chi"), "nhl.chi").state).toBe("pre");
  });

  it("/board still drops a final at 06:00 ET that /v2 keeps", async () => {
    // 462: BUF at VAN, start 9 PM ET Dec 4.
    useNhl("BUF", schedBuf);
    bodies.set(NHL.standings, standingsBuf);
    bodies.set(NHL.landing(2026020462), landing462);
    at("2026-12-05T10:59:00Z");
    expect((await board()).sabres.state).toBe("post");
    await coldStart();
    at("2026-12-05T11:00:00Z");
    expect((await board()).sabres.state).toBe("pre");
    expect(hockey(await v2("nhl.buf"), "nhl.buf")).toMatchObject({ state: "post", gid: "nhl:2026020462" });
  });

  it("a final whose next game is within 3 h asks for poll 60", async () => {
    const sc = chiFinal() as any;
    sc.games.find((x: any) => x.id === 2026020651).startTimeUTC = "2026-12-30T14:00:00Z";
    useNhl("CHI", sc);
    bodies.set(NHL.standings, standingsAny);
    at("2026-12-30T10:59:00Z"); // 3 h 1 min before
    expect(hockey(await v2("nhl.chi"), "nhl.chi")).toMatchObject({ state: "post", poll: 900 });
    at("2026-12-30T11:00:00Z"); // the cached block is still 900: the rule applies when the reply is made
    const b = await v2("nhl.chi");
    expect(hockey(b, "nhl.chi")).toMatchObject({ state: "post", poll: 60 });
    expect(b.poll).toBe(60);
  });
});

/* ---------- the three original teams: /v2 agrees with /board ---------- */

/** What the /v2 NFL block must hold, from the /board one (the ids and the next game's side aside). */
function nflFromBoard(b: BillsResponse) {
  const { v: _v, ts: _ts, buf, poss, brk, next, ...rest } = b;
  return {
    ...rest,
    us: buf,
    poss: poss === "BUF" ? "US" : poss,
    ...(brk ? { brk: brk === "to_buf" ? "to_us" : brk } : {}),
    next: next ? { start: next.kickoff, abbr: next.abbr, bg: next.bg, opp: next.opp, tv: next.tv } : null,
  };
}
function hockeyFromBoard(b: HockeyBlock) {
  const { next, ...rest } = b;
  return { ...rest, next: next ? { start: next.start, home: next.home, abbr: next.abbr, bg: next.bg } : null };
}
const strip = (t: V2Team) => {
  const { id: _i, league: _l, gid: _g, start: _s, next, ...rest } = t;
  if (!next) return { ...rest, next };
  const { gid: _ng, ...n } = next;
  if (t.league === "nfl") {
    const { home: _h, ...nn } = n;
    return { ...rest, next: nn };
  }
  return { ...rest, next: n };
};

async function compare(): Promise<V2Board> {
  const a = await board();
  const b = await v2("nfl.buf,nhl.buf,ahl.roc");
  expect(strip(nfl(b))).toEqual(nflFromBoard(a.bills));
  expect(strip(hockey(b, "nhl.buf"))).toEqual(hockeyFromBoard(a.sabres));
  expect(strip(hockey(b, "ahl.roc"))).toEqual(hockeyFromBoard(a.roc));
  expect(b.ts).toBe(a.ts);
  expect(b.poll).toBe(a.poll);
  return b;
}

function useSabres(schedule: unknown, landing?: [number, unknown]): void {
  useNhl("BUF", schedule);
  bodies.set(NHL.standings, standingsBuf);
  if (landing) bodies.set(NHL.landing(landing[0]), landing[1]);
}

describe("the three original teams on /v2 match /board", () => {
  it("before the games", async () => {
    at("2026-12-06T15:00:00Z");
    useBills("pregame-week");
    useSabres(schedBuf);
    htFeeds({ "1029477": htClock477 });
    const b = await compare();
    expect(nfl(b)).toMatchObject({ state: "pre" });
    expect(nfl(b).gid).toMatch(/^espn:\d+$/);
    expect(nfl(b).start).toBe(nfl(b).next!.start);
    expect(nfl(b).next!.gid).toBe(nfl(b).gid);
    expect(nfl(b).next!.home).toBe(nfl(b).home);
    expect(hockey(b, "nhl.buf")).toMatchObject({ state: "pre", gid: "nhl:2026020481", next: { gid: "nhl:2026020481" } });
    expect(hockey(b, "ahl.roc").gid).toMatch(/^ht:\d+$/);
  });

  it("live", async () => {
    at("2026-12-07T03:10:30Z");
    useBills("live-bills-ball");
    const sc = clone(schedBuf) as any;
    sc.games.find((g: any) => g.id === 2026020481).gameState = "LIVE";
    useSabres(sc, [2026020481, landing481Live]);
    htFeeds({ "1029477": htClock477 });
    const b = await compare();
    expect(nfl(b)).toMatchObject({ state: "in", poss: "US" });
    expect(nfl(b).gid).toMatch(/^espn:\d+$/);
    expect(nfl(b).start).toBeGreaterThan(0);
    expect(nfl(b).next!.gid).toMatch(/^espn:\d+$/);
    expect(nfl(b).next!.gid).not.toBe(nfl(b).gid);
    expect(hockey(b, "nhl.buf")).toMatchObject({ state: "in", gid: "nhl:2026020481", start: s("2026-12-07T01:00:00Z") });
  });

  it("live Amerks (away, HockeyTech)", async () => {
    at("2026-12-03T01:30:00Z"); // 8:30 PM ET Dec 2
    useBills("pregame-week");
    useSabres(schedBuf);
    htFeeds({ "1029424": htClock424Live }, { "1029424": htSum424 });
    const b = await compare();
    expect(hockey(b, "ahl.roc")).toMatchObject({ state: "in", gid: "ht:1029424", start: s("2026-12-03T00:00:00Z") });
  });

  it("finals (before 06:00 ET)", async () => {
    at("2026-12-03T03:45:00Z"); // 10:45 PM ET Dec 2
    useBills("final-win");
    useSabres(schedBuf, [2026020441, {}]);
    htFeeds({ "1029424": htClock424Final }, { "1029424": htSum424 });
    const b = await compare();
    expect(nfl(b).state).toBe("post");
    expect(hockey(b, "ahl.roc")).toMatchObject({ state: "post", gid: "ht:1029424" });
  });

  it("Sabres final", async () => {
    at("2026-12-05T04:45:00Z");
    useBills("final-loss");
    useSabres(schedBuf, [2026020462, landing462]);
    const b = await compare();
    expect(hockey(b, "nhl.buf")).toMatchObject({ state: "post", gid: "nhl:2026020462", event: { type: "WIN" } });
  });

  it("halftime", async () => {
    at("2026-12-06T23:10:00Z");
    useBills("halftime");
    useSabres(schedBuf);
    amerks = amerksExcerpt;
    const b = await compare();
    expect(nfl(b)).toMatchObject({ q: "HALF" });
    expect(hockey(b, "ahl.roc").gid).toBe(""); // amerks.com has no game ids
  });

  it("our timeout is to_us", async () => {
    at("2026-12-06T23:10:00Z");
    useBills("brk-to-opp", (c) => {
      const swap = (o: unknown) => JSON.parse(JSON.stringify(o).replace(/(Timeout #\d by )[A-Z]{2,4}/g, "$1BUF"));
      c.scoreboard = swap(c.scoreboard);
      c.summary = swap(c.summary);
    });
    useSabres(schedBuf);
    amerks = amerksExcerpt;
    const b = await compare();
    expect(nfl(b).brk).toBe("to_us");
  });

  it("/board's body is the same after /v2 has just run", async () => {
    at("2026-12-07T03:10:30Z");
    useBills("live-bills-ball");
    const sc = clone(schedBuf) as any;
    sc.games.find((g: any) => g.id === 2026020481).gameState = "LIVE";
    useSabres(sc, [2026020481, landing481Live]);
    amerks = amerksExcerpt;
    const alone = await (await get("/board")).text();
    await coldStart();
    await v2("nfl.buf,nhl.buf,ahl.roc,nhl.chi");
    expect(await (await get("/board")).text()).toBe(alone);
  });
});

/* ---------- size ---------- */

describe("reply size", () => {
  /** A live block with the longest values; the optional fields that can appear together are added by the caller. */
  const live = (id: string, extra: Partial<Omit<HockeyBlock, "next">>, league: "nhl" | "ahl" = "nhl"): V2Team => ({
    id,
    league,
    gid: "nhl:2026030417",
    start: 1796605200,
    state: "in",
    detail: false,
    home: false,
    us: { score: 10, rec: "62-10-10" },
    opp: { abbr: "CBJ", score: 10, bg: "FFFFFF" },
    per: "3OT",
    clock: "20:00",
    brk: false,
    pp: null,
    so: null,
    sog: { us: 99, opp: 99 },
    perSum: null,
    ppc: null,
    event: { id: "2026030417-1234", type: "GOAL", who: "ABCDEFGHIJKLMNOP" },
    fin: "",
    next: { gid: "nhl:2026030418", start: 1796778000, home: false, abbr: "CBJ", bg: "FFFFFF" },
    poll: 21600,
    src: "espn",
    stale: true,
    ...extra,
  });
  /** A break: the intermission summary (no power play or shootout is sent then); the Amerks also carry ppc. */
  const inBreak = (id: string, league: "nhl" | "ahl" = "nhl") =>
    live(
      id,
      {
        brk: true,
        perSum: { per: "2ND", goals: { us: 10, opp: 10 }, sog: { us: 99, opp: 99 } },
        ...(league === "ahl" ? { ppc: { us: 10, opp: 10, usGoals: 10, oppGoals: 10 } } : {}),
      },
      league,
    );
  const maxNfl: V2Team = {
    id: "nfl.buf",
    league: "nfl",
    gid: "espn:401872971",
    start: 1796605200,
    state: "in",
    us: { score: 100, to: 3, rec: "17-10-1" },
    opp: { abbr: "WSH", name: "BUCCANEERS", score: 100, to: 3, bg: "FFFFFF", fg: "000000" },
    home: false,
    q: "HALF",
    clock: "15:00",
    poss: "OPP",
    dd: "3RD & GOAL",
    spot: "WSH 50",
    redzone: false,
    brk: "to_opp",
    event: { id: "4018729714999-2pt", type: "TAKEAWAY", kind: "FUMBLE" },
    endTs: 1796614800,
    next: { gid: "espn:401872972", start: 1797210000, home: false, abbr: "WSH", bg: "FFFFFF", opp: "AT BUCCANEERS", tv: "PARAMOU" },
    poll: 21600,
    stale: true,
  };
  const size = (teams: V2Team[]) => JSON.stringify(composeV2(teams, 1796614800_000)).length;
  const ids = ["nhl.cbj", "nhl.vgk", "nhl.wsh", "nhl.wpg", "nhl.njd", "nhl.tbl"];

  it("six live teams with long names and every optional field that can be sent together fit in 4096 bytes", () => {
    const breaks = ids.map((id) => inBreak(id));
    const mixed = [maxNfl, inBreak("ahl.roc", "ahl"), ...ids.slice(0, 4).map((id) => inBreak(id))];
    const powerPlays = ids.map((id) => live(id, { pp: { side: "opp", clock: "10:00" }, so: { us: 10, opp: 10 } }));
    for (const teams of [breaks, mixed, powerPlays]) expect(size(teams)).toBeLessThanOrEqual(4096);
    // The firmware's parser tests read this reply (firmware/tools/gen_expected.py).
    expect(composeV2(mixed, 1796614800_000)).toEqual(sixTeams);
  });
});
