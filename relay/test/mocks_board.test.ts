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
    expect((await board("sabres=int")).sabres).toMatchObject({ state: "in", brk: true });
    expect((await board("sabres=final_w")).sabres).toMatchObject({ state: "post", us: { score: 6 } });
    expect((await board("sabres=final_so")).sabres).toMatchObject({ state: "post", fin: "SO" });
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
      expect(body.valid.roc).toEqual(["none"]);
    }
    expect((await get("/board?mock=1&bills=constructor")).status).toBe(400);
  });

  it("mock_disabled", async () => {
    const res = await get("/board?mock=1&bills=redzone", { ...env, ALLOW_MOCK: "false" });
    expect(res.status).toBe(404);
  });
});
