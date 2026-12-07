import { describe, expect, it } from "vitest";
import { env } from "cloudflare:test";
import worker from "../src/index";
import type { BoardResponse } from "../src/board";

const get = (path: string, e: Cloudflare.Env = env) =>
  worker.fetch(new Request(`https://relay.test${path}`), e, { waitUntil() {}, passThroughOnException() {} } as unknown as ExecutionContext);
const board = async (q: string) => (await (await get(`/board?mock=1&${q}`)).json()) as BoardResponse;

describe("composable /board mocks", () => {
  it("mock_composes_cases", async () => {
    const res = await get("/board?mock=1&bills=live-bills-ball&sabres=live");
    expect(res.status).toBe(200);
    expect(res.headers.get("cache-control")).toBe("no-store");
    const b = (await res.json()) as BoardResponse;
    expect(b.bills.state).toBe("in");
    expect(b.sabres.state).toBe("in");
    expect(b.sabres.brk).toBe(false);
    expect(b.roc.state).toBe("none");
  });

  it("sabres cases map to the expected states", async () => {
    expect((await board("sabres=none")).sabres.state).toBe("none");
    expect((await board("sabres=pre")).sabres.state).toBe("pre");
    // live and int are real captures of BUF @ SEA (2026-12-06): 3rd period after BUF's first goal; the 2nd intermission.
    expect((await board("sabres=live")).sabres).toMatchObject({ state: "in", per: "3RD", clock: "17:45", us: { score: 1 }, opp: { abbr: "SEA", score: 3 }, event: { id: "2026020481-823", who: "QUINN" } });
    expect((await board("sabres=int")).sabres).toMatchObject({ state: "in", brk: true, per: "2ND", clock: "16:19", pp: null, perSum: { per: "2ND", goals: { us: 0, opp: 1 } } });
    expect((await board("sabres=final_w")).sabres).toMatchObject({ state: "post", us: { score: 6 } });
    expect((await board("sabres=final_so")).sabres).toMatchObject({ state: "post", fin: "SO" });
  });

  it("roc cases map to the expected states", async () => {
    const roc = async (c: string) => {
      const res = await get(`/board?mock=1&roc=${c}`);
      expect(res.status, c).toBe(200);
      return ((await res.json()) as BoardResponse).roc;
    };
    expect((await roc("none")).state).toBe("none");
    expect(await roc("pre_away")).toMatchObject({ state: "pre", src: "ht", detail: true, home: false, opp: { abbr: "HFD" } });
    expect(await roc("live_away")).toMatchObject({ state: "in", src: "ht", detail: true, per: "2ND", clock: "8:05", brk: false });
    expect(await roc("int_away")).toMatchObject({ state: "in", src: "ht", brk: true, clock: "" });
    expect(await roc("final_w")).toMatchObject({ state: "post", src: "ht", detail: true, fin: "", event: { id: "1029424-final", type: "WIN" } });
    expect(await roc("final_so")).toMatchObject({ state: "post", src: "ht", fin: "SO", so: { us: 2, opp: 1 } });
    expect(await roc("final_home")).toMatchObject({ state: "post", src: "ht", detail: false, home: true, event: null });
    expect(await roc("live_home")).toMatchObject({ state: "in", src: "ht", detail: false, home: true, us: { score: 2 }, opp: { score: 1 } });
    expect(await roc("web_next")).toMatchObject({ state: "pre", src: "web", detail: false, home: true, opp: { abbr: "BEL" } });
  });

  it("defaults to none for omitted teams", async () => {
    const b = await board("");
    expect([b.bills.state, b.sabres.state, b.roc.state]).toEqual(["none", "none", "none"]);
  });

  it("unknown case -> 400 listing valid names", async () => {
    for (const q of ["bills=nope", "sabres=nope", "roc=nope"]) {
      const res = await get(`/board?mock=1&${q}`);
      expect(res.status, q).toBe(400);
      const body = (await res.json()) as { valid: Record<string, string[]> };
      expect(body.valid.sabres).toContain("final_so");
      expect(body.valid.bills).toContain("redzone");
      expect(body.valid.roc).toContain("live_away");
    }
    expect((await get("/board?mock=1&bills=constructor")).status).toBe(400);
  });

  it("mock_disabled", async () => {
    const res = await get("/board?mock=1&bills=redzone", { ...env, ALLOW_MOCK: "false" });
    expect(res.status).toBe(404);
  });
});
