import { createExecutionContext, waitOnExecutionContext } from "cloudflare:test";
import { env } from "cloudflare:workers";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import worker from "../src/index";
import { freshKey, lastGoodKey, _resetBlockMemory, _expireBlockFresh } from "../src/blocks";
import { emptyHockey, type BoardResponse } from "../src/board";
import { ESPN_URLS, _resetEspnMemo } from "../src/espn";
import { MOCK_NAMES } from "../src/mocks";
import { ESPN_NHL } from "../src/espn_nhl";
import { NHL, _resetNhlMemo } from "../src/nhl";
import { _resetHtCache } from "../src/ht";
import { AMERKS_URL, _resetWebCache } from "../src/web_roc";
import { caseByName, expectValidContract } from "./helpers";
import type { BillsResponse } from "../src/types";

import espnSchedule from "./fixtures/espn-schedule-buf-raw.json";
import nhlSchedule from "./fixtures/nhl/club-schedule-season-BUF.json";
import nhlLanding462 from "./fixtures/nhl/landing-2026020462.json";
import nhlStandings from "./fixtures/nhl/standings-now.json";
import espnNhlScoreboard from "./fixtures/nhl-espn/scoreboard.json";
import amerksExcerpt from "./fixtures/ahl/amerks-games-excerpt.html?raw";
import htSchedule from "./fixtures/ahl/schedule-323.json";
import htStandings from "./fixtures/ahl/standings.json";
import htClock477 from "./fixtures/ahl/game-1029477-gc-clock.json";

const HT_HOST = "https://lscluster.hockeytech.com/";

type Mode = "ok" | "500" | "badjson" | "hang" | "stuck"; // hang: rejects on abort; stuck: never settles, ignores abort
interface Upstream {
  scoreboard: unknown;
  team: unknown;
  summary?: unknown;
  schedule?: unknown;
  nhl: Record<string, unknown>; // NHL url -> body; missing -> 404
  nhlMode?: Mode; // overrides mode for NHL urls
  nhlRaw?: Record<string, string>; // NHL url -> raw 200 text body (garbage responses)
  espnNhl?: unknown; // ESPN NHL scoreboard body; missing -> 404
  espnNhlMode?: Mode; // overrides mode for the ESPN NHL scoreboard
  espnNhlRaw?: string; // raw 200 text body for the ESPN NHL scoreboard
  espnNhlDelayMs?: number; // ESPN NHL scoreboard answers after this delay
  ht?: string | ((u: URL) => string | null); // HockeyTech: raw 200 text for every call, or per call (null -> 404); missing -> 404
  htMode?: Mode; // overrides mode for HockeyTech urls
  delayMs?: (url: string) => number; // answer after this many ms (Infinity: only an abort ends it); 0 = now
  amerks?: string; // raw 200 text for amerks.com/games; missing -> 404
  mode: Mode;
  calls: string[];
}

let up: Upstream;

/** R7: a block served stale carries poll <= 300 (SPEC §7.4). */
const staleOf = <T extends { poll: number }>(good: T): T => ({ ...good, poll: Math.min(good.poll, 300), stale: true });

function installFetchStub() {
  vi.stubGlobal(
    "fetch",
    vi.fn((input: RequestInfo | URL, init?: RequestInit) => {
      const url = typeof input === "string" ? input : input instanceof URL ? input.href : input.url;
      up.calls.push(url);
      const isNhl = Object.hasOwn(up.nhl, url) || Object.hasOwn(up.nhlRaw ?? {}, url);
      const isEspnNhl = url === ESPN_NHL.scoreboard;
      const isHt = url.startsWith(HT_HOST);
      const mode = (isNhl && up.nhlMode) || (isEspnNhl && up.espnNhlMode) || (isHt && up.htMode) || up.mode;
      if (mode === "hang") {
        return new Promise<Response>((_, reject) => {
          init?.signal?.addEventListener("abort", () => reject(new DOMException("aborted", "AbortError")));
        });
      }
      if (mode === "stuck") return new Promise<Response>(() => undefined);
      const delay = up.delayMs?.(url) ?? 0;
      if (delay > 0) {
        const inner = up.delayMs;
        return new Promise<Response>((resolve, reject) => {
          const t = Number.isFinite(delay)
            ? setTimeout(() => {
                up.delayMs = (u) => (u === url ? 0 : (inner?.(u) ?? 0));
                resolve((fetch as (i: string, n?: RequestInit) => Promise<Response>)(url, init));
                up.delayMs = inner;
              }, delay)
            : undefined;
          init?.signal?.addEventListener("abort", () => {
            clearTimeout(t);
            reject(new DOMException("aborted", "AbortError"));
          });
        });
      }
      if (isEspnNhl && up.espnNhlDelayMs) {
        const ms = up.espnNhlDelayMs;
        up.espnNhlDelayMs = undefined;
        return new Promise<Response>((r) => setTimeout(r, ms)).then(() => (fetch as (i: string, n?: RequestInit) => Promise<Response>)(url, init));
      }
      if (url.startsWith(HT_HOST) || url === AMERKS_URL) {
        const raw = url === AMERKS_URL ? up.amerks : typeof up.ht === "function" ? (up.ht(new URL(url)) ?? undefined) : up.ht;
        if (raw === undefined) return Promise.resolve(new Response("not found", { status: 404 }));
        if (mode === "500") return Promise.resolve(new Response("boom", { status: 500 }));
        return Promise.resolve(new Response(raw, { status: 200 }));
      }
      if (isNhl && up.nhlRaw && Object.hasOwn(up.nhlRaw, url)) return Promise.resolve(new Response(up.nhlRaw[url], { status: 200 }));
      if (isEspnNhl && up.espnNhlRaw !== undefined) return Promise.resolve(new Response(up.espnNhlRaw, { status: 200 }));
      let body: unknown;
      if (url === ESPN_URLS.scoreboard) body = up.scoreboard;
      else if (url === ESPN_URLS.team) body = up.team;
      else if (url === ESPN_URLS.schedule) body = up.schedule;
      else if (url.startsWith(`${ESPN_URLS.scoreboard.replace("/scoreboard", "")}/summary`)) body = up.summary;
      else if (url === ESPN_NHL.scoreboard) {
        body = up.espnNhl;
        if (up.espnNhlMode === "500") return Promise.resolve(new Response("boom", { status: 500 }));
      } else if (Object.hasOwn(up.nhl, url)) {
        body = up.nhl[url];
        if (up.nhlMode === "500") return Promise.resolve(new Response("boom", { status: 500 }));
      }
      if (body === undefined) return Promise.resolve(new Response("not found", { status: 404 }));
      if (mode === "500") return Promise.resolve(new Response("boom", { status: 500 }));
      if (mode === "badjson") return Promise.resolve(new Response("<html>not json", { status: 200 }));
      return Promise.resolve(Response.json(body));
    }),
  );
}

const scoreboardCalls = () => up.calls.filter((u) => u === ESPN_URLS.scoreboard).length;

async function get(path: string, e: Cloudflare.Env = env): Promise<Response> {
  const ctx = createExecutionContext();
  const res = await worker.fetch(new Request(`https://relay.test${path}`), e, ctx);
  await waitOnExecutionContext(ctx); // let cache puts finish
  return res;
}

beforeEach(async () => {
  const pre = caseByName("pregame-week");
  up = { scoreboard: pre.scoreboard, team: pre.team, schedule: espnSchedule, nhl: {}, mode: "ok", calls: [] };
  installFetchStub();
  _resetBlockMemory();
  _resetHtCache();
  _resetWebCache();
  _resetEspnMemo();
  _resetNhlMemo();
  for (const k of ["bills", "sabres", "roc"] as const) {
    await caches.default.delete(freshKey(k));
    await caches.default.delete(lastGoodKey(k));
  }
});

afterEach(() => {
  vi.unstubAllGlobals();
  vi.useRealTimers();
});

describe("entry module", () => {
  it("exports only the default handler (workerd treats named exports as entrypoints)", async () => {
    const mod = await import("../src/index");
    expect(Object.keys(mod)).toEqual(["default"]);
  });
});

describe("GET /board", () => {
  it("happy path: builds from mocked ESPN", async () => {
    const res = await get("/board");
    expect(res.status).toBe(200);
    expect(res.headers.get("content-type")).toBe("application/json");
    expect(res.headers.get("cache-control")).toBe("max-age=5");
    const body = ((await res.json()) as BoardResponse).bills;
    expectValidContract(body);
    expect(body).toMatchObject({ v: 1, state: "pre", opp: { abbr: "NE", bg: "C60C30" }, next: { opp: "AT PATRIOTS", kickoff: 1796592300 } });
    expect(body.stale).toBeUndefined();
    expect(Math.abs(body.ts - Date.now() / 1000)).toBeLessThan(10);
    expect(scoreboardCalls()).toBe(1);
    expect(up.calls).not.toContain(ESPN_URLS.schedule); // team capture had nextEvent
  });

  it("second request within 5 s is served from cache (ESPN called once)", async () => {
    const first = await (await get("/board")).text();
    const second = await (await get("/board")).text();
    expect(second).toBe(first);
    expect(scoreboardCalls()).toBe(1);
  });

  it("ESPN 500 after a good response -> 200 stale:true with the previous data", async () => {
    const good = ((await (await get("/board")).json()) as BoardResponse).bills;
    await caches.default.delete(freshKey("bills")); // simulate the 5 s freshness window elapsing
    _expireBlockFresh();
    up.mode = "500";
    const res = await get("/board");
    expect(res.status).toBe(200);
    const body = ((await res.json()) as BoardResponse).bills;
    expect(body.stale).toBe(true);
    expect(body).toEqual(staleOf(good));
  });

  it("workers.dev (Cache API no-op): memory layer serves fresh hits and stale fallback", async () => {
    const good = ((await (await get("/board")).json()) as BoardResponse).bills;
    await caches.default.delete(freshKey("bills"));
    await caches.default.delete(lastGoodKey("bills"));
    const hit = await get("/board");
    expect(scoreboardCalls()).toBe(1);
    _expireBlockFresh();
    up.mode = "500";
    const body = ((await (await get("/board")).json()) as BoardResponse).bills;
    expect(body).toEqual(staleOf(good));
  });

  it("Cache API layer serves a fresh hit when the isolate memory is empty", async () => {
    await get("/board");
    _resetBlockMemory();
    const res = await get("/board");
    expect(scoreboardCalls()).toBe(1);
  });

  it("ESPN 500 with an empty cache -> 200 minimal valid body, stale:true", async () => {
    up.mode = "500";
    const res = await get("/board");
    expect(res.status).toBe(200);
    const body = ((await res.json()) as BoardResponse).bills;
    expectValidContract(body);
    expect(body).toMatchObject({ v: 1, state: "none", stale: true, poll: 60, event: null, next: null });
  });

  it("malformed JSON from ESPN -> stale", async () => {
    await get("/board");
    await caches.default.delete(freshKey("bills"));
    _expireBlockFresh();
    up.mode = "badjson";
    const res = await get("/board");
    expect(res.status).toBe(200);
    expect((((await res.json()) as BoardResponse).bills).stale).toBe(true);
  });

  it("malformed JSON with an empty cache -> minimal stale body", async () => {
    up.mode = "badjson";
    const body = ((await (await get("/board")).json()) as BoardResponse).bills;
    expect(body).toMatchObject({ state: "none", stale: true, poll: 60 });
  });

  it("scoreboard with unexpected shape counts as a failure", async () => {
    up.scoreboard = { nope: true };
    const body = ((await (await get("/board")).json()) as BoardResponse).bills;
    expect(body.stale).toBe(true);
  });

  it("ESPN timeout (5 s) -> stale", async () => {
    vi.useFakeTimers({ toFake: ["setTimeout", "clearTimeout"] });
    up.mode = "hang";
    const ctx = createExecutionContext();
    const pending = worker.fetch(new Request("https://relay.test/board"), env, ctx);
    await vi.advanceTimersByTimeAsync(5000);
    const res = await pending;
    await waitOnExecutionContext(ctx);
    expect(res.status).toBe(200);
    expect((((await res.json()) as BoardResponse).bills).stale).toBe(true);
  });

  it("live game: fetches the summary; schedule only when the next game is unknown", async () => {
    const c = caseByName("bills-td");
    up.scoreboard = c.scoreboard;
    up.team = c.team;
    up.summary = c.summary;
    const body = ((await (await get("/board")).json()) as BoardResponse).bills;
    expect(body.state).toBe("in");
    expect(up.calls.some((u) => u.includes("/summary?event=401873105"))).toBe(true);
    expect(up.calls).not.toContain(ESPN_URLS.schedule);
  });

  it("bye week with a failing team endpoint: next comes from the schedule fallback", async () => {
    const c = caseByName("bye-week");
    up.scoreboard = c.scoreboard;
    up.team = undefined; // team 404
    const body = ((await (await get("/board")).json()) as BoardResponse).bills;
    expect(body.state).toBe("none");
    expect(up.calls).toContain(ESPN_URLS.schedule);
    expect(body.next).toMatchObject({ opp: expect.stringMatching(/^(AT|VS) /), tv: expect.any(String) });
  });

  describe("isolate memory for the ESPN team (600 s) and schedule (3600 s)", () => {
    const T0 = Date.parse("2026-12-06T15:00:00Z");
    const count = (url: string) => up.calls.filter((u) => u === url).length;
    /** A new bills build at `atMs` (the block's fresh copies gone). */
    async function rebuild(atMs: number): Promise<BillsResponse> {
      vi.setSystemTime(atMs);
      _expireBlockFresh();
      await caches.default.delete(freshKey("bills"));
      return ((await (await get("/board")).json()) as BoardResponse).bills;
    }
    beforeEach(() => {
      vi.useFakeTimers({ toFake: ["Date"] });
      vi.setSystemTime(T0);
    });

    it("team: one fetch per 600 s; the scoreboard every build", async () => {
      const first = ((await (await get("/board")).json()) as BoardResponse).bills;
      const second = await rebuild(T0 + 599_000);
      expect(count(ESPN_URLS.scoreboard)).toBe(2);
      expect(count(ESPN_URLS.team)).toBe(1);
      expect({ ...second, ts: 0 }).toEqual({ ...first, ts: 0 });
      await rebuild(T0 + 600_000);
      expect(count(ESPN_URLS.team)).toBe(2);
    });

    it("schedule: one fetch per 3600 s; a failing team is retried every build", async () => {
      const c = caseByName("bye-week");
      up.scoreboard = c.scoreboard;
      up.team = undefined; // team 404
      await get("/board");
      const second = await rebuild(T0 + 3_599_000);
      expect(second.next).toMatchObject({ opp: expect.stringMatching(/^(AT|VS) /) });
      expect(count(ESPN_URLS.schedule)).toBe(1);
      expect(count(ESPN_URLS.team)).toBe(2);
      await rebuild(T0 + 3_600_000);
      expect(count(ESPN_URLS.schedule)).toBe(2);
    });

    it("the live summary is fetched on every build", async () => {
      const c = caseByName("bills-td");
      up.scoreboard = c.scoreboard;
      up.team = c.team;
      up.summary = c.summary;
      await get("/board");
      await rebuild(T0 + 1_000);
      expect(up.calls.filter((u) => u.includes("/summary?event=401873105")).length).toBe(2);
    });
  });
});

describe("GET /board sabres block", () => {
  const NOW = Date.parse("2026-12-05T06:00:00Z"); // 1 AM ET, after the 6-4 win at VAN

  beforeEach(() => {
    vi.useFakeTimers({ toFake: ["Date"] });
    vi.setSystemTime(NOW);
    up.nhl = { [NHL.schedule]: nhlSchedule, [NHL.landing(2026020462)]: nhlLanding462, [NHL.standings]: nhlStandings };
  });

  it("builds from the mocked NHL API alongside the bills block", async () => {
    const body = (await (await get("/board")).json()) as BoardResponse;
    expect(body.sabres).toMatchObject({
      state: "post", src: "nhl", us: { score: 6, rec: "13-11-5" }, opp: { abbr: "VAN", score: 4 },
      // 1 AM ET is past the 45 min win window (end fallback 04:40Z): the final with its endTs, no WIN event.
      event: null, endTs: Date.parse("2026-12-05T04:40:00Z") / 1000, next: { abbr: "SEA", start: 1796605200 },
    });
    expect(body.sabres.stale).toBeUndefined();
    expect(body.bills.stale).toBeUndefined();
    expect(up.calls).toContain(NHL.landing(2026020462));
  });

  it("NHL failure affects only the sabres block: last-good with stale:true", async () => {
    const good = ((await (await get("/board")).json()) as BoardResponse).sabres;
    _expireBlockFresh();
    _resetNhlMemo(); // the schedule/standings memory copies expired too (inside their TTL the cf cache would answer anyway)
    await caches.default.delete(freshKey("sabres"));
    await caches.default.delete(freshKey("bills"));
    up.nhlMode = "500";
    const body = (await (await get("/board")).json()) as BoardResponse;
    expect(body.sabres).toEqual(staleOf(good));
    expect(body.bills.stale).toBeUndefined();
    expect(body.stale).toBeUndefined();
  });

  it("nhl_failure_uses_espn", async () => {
    up.nhlMode = "500";
    up.espnNhl = espnNhlScoreboard;
    const body = (await (await get("/board")).json()) as BoardResponse;
    expect(body.sabres.src).toBe("espn");
    expect(body.sabres.stale).toBeUndefined();
    expect(body.sabres).toMatchObject({ state: "post", us: { score: 6 }, opp: { abbr: "VAN", score: 4 }, event: null, endTs: Date.parse("2026-12-05T04:40:00Z") / 1000 });
    expect(up.calls).toContain(ESPN_NHL.scoreboard);
  });

  it("sabres_failure_isolated", async () => {
    up.espnNhl = espnNhlScoreboard;
    const good = ((await (await get("/board")).json()) as BoardResponse).sabres;
    expect(good.src).toBe("nhl");
    _expireBlockFresh();
    _resetNhlMemo();
    await caches.default.delete(freshKey("sabres"));
    await caches.default.delete(freshKey("bills"));
    up.nhlMode = "500";
    up.espnNhlMode = "500";
    const res = await get("/board");
    expect(res.status).toBe(200);
    const body = (await res.json()) as BoardResponse;
    expect(body.sabres.stale).toBe(true);
    expect(body.sabres).toEqual(staleOf(good));
    expect(body.bills.stale).toBeUndefined();
    expect(body.stale).toBeUndefined();
  });

  it("garbage_200_is_failure", async () => {
    for (const garbage of ["<html>oops</html>", "{}"]) {
      // NHL schedule garbage, ESPN OK -> the ESPN fallback.
      _resetBlockMemory();
      await caches.default.delete(freshKey("sabres"));
      await caches.default.delete(lastGoodKey("sabres"));
      up.espnNhl = espnNhlScoreboard;
      up.espnNhlRaw = undefined;
      up.nhlRaw = { [NHL.schedule]: garbage };
      let res = await get("/board");
      expect(res.status, garbage).toBe(200);
      let body = (await res.json()) as BoardResponse;
      expect(body.sabres.src, garbage).toBe("espn");
      expect(body.sabres.stale, garbage).toBeUndefined();

      // Both garbage -> last-good (the ESPN block just served), stale.
      const good = body.sabres;
      _expireBlockFresh();
      await caches.default.delete(freshKey("sabres"));
      up.espnNhlRaw = garbage;
      res = await get("/board");
      expect(res.status, garbage).toBe(200);
      body = (await res.json()) as BoardResponse;
      expect(body.sabres, garbage).toEqual(staleOf(good));
    }
  });

  it("cold_start_all_down", async () => {
    up.espnNhl = espnNhlScoreboard;
    up.mode = "500"; // every upstream: ESPN NFL, NHL, ESPN NHL
    const res = await get("/board");
    expect(res.status).toBe(200);
    const body = (await res.json()) as BoardResponse;
    expect(body.bills).toBeDefined();
    expect(body.sabres).toBeDefined();
    expect(body.roc).toBeDefined();
    expect(body.bills.stale).toBe(true);
    expect(body.sabres.stale).toBe(true);
    expect(body.sabres).toEqual({ ...emptyHockey("nhl"), poll: 60, stale: true });
    expect(body.poll).toBe(60); // a failure fallback must not tell the board to wait 6 h
    // HockeyTech and amerks.com both down too: the Amerks block is the empty failure fallback, so all three are stale.
    expect(body.roc).toEqual({ ...emptyHockey("ht"), poll: 60, stale: true });
    expect(body.stale).toBe(true);
  });

  it("deadline_3s: NHL hangs -> ESPN fallback within 3.5 s", async () => {
    vi.useFakeTimers({ toFake: ["Date", "setTimeout", "clearTimeout"] });
    vi.setSystemTime(NOW);
    up.espnNhl = espnNhlScoreboard;
    up.nhlMode = "hang"; // the NHL request only ends when its own timeout aborts it
    const ctx = createExecutionContext();
    let settled = false;
    const pending = worker.fetch(new Request("https://relay.test/board"), env, ctx).finally(() => (settled = true));
    await vi.advanceTimersByTimeAsync(3500);
    expect(settled).toBe(true);
    const res = await pending;
    await waitOnExecutionContext(ctx);
    expect(res.status).toBe(200);
    const body = (await res.json()) as BoardResponse;
    expect(body.sabres.src).toBe("espn");
    expect(body.sabres.stale).toBeUndefined();
  });

  it("deadline_3s: NHL never settles (ignores abort) -> last-good within 3.5 s", async () => {
    const good = ((await (await get("/board")).json()) as BoardResponse).sabres;
    _expireBlockFresh();
    await caches.default.delete(freshKey("sabres"));
    vi.useFakeTimers({ toFake: ["Date", "setTimeout", "clearTimeout"] });
    vi.setSystemTime(NOW + 60_000);
    up.nhlMode = "stuck";
    const ctx = createExecutionContext();
    let settled = false;
    const pending = worker.fetch(new Request("https://relay.test/board"), env, ctx).finally(() => (settled = true));
    await vi.advanceTimersByTimeAsync(3500);
    expect(settled).toBe(true);
    const res = await pending;
    await waitOnExecutionContext(ctx);
    expect(res.status).toBe(200);
    const body = (await res.json()) as BoardResponse;
    expect(body.sabres).toEqual(staleOf(good));
    expect(body.bills.stale).toBeUndefined();
  });

  it("nhl_down_idle_day_keeps_last_good_next", async () => {
    const good = ((await (await get("/board")).json()) as BoardResponse).sabres;
    expect(good.next).toMatchObject({ abbr: "SEA", start: 1796605200 });
    _expireBlockFresh();
    _resetNhlMemo();
    await caches.default.delete(freshKey("sabres"));
    up.nhlMode = "500";
    const noBuf = structuredClone(espnNhlScoreboard) as { events: { id: string }[] };
    noBuf.events = noBuf.events.filter((e) => e.id !== "401892857");
    up.espnNhl = noBuf;
    const body = (await (await get("/board")).json()) as BoardResponse;
    expect(up.calls).toContain(ESPN_NHL.scoreboard);
    expect(body.sabres.stale).toBe(true);
    expect(body.sabres.next).toEqual(good.next);
    expect(body.sabres).toEqual(staleOf(good));
  });

  it("deadline_3s: NHL hangs, slow ESPN (1.2 s) still lands inside the 3 s block deadline", async () => {
    vi.useFakeTimers({ toFake: ["Date", "setTimeout", "clearTimeout"] });
    vi.setSystemTime(NOW);
    up.espnNhl = espnNhlScoreboard;
    up.espnNhlDelayMs = 1200;
    up.nhlMode = "hang";
    const ctx = createExecutionContext();
    const pending = worker.fetch(new Request("https://relay.test/board"), env, ctx);
    await vi.advanceTimersByTimeAsync(3000);
    const res = await pending;
    await waitOnExecutionContext(ctx);
    const body = (await res.json()) as BoardResponse;
    expect(body.sabres.src).toBe("espn");
    expect(body.sabres.stale).toBeUndefined();
  });

  it("NHL down with no last-good -> empty sabres block, stale:true", async () => {
    up.nhl = {};
    const body = (await (await get("/board")).json()) as BoardResponse;
    expect(body.sabres).toMatchObject({ state: "none", src: "nhl", stale: true, poll: 60 });
  });

  it("Sabres-only failure while Bills is offseason (poll 21600) -> top-level poll 60", async () => {
    const sb = caseByName("pregame-week").scoreboard;
    sb.events = sb.events.filter((e: { shortName: string }) => !/BUF/.test(e.shortName));
    up.scoreboard = sb;
    up.nhl = {}; // NHL down, ESPN NHL 404 -> sabres empty fallback
    const body = (await (await get("/board")).json()) as BoardResponse;
    expect(body.bills).toMatchObject({ state: "none", poll: 21600 });
    expect(body.sabres).toMatchObject({ state: "none", stale: true, poll: 60 });
    expect(body.poll).toBe(60);
  });

  it("a genuine none (upstream answered) keeps poll 21600", () => {
    expect(emptyHockey("nhl").poll).toBe(21600);
  });

  it("upstream fetches cache successes only (NHL and ESPN cf options)", async () => {
    up.espnNhl = espnNhlScoreboard;
    await get("/board");
    const fetchMock = fetch as unknown as { mock: { calls: [RequestInfo | URL, RequestInit?][] } };
    const cfFor = (u: string) => {
      const c = fetchMock.mock.calls.find(([i]) => (typeof i === "string" ? i : i instanceof URL ? i.href : i.url) === u);
      return (c?.[1] as { cf?: Record<string, unknown> } | undefined)?.cf;
    };
    for (const u of [NHL.schedule, ESPN_URLS.scoreboard]) {
      const cf = cfFor(u);
      expect(cf, u).toBeDefined();
      expect(cf).toMatchObject({ cacheEverything: true, cacheTtlByStatus: { "300-599": -1 } });
      expect(cf).not.toHaveProperty("cacheTtl");
    }
    expect(cfFor(NHL.schedule)?.cacheTtlByStatus).toMatchObject({ "200-299": expect.any(Number) });
  });
});

describe("GET /board roc block (HockeyTech -> amerks.com -> last-good)", () => {
  const ET = (iso: string) => Date.parse(`${iso}-05:00`);
  const KEY = "test-key-not-real";

  beforeEach(() => {
    vi.useFakeTimers({ toFake: ["Date"] });
    vi.setSystemTime(ET("2026-12-05T18:00:00")); // BEL at home, started 17:05
  });

  it("HockeyTech 'Invalid key.' -> amerks.com fallback: src web, at-game, detail false; the key is never logged", async () => {
    const spies = (["log", "warn", "error", "info", "debug"] as const).map((m) => vi.spyOn(console, m));
    up.ht = "Invalid key.";
    up.amerks = amerksExcerpt;
    const body = (await (await get("/board")).json()) as BoardResponse;
    expect(body.roc).toMatchObject({ src: "web", state: "in", detail: false, home: true, opp: { abbr: "BEL" }, us: { rec: "" } });
    expect(body.roc.stale).toBeUndefined();
    expect(up.calls).toContain(AMERKS_URL);
    const warn = spies[1].mock.calls.map((c) => c.join(" "));
    expect(warn).toContain("roc: HockeyTech failed, trying amerks.com: ht schedule: not JSON");
    const logs = spies[0].mock.calls.map((c) => c.join(" "));
    expect(logs).toContain("ht call schedule"); // key-free call counting for the deploy check
    expect(logs).toContain("web call");
    for (const line of logs.filter((l) => l.startsWith("ht call") || l === "web call")) expect(line).toMatch(/^(ht call (schedule|standings|clock \d+|summary \d+)|web call)$/);
    for (const spy of spies) {
      const text = JSON.stringify(spy.mock.calls);
      expect(text).not.toContain(KEY);
      expect(text).not.toContain("lscluster");
    }
    expect(JSON.stringify(body)).not.toContain(KEY);
  });

  it("both failing with a primed last-good -> stale, poll <= 300", async () => {
    vi.setSystemTime(ET("2026-12-05T11:00:00")); // pre, poll 900
    up.ht = "Invalid key.";
    up.amerks = amerksExcerpt;
    const good = ((await (await get("/board")).json()) as BoardResponse).roc;
    expect(good).toMatchObject({ src: "web", state: "pre", poll: 900 });
    _expireBlockFresh();
    await caches.default.delete(freshKey("roc"));
    _resetWebCache(); // the amerks.com page cache expired too
    up.amerks = undefined; // 404
    const body = (await (await get("/board")).json()) as BoardResponse;
    expect(body.roc.stale).toBe(true);
    expect(body.roc.poll).toBeLessThanOrEqual(300);
    expect(body.roc).toEqual(staleOf(good));
    expect(body.bills.stale).toBeUndefined();
  });

  it("HockeyTech answering (Task 2.4 fixtures) -> src ht; amerks.com is not fetched", async () => {
    vi.setSystemTime(ET("2026-12-11T12:00:00")); // HFD away tonight, pre
    up.ht = (u) => {
      const q = (k: string) => u.searchParams.get(k);
      if (q("view") === "schedule") return `(${JSON.stringify(htSchedule)})`;
      if (q("feed") === "modulekit" && q("type") === "standings") return JSON.stringify(htStandings);
      if (q("tab") === "clock" && q("game_id") === "1029477") return JSON.stringify(htClock477);
      return null;
    };
    up.amerks = amerksExcerpt;
    const body = (await (await get("/board")).json()) as BoardResponse;
    expect(body.roc).toMatchObject({ src: "ht", state: "pre", detail: true, home: false, opp: { abbr: "HFD" } });
    expect(body.roc.us.rec).not.toBe("");
    expect(body.roc.stale).toBeUndefined();
    expect(up.calls).not.toContain(AMERKS_URL);
  });

  it("deadline_3s: HockeyTech slow then hanging -> a slow amerks.com still lands inside the 3 s block deadline", async () => {
    vi.useFakeTimers({ toFake: ["Date", "setTimeout", "clearTimeout"] });
    vi.setSystemTime(ET("2026-12-11T18:00:00")); // 1 h before HFD: the game clock is a required call
    // The schedule answers after 1 s, every other HockeyTech call hangs (cut only by fetchRoc's budget), and amerks.com
    // takes 1.2 s. With HockeyTech held to 1.6 s the fallback lands at ~2.8 s; the old 2.5 s budget would miss 3 s.
    up.ht = (u) => (u.searchParams.get("view") === "schedule" ? `(${JSON.stringify(htSchedule)})` : null);
    up.delayMs = (url) => (url === AMERKS_URL ? 1200 : url.startsWith(HT_HOST) ? (url.includes("view=schedule") ? 1000 : Infinity) : 0);
    up.amerks = amerksExcerpt;
    const ctx = createExecutionContext();
    let settled = false;
    const pending = worker.fetch(new Request("https://relay.test/board"), env, ctx).finally(() => (settled = true));
    await vi.advanceTimersByTimeAsync(3000);
    expect(settled).toBe(true);
    const res = await pending;
    await waitOnExecutionContext(ctx);
    const body = (await res.json()) as BoardResponse;
    expect(body.roc).toMatchObject({ src: "web", state: "pre", opp: { abbr: "HFD" } });
    expect(body.roc.stale).toBeUndefined();
  });

  it("deadline_3s: HockeyTech hangs and amerks.com hangs -> empty fallback within 3 s", async () => {
    vi.useFakeTimers({ toFake: ["Date", "setTimeout", "clearTimeout"] });
    vi.setSystemTime(ET("2026-12-05T18:00:00"));
    up.mode = "hang";
    up.amerks = amerksExcerpt;
    const ctx = createExecutionContext();
    const pending = worker.fetch(new Request("https://relay.test/board"), env, ctx);
    await vi.advanceTimersByTimeAsync(3000);
    const res = await pending;
    await waitOnExecutionContext(ctx);
    const body = (await res.json()) as BoardResponse;
    expect(body.roc).toMatchObject({ state: "none", stale: true, poll: 60 });
  });

  it("both failing cold -> empty block, poll 60, stale", async () => {
    up.ht = "Invalid key.";
    const body = (await (await get("/board")).json()) as BoardResponse;
    expect(body.roc).toEqual({ ...emptyHockey("ht"), poll: 60, stale: true });
    expect(body.roc.poll).toBe(60);
  });

  it("an unparseable amerks.com page counts as a failure", async () => {
    up.ht = "Invalid key.";
    up.amerks = "<html><body>Site maintenance</body></html>";
    const body = (await (await get("/board")).json()) as BoardResponse;
    expect(body.roc).toMatchObject({ state: "none", stale: true, poll: 60 });
  });
});

describe("GET /board?mock=1 (bills cases)", () => {
  it("bills-td returns a TD event", async () => {
    const res = await get("/board?mock=1&bills=bills-td");
    expect(res.status).toBe(200);
    const body = ((await res.json()) as BoardResponse).bills;
    expectValidContract(body);
    expect(body.event).toEqual({ id: "401873105640", type: "TD" });
    expect(up.calls).toHaveLength(0); // no upstream traffic
  });

  it("every advertised bills mock builds a valid body", async () => {
    for (const name of MOCK_NAMES) {
      const res = await get(`/board?mock=1&bills=${name}`);
      expect(res.status, name).toBe(200);
      expectValidContract(((await res.json()) as BoardResponse).bills);
    }
    expect(MOCK_NAMES).toHaveLength(24);
  });

  it("prototype-ish names are not in the allow-list", async () => {
    expect((await get("/board?mock=1&bills=constructor")).status).toBe(400);
    expect((await get("/board?mock=1&sabres=__proto__")).status).toBe(400);
  });

  it("ALLOW_MOCK=false disables the endpoint", async () => {
    const res = await get("/board?mock=1&bills=bills-td", { ...env, ALLOW_MOCK: "false" });
    expect(res.status).toBe(404);
  });
});

describe("GET /firmware/:channel.json", () => {
  const SHA = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
  const channelUrl = (ch: string, repo = "RobP614/sports-board") =>
    `https://github.com/${repo}/releases/download/channels/${ch}.json`;
  const manifest = (over: Record<string, unknown> = {}) => ({
    version: "0.2.0-beta.1",
    url: "https://github.com/RobP614/sports-board/releases/download/v0.2.0-beta.1/firmware-beta.bin",
    sha256: SHA,
    ...over,
  });
  const FALLBACK = {
    version: "0.0.0",
    url: "https://github.com/RobP614/sports-board/releases/download/v0.0.0/firmware.bin",
    sha256: "",
  };

  /** Stubs fetch for the channels release; `respond` gets the URL and returns the upstream Response (or throws). */
  function stubChannels(respond: (url: string) => Response | Promise<Response>) {
    const calls: { url: string; init?: RequestInit }[] = [];
    vi.stubGlobal(
      "fetch",
      vi.fn((input: RequestInfo | URL, init?: RequestInit) => {
        const url = typeof input === "string" ? input : input instanceof URL ? input.href : input.url;
        calls.push({ url, init });
        return Promise.resolve(respond(url));
      }),
    );
    return calls;
  }

  it("serves the manifest CI wrote to the channels release (success)", async () => {
    const calls = stubChannels((url) =>
      url === channelUrl("beta") ? Response.json(manifest()) : new Response("nope", { status: 404 }),
    );
    const res = await get("/firmware/beta.json");
    expect(res.status).toBe(200);
    expect(res.headers.get("cache-control")).toBe("max-age=60");
    expect(res.headers.get("x-relay-cache")).toBe("channels");
    expect(await res.json()).toEqual(manifest());
    expect(calls).toHaveLength(1);
    expect(calls[0].init?.redirect).toBe("follow");
    expect((calls[0].init as { cf?: unknown }).cf).toEqual({ cacheTtlByStatus: { "200-299": 60, "300-599": -1 }, cacheEverything: true });
  });

  it("passes the owner's update-now switch through only when it is exactly true", async () => {
    stubChannels(() => Response.json(manifest({ now: true })));
    expect(await (await get("/firmware/beta.json")).json()).toEqual({ ...manifest(), now: true });
    for (const now of [false, "true", 1, null, {}, [true]]) {
      stubChannels(() => Response.json(manifest({ now })));
      const res = await get("/firmware/beta.json");
      expect(res.headers.get("x-relay-cache"), JSON.stringify(now)).toBe("channels"); // still a valid manifest
      expect(await res.json(), JSON.stringify(now)).toEqual(manifest());
    }
  });

  it("stable reads stable.json; the channels repo comes from FW_REPO; sha is lowercased; extra fields dropped", async () => {
    const upper = SHA.toUpperCase();
    const body = { ...manifest({ version: "1.2.0", url: "https://github.com/me/repo/releases/download/v1.2.0/firmware-stable.bin", sha256: upper }), note: "x" };
    const calls = stubChannels((url) => (url === channelUrl("stable", "me/repo") ? Response.json(body) : new Response("", { status: 404 })));
    const res = await get("/firmware/stable.json", { ...env, FW_REPO: "me/repo" });
    expect(calls[0].url).toBe(channelUrl("stable", "me/repo"));
    expect(await res.json()).toEqual({
      version: "1.2.0",
      url: "https://github.com/me/repo/releases/download/v1.2.0/firmware-stable.bin",
      sha256: SHA,
    });
  });

  it("upstream 404 -> vars-based fallback (200)", async () => {
    stubChannels(() => new Response("Not Found", { status: 404 }));
    const res = await get("/firmware/beta.json");
    expect(res.status).toBe(200);
    expect(res.headers.get("x-relay-cache")).toBe("fallback");
    expect(await res.json()).toEqual(FALLBACK);
  });

  it("upstream 500 / fetch throws / timeout -> fallback, never 5xx", async () => {
    stubChannels(() => new Response("boom", { status: 502 }));
    expect(await (await get("/firmware/stable.json")).json()).toEqual(FALLBACK);
    stubChannels(() => {
      throw new Error("network down");
    });
    const res = await get("/firmware/stable.json");
    expect(res.status).toBe(200);
    expect(await res.json()).toEqual(FALLBACK);

    vi.useFakeTimers({ toFake: ["setTimeout", "clearTimeout"] });
    vi.stubGlobal(
      "fetch",
      vi.fn(
        (_u: unknown, init?: RequestInit) =>
          new Promise<Response>((_, reject) => init?.signal?.addEventListener("abort", () => reject(new DOMException("aborted", "AbortError")))),
      ),
    );
    const ctx = createExecutionContext();
    const pending = worker.fetch(new Request("https://relay.test/firmware/beta.json"), env, ctx);
    await vi.advanceTimersByTimeAsync(5000);
    const slow = await pending;
    expect(slow.status).toBe(200);
    expect(await slow.json()).toEqual(FALLBACK);
  });

  it("invalid JSON -> fallback", async () => {
    stubChannels(() => new Response("<html>not json", { status: 200 }));
    expect(await (await get("/firmware/beta.json")).json()).toEqual(FALLBACK);
    stubChannels(() => new Response("null", { status: 200 }));
    expect(await (await get("/firmware/beta.json")).json()).toEqual(FALLBACK);
    stubChannels(() => new Response("[1,2]", { status: 200 }));
    expect(await (await get("/firmware/beta.json")).json()).toEqual(FALLBACK);
  });

  it("invalid sha256 -> fallback", async () => {
    for (const sha256 of ["", "abc", SHA + "a", "g" + SHA.slice(1), 123, null]) {
      stubChannels(() => Response.json(manifest({ sha256 })));
      expect(await (await get("/firmware/beta.json")).json()).toEqual(FALLBACK);
    }
  });

  it("invalid version / url -> fallback", async () => {
    const bad: Record<string, unknown>[] = [
      { version: "v0.2.0" },
      { version: "0.2" },
      { version: 2 },
      { url: "http://github.com/RobP614/sports-board/releases/download/v1/firmware.bin" },
      { url: "https://evil.example/firmware.bin" },
      { url: "https://github.com.evil.example/firmware.bin" },
      { url: "not a url" },
      { url: 5 },
    ];
    for (const over of bad) {
      stubChannels(() => Response.json(manifest(over)));
      expect(await (await get("/firmware/beta.json")).json(), JSON.stringify(over)).toEqual(FALLBACK);
    }
    stubChannels(() => Response.json({ version: "0.2.0" })); // missing fields
    expect(await (await get("/firmware/beta.json")).json()).toEqual(FALLBACK);
  });

  it("fallback reflects the vars", async () => {
    stubChannels(() => new Response("", { status: 404 }));
    const e = { ...env, FW_BETA_VERSION: "1.2.0", FW_BETA_SHA256: "abc", FW_REPO: "me/repo" };
    expect(await (await get("/firmware/beta.json", e)).json()).toEqual({
      version: "1.2.0",
      url: "https://github.com/me/repo/releases/download/v1.2.0/firmware.bin",
      sha256: "abc",
    });
  });

  it("unknown channel -> 404 (no upstream call)", async () => {
    const calls = stubChannels(() => Response.json(manifest()));
    expect((await get("/firmware/nope.json")).status).toBe(404);
    expect((await get("/firmware/beta")).status).toBe(404);
    expect(calls).toHaveLength(0);
  });
});

describe("misc routes", () => {
  it("/ points at the endpoints", async () => {
    const res = await get("/");
    expect(res.status).toBe(200);
    expect(await res.json()).toMatchObject({ name: "sports-board-relay" });
  });

  it("anything else -> 404 JSON; non-GET -> 405", async () => {
    const res = await get("/nope");
    expect(res.status).toBe(404);
    expect(res.headers.get("content-type")).toBe("application/json");
    const post = await worker.fetch(new Request("https://relay.test/board", { method: "POST" }), env, createExecutionContext());
    expect(post.status).toBe(405);
  });
});
