/** The hockey sources for any NHL team (design 5.2): team objects from the catalog, the two finals rules, shared fetches. */
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { keepUntil6Et, keepUntil6Hawaii } from "../src/final";
import { CATALOG, teamById } from "../src/gen/catalog";
import { ESPN_NHL, fetchNhlEspn, mapNhlEspn } from "../src/espn_nhl";
import { NHL, _resetNhlMemo, fetchNhl, mapNhl, type NhlTeam, type RequestCache } from "../src/nhl";
import { oppBg } from "../src/teams";
import type { Json } from "../src/types";

// Real captures of 2026-12-29 (fixtures/nhl-any/README.md).
import schedChi from "./fixtures/nhl-any/schedule-CHI.json";
import schedVgk from "./fixtures/nhl-any/schedule-VGK.json";
import schedLak from "./fixtures/nhl-any/schedule-LAK.json";
import schedUta from "./fixtures/nhl-any/schedule-UTA.json";
import standings from "./fixtures/nhl-any/standings.json";
import board1229 from "./fixtures/nhl-any/espn-scoreboard.json";
import board1228 from "./fixtures/nhl-any/espn-scoreboard-20261228.json";
import schedTbl from "./fixtures/nhl-any/schedule-TBL.json";
import schedNsh from "./fixtures/nhl-any/schedule-NSH.json";
import live628 from "./fixtures/nhl-any/landing-LIVE-628.json";
import liveCapture631 from "./fixtures/nhl-any/landing-LIVE-631.json";

const s = (iso: string): number => Math.floor(Date.parse(iso) / 1000);
const clone = <T>(x: T): T => structuredClone(x);

function team(id: string): NhlTeam {
  const t = teamById(id);
  if (t?.league !== "nhl") throw new Error(`not an NHL team: ${id}`);
  return t;
}
const CHI = team("nhl.chi");
const VGK = team("nhl.vgk");
const LAK = team("nhl.lak");
const UTA = team("nhl.uta");

// 2026020631: VGK at CHI, 2026-12-30T01:00Z (8 PM ET Dec 29).
const GAME = 2026020631;
const DURING = s("2026-12-30T01:40:00Z");

/** A hand-made landing for 631 (not a capture): 1st period goals VGK, CHI, CHI, VGK; then a CHI power play in the 2nd. */
function live631(): Json {
  const goal = (eventId: number, abbr: string, name: string) => ({ eventId, teamAbbrev: { default: abbr }, name: { default: name } });
  return {
    id: GAME,
    gameState: "LIVE",
    startTimeUTC: "2026-12-30T01:00:00Z",
    periodDescriptor: { number: 2, periodType: "REG", maxRegulationPeriods: 3 },
    clock: { timeRemaining: "08:42", inIntermission: false },
    awayTeam: { abbrev: "VGK", score: 2, sog: 14 },
    homeTeam: { abbrev: "CHI", score: 3, sog: 11 },
    situation: { situationCode: "1451", timeRemaining: "01:12" },
    summary: {
      scoring: [
        { periodDescriptor: { number: 1, periodType: "REG" }, goals: [goal(11, "VGK", "J. Eichel"), goal(22, "CHI", "C. Bedard")] },
        { periodDescriptor: { number: 2, periodType: "REG" }, goals: [goal(33, "CHI", "F. Nazar"), goal(44, "VGK", "M. Stone"), goal(55, "CHI", "T. Bertuzzi")] },
      ],
    },
  };
}

describe("finals rules", () => {
  const start = s("2026-12-30T01:00:00Z"); // ET date Dec 29 (EST)

  it("keepUntil6Et: today's rule, gone at 06:00 ET the next day", () => {
    expect(keepUntil6Et(start, s("2026-12-30T03:59:00Z"))).toBe(true); // 22:59 ET Dec 29
    expect(keepUntil6Et(start, s("2026-12-30T07:00:00Z"))).toBe(true); // 02:00 ET
    expect(keepUntil6Et(start, s("2026-12-30T10:59:59Z"))).toBe(true); // 05:59 ET
    expect(keepUntil6Et(start, s("2026-12-30T11:00:00Z"))).toBe(false); // 06:00 ET
  });

  it("keepUntil6Hawaii: still kept at 02:00, 07:00 and 10:59 ET, gone at 11:00 EST (16:00 UTC)", () => {
    for (const t of ["2026-12-30T07:00:00Z", "2026-12-30T12:00:00Z", "2026-12-30T15:59:59Z"]) expect(keepUntil6Hawaii(start, s(t))).toBe(true);
    expect(keepUntil6Hawaii(start, s("2026-12-30T16:00:00Z"))).toBe(false);
  });

  it("keepUntil6Hawaii: a game that starts later is never a final", () => {
    expect(keepUntil6Hawaii(start, s("2026-12-28T12:00:00Z"))).toBe(false);
  });

  it("keepUntil6Hawaii counts from the game's ET date, also in EDT and over a month end", () => {
    const oct = s("2026-10-31T23:00:00Z"); // 7 PM EDT Oct 31
    expect(keepUntil6Hawaii(oct, s("2026-11-01T15:59:00Z"))).toBe(true);
    expect(keepUntil6Hawaii(oct, s("2026-11-01T16:00:00Z"))).toBe(false);
  });
});

describe("mapNhl: two picked teams in one game", () => {
  const chi = () => mapNhl(CHI, clone(schedChi), live631(), standings, DURING, keepUntil6Hawaii);
  const vgk = () => mapNhl(VGK, clone(schedVgk), live631(), standings, DURING, keepUntil6Hawaii);

  it("same gid and start", () => {
    expect(chi()).toMatchObject({ gid: "nhl:2026020631", start: s("2026-12-30T01:00:00Z") });
    expect(vgk()).toMatchObject({ gid: "nhl:2026020631", start: s("2026-12-30T01:00:00Z") });
  });

  it("the two blocks mirror each other: home, scores, shots, power play, opponent", () => {
    const h = chi().block;
    const a = vgk().block;
    expect(h).toMatchObject({ state: "in", home: true, per: "2ND", clock: "8:42", us: { score: 3, rec: "14-21-2" }, opp: { abbr: "VGK", score: 2, bg: oppBg("nhl", "VGK") } });
    expect(a).toMatchObject({ state: "in", home: false, per: "2ND", clock: "8:42", us: { score: 2, rec: "20-9-11" }, opp: { abbr: "CHI", score: 3, bg: oppBg("nhl", "CHI") } });
    expect(h.sog).toEqual({ us: 11, opp: 14 });
    expect(a.sog).toEqual({ us: 14, opp: 11 });
    expect(h.pp).toEqual({ side: "us", clock: "1:12" }); // 1451: the home side (CHI) has 5 to VGK's 4
    expect(a.pp).toEqual({ side: "opp", clock: "1:12" });
  });

  it("goal events are the picked team's own goals only", () => {
    expect(chi().block.event).toEqual({ id: "2026020631-55", type: "GOAL", who: "BERTUZZI" });
    expect(vgk().block.event).toEqual({ id: "2026020631-44", type: "GOAL", who: "STONE" });
  });

  it("intermission summary is counted from each side", () => {
    const l = live631();
    l.clock.inIntermission = true;
    expect(mapNhl(CHI, clone(schedChi), l, standings, DURING, keepUntil6Hawaii).block.perSum).toEqual({ per: "2ND", goals: { us: 2, opp: 1 }, sog: null });
    expect(mapNhl(VGK, clone(schedVgk), l, standings, DURING, keepUntil6Hawaii).block.perSum).toEqual({ per: "2ND", goals: { us: 1, opp: 2 }, sog: null });
  });

  it("shootout goals are counted from each side", () => {
    const l = live631();
    l.periodDescriptor = { number: 5, periodType: "SO", maxRegulationPeriods: 3 };
    const ev = (result: string, abbr: string) => ({ result, teamAbbrev: { default: abbr } });
    l.summary.shootout = { events: [ev("goal", "CHI"), ev("save", "VGK"), ev("goal", "CHI"), ev("goal", "VGK")] };
    expect(mapNhl(CHI, clone(schedChi), l, standings, DURING, keepUntil6Hawaii).block.so).toEqual({ us: 2, opp: 1 });
    expect(mapNhl(VGK, clone(schedVgk), l, standings, DURING, keepUntil6Hawaii).block.so).toEqual({ us: 1, opp: 2 });
  });

  it("a win is the winner's WIN event only, with the same game id", () => {
    const l = live631();
    l.gameState = "FINAL";
    delete l.situation;
    const now = s("2026-12-30T03:45:00Z"); // 5 min after the end fallback
    const h = mapNhl(CHI, clone(schedChi), l, standings, now, keepUntil6Hawaii);
    const a = mapNhl(VGK, clone(schedVgk), l, standings, now, keepUntil6Hawaii);
    expect(h.block.event).toEqual({ id: "2026020631-final", type: "WIN", who: "" });
    expect(a.block.event).toBeNull();
    expect(h.gid).toBe(a.gid);
  });
});

describe("mapNhl: a real game in progress (NSH at TBL, 1st period, TBL 1-0)", () => {
  const now = s("2026-12-30T00:13:36Z");
  const tbl = () => mapNhl(team("nhl.tbl"), clone(schedTbl), live628, standings, now, keepUntil6Hawaii);
  const nsh = () => mapNhl(team("nhl.nsh"), clone(schedNsh), live628, standings, now, keepUntil6Hawaii);

  it("home and away sides of a team that is not Buffalo", () => {
    expect(tbl()).toMatchObject({
      gid: "nhl:2026020628",
      block: { state: "in", home: true, per: "1ST", clock: "18:06", us: { score: 1, rec: "20-14-5" }, opp: { abbr: "NSH", score: 0 }, sog: { us: 2, opp: 1 } },
    });
    expect(nsh()).toMatchObject({
      gid: "nhl:2026020628",
      block: { state: "in", home: false, us: { score: 0, rec: "20-10-9" }, opp: { abbr: "TBL", score: 1 }, sog: { us: 1, opp: 2 } },
    });
  });

  it("the goal is an event for the scoring team only", () => {
    expect(tbl().block.event).toEqual({ id: "2026020628-75", type: "GOAL", who: "MERCURI" });
    expect(nsh().block.event).toBeNull();
  });
});

describe("mapNhl: the real VGK at CHI game in progress (1st period, CHI 1-0)", () => {
  const now = s("2026-12-30T01:20:56Z");

  it("both picked teams, mirrored, the goal for CHI only", () => {
    const h = mapNhl(CHI, clone(schedChi), liveCapture631, standings, now, keepUntil6Hawaii);
    const a = mapNhl(VGK, clone(schedVgk), liveCapture631, standings, now, keepUntil6Hawaii);
    expect(h).toMatchObject({ gid: "nhl:2026020631", block: { state: "in", home: true, us: { score: 1 }, opp: { abbr: "VGK", score: 0 }, per: "1ST", clock: "11:21", sog: { us: 3, opp: 1 } } });
    expect(a).toMatchObject({ gid: "nhl:2026020631", block: { state: "in", home: false, us: { score: 0 }, opp: { abbr: "CHI", score: 1 }, sog: { us: 1, opp: 3 } } });
    expect(h.block.event).toEqual({ id: "2026020631-304", type: "GOAL", who: "DONATO" });
    expect(a.block.event).toBeNull();
  });
});

describe("mapNhl: finals, next game and ids", () => {
  const final = (): Json => {
    const sc = clone(schedChi) as Json;
    const g = sc.games.find((x: Json) => x.id === GAME);
    g.gameState = "OFF";
    g.homeTeam.score = 4;
    g.awayTeam.score = 2;
    return sc;
  };

  it("the Hawaii rule keeps the final, with next, until 16:00 UTC; the ET rule drops it at 06:00 ET", () => {
    for (const t of ["2026-12-30T07:00:00Z", "2026-12-30T12:00:00Z", "2026-12-30T15:59:00Z"]) {
      const g = mapNhl(CHI, final(), null, standings, s(t), keepUntil6Hawaii);
      expect(g).toMatchObject({ gid: "nhl:2026020631", nextGid: "nhl:2026020651", block: { state: "post", us: { score: 4 }, opp: { abbr: "VGK", score: 2 } } });
      expect(g.block.next).toMatchObject({ abbr: "BOS", home: true, start: s("2027-01-01T20:00:00Z") });
    }
    const gone = mapNhl(CHI, final(), null, standings, s("2026-12-30T16:00:00Z"), keepUntil6Hawaii);
    expect(gone).toMatchObject({ gid: "nhl:2026020651", nextGid: "nhl:2026020651", start: s("2027-01-01T20:00:00Z"), block: { state: "pre" } });
    const et = mapNhl(CHI, final(), null, standings, s("2026-12-30T11:00:00Z"), keepUntil6Et);
    expect(et.block.state).toBe("pre");
  });

  it("no games: gid and nextGid empty, start 0", () => {
    const g = mapNhl(CHI, { games: [] }, null, standings, DURING, keepUntil6Hawaii);
    expect(g).toMatchObject({ gid: "", start: 0, nextGid: "", block: { state: "none", next: null } });
  });

  it("a non-Buffalo away team after a win on the road (LAK at VAN)", () => {
    const g = mapNhl(LAK, clone(schedLak), null, standings, s("2026-12-29T06:00:00Z"), keepUntil6Hawaii);
    expect(g).toMatchObject({
      gid: "nhl:2026020625",
      nextGid: "nhl:2026020641",
      block: { state: "post", home: false, us: { score: 3, rec: "17-17-3" }, opp: { abbr: "VAN", score: 2, bg: oppBg("nhl", "VAN") } },
    });
    expect(g.block.next).toMatchObject({ abbr: "TOR", home: true });
  });

  it("a home team before its game (NJD at UTA)", () => {
    const g = mapNhl(UTA, clone(schedUta), null, standings, DURING, keepUntil6Hawaii);
    expect(g).toMatchObject({
      gid: "nhl:2026020634",
      nextGid: "nhl:2026020634",
      block: { state: "pre", home: true, us: { score: 0, rec: "20-15-5" }, opp: { abbr: "NJD", bg: oppBg("nhl", "NJD") } },
    });
  });
});

describe("mapNhlEspn: any team", () => {
  const events: Json[] = [...(board1229 as Json).events, ...(board1228 as Json).events];
  const differing = CATALOG.filter((t): t is Extract<typeof t, { league: "nhl" }> => t.league === "nhl" && t.nhl !== t.espn);

  it("the catalog has teams whose codes differ", () => {
    expect(differing.map((t) => t.nhl).sort()).toEqual(["LAK", "NJD", "SJS", "TBL", "UTA"]);
  });

  it.each(["nhl.lak", "nhl.njd", "nhl.sjs", "nhl.tbl", "nhl.uta"])("%s is found on the scoreboard", (id) => {
    const t = team(id);
    // The one scoreboard of the two that has this team.
    const sb = [board1229, board1228]
      .map((b) => mapNhlEspn(t, b, s("2026-12-30T00:05:00Z"), () => true))
      .find((g) => g.block.state !== "none");
    expect(sb).toBeDefined();
    expect(sb!.gid).toMatch(/^espn:\d+$/);
    expect(sb!.block.src).toBe("espn");
    expect(sb!.block.opp.abbr).not.toBe(t.nhl);
  });

  it("the raw ESPN codes in these captures are the short forms (TB, NJ, SJ, LA)", () => {
    const raw = events.flatMap((e) => e.competitions[0].competitors.map((c: Json) => c.team.abbreviation));
    expect(raw).toEqual(expect.arrayContaining(["TB", "NJ", "SJ", "LA"]));
  });

  it("opponents are reported in NHL codes, with their colour", () => {
    const g = mapNhlEspn(UTA, board1229, DURING, keepUntil6Hawaii);
    expect(g).toMatchObject({ gid: "espn:401893027", nextGid: "espn:401893027", block: { home: true, us: { rec: "20-15-5" }, opp: { abbr: "NJD", bg: oppBg("nhl", "NJD") } } });
  });

  it("LAK's final on the road from the scoreboard", () => {
    const g = mapNhlEspn(LAK, board1228, s("2026-12-29T06:00:00Z"), keepUntil6Hawaii);
    expect(g).toMatchObject({ gid: "espn:401893018", block: { state: "post", home: false, us: { score: 3, rec: "17-17-3" }, opp: { abbr: "VAN", score: 2 } } });
    expect(g.start).toBe(s("2026-12-29T02:30:00Z"));
  });

  it("ESPN's long code for Utah (UTAH) is UTA too", () => {
    const sb = clone(board1229) as Json;
    for (const e of sb.events) for (const c of e.competitions[0].competitors) if (c.team.abbreviation === "UTA") c.team.abbreviation = "UTAH";
    expect(mapNhlEspn(UTA, sb, DURING, keepUntil6Hawaii).gid).toBe("espn:401893027");
  });

  it("two picked teams in one game: same gid, mirrored, goal ids from each side's own score", () => {
    const sb = clone(board1229) as Json;
    const e = sb.events.find((x: Json) => x.id === "401893024");
    const c = e.competitions[0];
    c.status = { period: 2, displayClock: "8:42", type: { name: "STATUS_IN_PROGRESS", state: "in" } };
    for (const x of c.competitors) x.score = x.team.abbreviation === "CHI" ? "3" : "2";
    const h = mapNhlEspn(CHI, sb, DURING, keepUntil6Hawaii);
    const a = mapNhlEspn(VGK, sb, DURING, keepUntil6Hawaii);
    expect(h.gid).toBe("espn:401893024");
    expect(a.gid).toBe(h.gid);
    expect(h.block).toMatchObject({ home: true, us: { score: 3 }, opp: { abbr: "VGK", score: 2 }, event: { id: "401893024-g3", type: "GOAL" } });
    expect(a.block).toMatchObject({ home: false, us: { score: 2 }, opp: { abbr: "CHI", score: 3 }, event: { id: "401893024-g2", type: "GOAL" } });
  });

  it("no game for the team: gid empty, start 0", () => {
    expect(mapNhlEspn(CHI, board1228, DURING, keepUntil6Hawaii)).toMatchObject({ gid: "", start: 0, nextGid: "", block: { state: "none" } });
  });
});

describe("fetching for several teams in one request", () => {
  let calls: string[];
  const bodies: Record<string, unknown> = {
    [NHL.scheduleOf("CHI")]: schedChi,
    [NHL.scheduleOf("VGK")]: schedVgk,
    [NHL.standings]: standings,
    [NHL.landing(GAME)]: live631(),
    [ESPN_NHL.scoreboard]: board1229,
  };

  beforeEach(() => {
    calls = [];
    _resetNhlMemo();
    vi.stubGlobal("fetch", async (input: string) => {
      calls.push(input);
      return Object.hasOwn(bodies, input) ? Response.json(bodies[input]) : new Response("not found", { status: 404 });
    });
  });
  afterEach(() => vi.unstubAllGlobals());

  const count = (url: string) => calls.filter((u) => u === url).length;

  it("two teams in one game: one landing, one standings, one schedule each", async () => {
    const req: RequestCache = new Map();
    const [h, a] = await Promise.all([fetchNhl(CHI, DURING, keepUntil6Hawaii, req), fetchNhl(VGK, DURING, keepUntil6Hawaii, req)]);
    expect(count(NHL.landing(GAME))).toBe(1);
    expect(count(NHL.standings)).toBe(1);
    expect(count(NHL.scheduleOf("CHI"))).toBe(1);
    expect(count(NHL.scheduleOf("VGK"))).toBe(1);
    expect(calls).toHaveLength(4);
    expect(h.gid).toBe(a.gid);
    expect([h.block.us.score, h.block.opp.score]).toEqual([a.block.opp.score, a.block.us.score]);
  });

  it("each team keeps its own schedule copy between builds", async () => {
    await fetchNhl(CHI, DURING, keepUntil6Hawaii);
    const vgk = await fetchNhl(VGK, DURING + 1, keepUntil6Hawaii);
    expect(vgk.block.opp.abbr).toBe("CHI");
    const chi = await fetchNhl(CHI, DURING + 2, keepUntil6Hawaii);
    expect(chi.block.opp.abbr).toBe("VGK");
    expect(count(NHL.scheduleOf("CHI"))).toBe(1);
    expect(count(NHL.scheduleOf("VGK"))).toBe(1);
  });

  it("the ESPN fallback reads one scoreboard for both", async () => {
    const req: RequestCache = new Map();
    await Promise.all([fetchNhlEspn(CHI, DURING, keepUntil6Hawaii, req), fetchNhlEspn(VGK, DURING, keepUntil6Hawaii, req)]);
    expect(count(ESPN_NHL.scoreboard)).toBe(1);
  });

  it("the ESPN fallback refuses a scoreboard without the team", async () => {
    await expect(fetchNhlEspn(team("nhl.bos"), DURING, keepUntil6Hawaii)).rejects.toThrow(/no BOS game/);
  });
});
