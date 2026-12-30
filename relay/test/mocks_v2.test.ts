/** GET /v2/board?mock=1&teams=<ids>&cases=<cases> (SPEC §7.7): the /board mock cases as /v2 blocks. */
import { env } from "cloudflare:test";
import { describe, expect, it } from "vitest";
import type { BoardResponse } from "../src/board";
import worker from "../src/index";
import type { V2Board, V2Team } from "../src/v2";
import evening from "./fixtures/v2/mixed-evening.json";

const get = (path: string, e: Cloudflare.Env = env) =>
  worker.fetch(new Request(`https://relay.test${path}`), e, { waitUntil() {}, passThroughOnException() {} } as unknown as ExecutionContext);
const mock = async (teams: string, cases: string): Promise<V2Board> => {
  const res = await get(`/v2/board?mock=1&teams=${teams}&cases=${cases}`);
  expect(res.status, `${teams} ${cases}`).toBe(200);
  return (await res.json()) as V2Board;
};
type Valid = { valid: Record<"nfl" | "nhl" | "ahl", string[]> };
const names = async () => ((await (await get("/v2/board?mock=1&teams=nfl.buf&cases=list")).json()) as Valid).valid;

describe("/v2/board mocks", () => {
  it("one case per team, in the order asked, never cached", async () => {
    const res = await get("/v2/board?mock=1&teams=nhl.chi,nfl.buf,ahl.roc&cases=live,bills-td,live_away");
    expect(res.headers.get("cache-control")).toBe("no-store");
    const b = (await res.json()) as V2Board;
    expect(b.v).toBe(2);
    expect(b.teams.map((t) => [t.id, t.league, t.state])).toEqual([
      ["nhl.chi", "nhl", "in"],
      ["nfl.buf", "nfl", "in"],
      ["ahl.roc", "ahl", "in"],
    ]);
  });

  it("carries the content of the /board mock, in the /v2 shape", async () => {
    const v1 = (await (await get("/board?mock=1&bills=bills-td&sabres=live&roc=live_away")).json()) as BoardResponse;
    const b = await mock("nfl.buf,nhl.buf,ahl.roc", "bills-td,live,live_away");
    const [bills, sabres, roc] = b.teams;
    expect(b.ts).toBe(v1.ts);
    expect(bills).toMatchObject({ us: v1.bills.buf, opp: v1.bills.opp, event: v1.bills.event, q: v1.bills.q });
    expect(bills.gid).toMatch(/^espn:\d+$/);
    expect(sabres).toMatchObject({ gid: "nhl:2026020481", us: v1.sabres.us, opp: v1.sabres.opp, event: v1.sabres.event });
    expect(roc).toMatchObject({ gid: "ht:1029424", us: v1.roc.us, event: v1.roc.event });
    for (const t of b.teams) {
      expect(t.start).toBeGreaterThan(0);
      if (t.next) expect(t.next).not.toHaveProperty("day");
    }
  });

  it("every listed case works, for every league", async () => {
    const valid = await names();
    for (const [id, cases] of [["nfl.buf", valid.nfl], ["nhl.buf", valid.nhl], ["nhl.vgk", valid.nhl], ["nhl.sea", valid.nhl], ["ahl.roc", valid.ahl]] as const) {
      expect(cases.length).toBeGreaterThan(5);
      for (const c of cases) expect((await mock(id, c)).teams, `${id} ${c}`).toHaveLength(1);
    }
  });

  it("the two sides of one game: same gid, mirrored", async () => {
    const [buf, sea] = (await mock("nhl.buf,nhl.sea", "live,live")).teams as Extract<V2Team, { league: "nhl" | "ahl" }>[];
    expect(sea.gid).toBe(buf.gid);
    expect(sea.start).toBe(buf.start);
    expect([buf.us.score, buf.opp.score]).toEqual([1, 3]);
    expect([sea.us.score, sea.opp.score]).toEqual([3, 1]);
    expect([buf.opp.abbr, sea.opp.abbr]).toEqual(["SEA", "BUF"]);
    expect(sea.home).toBe(!buf.home);
  });

  it("any other NHL team plays a game of its own", async () => {
    const b = await mock("nhl.buf,nhl.chi,nhl.uta", "live,live,int");
    expect(new Set(b.teams.map((t) => t.gid)).size).toBe(3);
    for (const t of b.teams) expect(t.gid.length).toBeLessThan(24); // the board's buffer
  });

  it("the reply the firmware's parser tests read (firmware/tools/gen_expected.py)", async () => {
    const b = await mock("nhl.chi,nfl.buf,nhl.buf,ahl.roc,nhl.sea,nhl.uta", "final_w,bills-td,live,live_away,live,pre");
    expect(b).toEqual(evening);
  });

  it("a team without a case is none; no teams is an empty list", async () => {
    const b = await mock("nhl.buf,nfl.buf", "pre");
    expect(b.teams.map((t) => t.state)).toEqual(["pre", "none"]);
    expect(await mock("", "")).toMatchObject({ v: 2, teams: [] });
  });

  it("without a Bills case the clock is the first case's own", async () => {
    expect((await mock("nhl.buf,ahl.roc", "none,final_so")).ts).toBe(Date.parse("2026-11-29T22:00:00-05:00") / 1000);
    expect((await mock("nhl.buf", "none")).ts).toBe(Date.parse("2026-12-05T03:15:00Z") / 1000);
  });

  it("unknown case, team or list: 400 with the names", async () => {
    for (const q of ["teams=nfl.buf&cases=nope", "teams=nhl.chi&cases=bills-td", "teams=ahl.roc&cases=live", "teams=nhl.xyz&cases=live",
      "teams=nhl.buf&cases=constructor", "teams=nhl.buf,nhl.buf&cases=live,live", "teams=nhl.buf&cases=live,live",
      "teams=nhl.ana,nhl.bos,nhl.buf,nhl.cgy,nhl.car,nhl.chi,nhl.col&cases="]) {
      const res = await get(`/v2/board?mock=1&${q}`);
      expect(res.status, q).toBe(400);
      const { valid } = (await res.json()) as Valid;
      expect(valid.nfl).toContain("redzone");
      expect(valid.nhl).toContain("final_so");
      expect(valid.ahl).toContain("live_away");
    }
  });

  it("off unless ALLOW_MOCK is true", async () => {
    for (const ALLOW_MOCK of ["false", ""]) {
      expect((await get("/v2/board?mock=1&teams=nhl.buf&cases=live", { ...env, ALLOW_MOCK } as Cloudflare.Env)).status).toBe(404);
    }
  });
});
