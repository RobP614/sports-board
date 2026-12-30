/** GET /v2/place and /v2/local through the worker: errors, caching, limits, no logging of places. */
import { createExecutionContext, waitOnExecutionContext } from "cloudflare:test";
import { env } from "cloudflare:workers";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import worker from "../src/index";
import { MEM_MAX_KEYS, _memorySizes, _resetLocalMemory, placeKey, wxKey } from "../src/local";

import g10001 from "./fixtures/wx/geo-10001.json";
import g99999 from "./fixtures/wx/geo-99999.json";
import nyc from "./fixtures/wx/wx-nyc.json";

/** 2026-12-30 14:15 in New York. */
const T0 = Date.parse("2026-12-30T19:15:00Z");
const T0_S = T0 / 1000;

type Reply = { status?: number; body: unknown } | "hang" | "neterr";
let geo: Reply;
let wx: Reply;
let calls: string[];
let logged: unknown[][];

beforeEach(async () => {
  geo = { body: g10001 };
  wx = { body: nyc };
  calls = [];
  logged = [];
  vi.useFakeTimers({ toFake: ["Date"] });
  vi.setSystemTime(T0);
  for (const m of ["log", "info", "warn", "error", "debug"] as const) {
    vi.spyOn(console, m).mockImplementation((...a) => void logged.push(a));
  }
  vi.stubGlobal(
    "fetch",
    vi.fn((input: string, init?: RequestInit) => {
      calls.push(input);
      const r = input.startsWith("https://geocoding-api.") ? geo : wx;
      if (r === "hang") {
        return new Promise<Response>((_, reject) => {
          init?.signal?.addEventListener("abort", () => reject(new DOMException("aborted", "AbortError")));
        });
      }
      // The message carries the URL, as a real fetch error can.
      if (r === "neterr") return Promise.reject(new TypeError(`failed: ${input}`));
      const text = typeof r.body === "string" ? r.body : JSON.stringify(r.body);
      return Promise.resolve(new Response(text, { status: r.status ?? 200 }));
    }),
  );
  _resetLocalMemory();
  for (const k of [placeKey("10001"), placeKey("99999"), wxKey("40.71", "-74.01"), wxKey("0.00", "0.00")]) {
    await caches.default.delete(k);
  }
});

afterEach(() => {
  vi.unstubAllGlobals();
  vi.restoreAllMocks();
  vi.useRealTimers();
});

async function get(path: string) {
  const ctx = createExecutionContext();
  const res = await worker.fetch(new Request(`https://relay.test${path}`), env, ctx);
  await waitOnExecutionContext(ctx);
  const text = await res.text();
  return { status: res.status, headers: res.headers, text, body: JSON.parse(text) as any };
}
const later = (s: number) => vi.setSystemTime(Date.now() + s * 1000);
const PLACE = "/v2/place?zip=10001";
const LOCAL = "/v2/local?lat=40.71&lon=-74.01";
const DOWN: [string, Reply][] = [
  ["HTTP 500", { status: 500, body: "boom" }],
  ["bad JSON", { body: "<html>" }],
  ["an unexpected shape", { body: {} }],
  ["a network error", "neterr"],
];
const noPlaceLogged = () => expect(JSON.stringify(logged.map((a) => a.map(String)))).not.toMatch(/10001|99999|40\.7|74\.0|https?:/);

describe("GET /v2/place", () => {
  it("answers the contract, with CORS", async () => {
    const r = await get(PLACE);
    expect(r.status).toBe(200);
    expect(r.body).toEqual({ v: 1, zip: "10001", name: "New York, NY", lat: 40.71, lon: -74.01 });
    expect(r.headers.get("access-control-allow-origin")).toBe("*");
    expect(r.text.length).toBeLessThan(1500);
    expect(calls).toEqual(["https://geocoding-api.open-meteo.com/v1/search?name=10001&count=10&countryCode=US&language=en&format=json"]);
  });

  it.each(["", "?zip=1000", "?zip=100011", "?zip=1000a", "?zip=10001-1234", "?zip=%2010001"])("400 for '%s'", async (q) => {
    const r = await get(`/v2/place${q}`);
    expect(r.status).toBe(400);
    expect(typeof r.body.error).toBe("string");
    expect(r.headers.get("access-control-allow-origin")).toBe("*");
    expect(calls).toHaveLength(0);
  });

  it("404 for an unknown ZIP, cached 1 hour", async () => {
    geo = { body: g99999 };
    const r = await get("/v2/place?zip=99999");
    expect(r.status).toBe(404);
    expect(r.body).toEqual({ error: "No town found for that ZIP code." });
    later(3599);
    expect((await get("/v2/place?zip=99999")).status).toBe(404);
    expect(calls).toHaveLength(1);
    later(2);
    await get("/v2/place?zip=99999");
    expect(calls).toHaveLength(2);
  });

  it("a found town is cached 7 days", async () => {
    await get(PLACE);
    later(7 * 86400 - 1);
    expect((await get(PLACE)).status).toBe(200);
    expect(calls).toHaveLength(1);
    later(2);
    await get(PLACE);
    expect(calls).toHaveLength(2);
  });

  it.each(DOWN)("502 on %s, not cached", async (_n, reply) => {
    geo = reply;
    const r = await get(PLACE);
    expect(r.status).toBe(502);
    expect(typeof r.body.error).toBe("string");
    expect(r.text).not.toMatch(/10001|http/);
    expect(r.headers.get("access-control-allow-origin")).toBe("*");
    noPlaceLogged();
    geo = { body: g10001 };
    expect((await get(PLACE)).status).toBe(200);
  });

  it("502 after 2.5 s when the source hangs", async () => {
    geo = "hang";
    const t = performance.now();
    expect((await get(PLACE)).status).toBe(502);
    expect(performance.now() - t).toBeLessThan(3500);
    noPlaceLogged();
  });
});

describe("GET /v2/local", () => {
  it("answers the contract, with CORS", async () => {
    const r = await get(LOCAL);
    expect(r.status).toBe(200);
    expect(r.body).toEqual({
      v: 1,
      ts: T0_S,
      poll: 900,
      wx: {
        at: T0_S,
        cur: { t: 42, feels: 33, rh: 64, wind: 12, code: 0, day: true },
        daily: [
          { dow: "WED", hi: 43, lo: 32, code: 73, pop: 93 },
          { dow: "THU", hi: 42, lo: 31, code: 3, pop: 0 },
          { dow: "FRI", hi: 45, lo: 32, code: 3, pop: 2 },
        ],
      },
    });
    expect(r.headers.get("access-control-allow-origin")).toBe("*");
    expect(r.text.length).toBeLessThan(1500);
  });

  it.each(["", "?lat=40.71", "?lat=91&lon=0", "?lat=0&lon=-181", "?lat=x&lon=0"])("400 for '%s'", async (q) => {
    const r = await get(`/v2/local${q}`);
    expect(r.status).toBe(400);
    expect(typeof r.body.error).toBe("string");
    expect(r.headers.get("access-control-allow-origin")).toBe("*");
    expect(calls).toHaveLength(0);
  });

  it("rounds before the source and the cache see it; -0.00 = 0.00", async () => {
    await get("/v2/local?lat=40.7128&lon=-74.0060");
    await get(LOCAL);
    expect(calls).toHaveLength(1);
    expect(calls[0]).toContain("latitude=40.71&longitude=-74.01&");
    await get("/v2/local?lat=-0.001&lon=-0.00");
    await get("/v2/local?lat=0&lon=0");
    expect(calls).toHaveLength(2);
    expect(calls[1]).toContain("latitude=0.00&longitude=0.00&");
  });

  it("fresh for 10 minutes: same at, new ts", async () => {
    await get(LOCAL);
    later(599);
    const r = await get(LOCAL);
    expect(r.body.wx.at).toBe(T0_S);
    expect(r.body.ts).toBe(T0_S + 599);
    expect(calls).toHaveLength(1);
    later(1);
    expect((await get(LOCAL)).body.wx.at).toBe(T0_S + 600);
    expect(calls).toHaveLength(2);
  });

  it("the Cache API copy works without memory, and keeps its at", async () => {
    await get(LOCAL);
    _resetLocalMemory();
    later(60);
    expect((await get(LOCAL)).body.wx.at).toBe(T0_S);
    expect(calls).toHaveLength(1);
  });

  it("memory works alone (workers.dev: the Cache API is a no-op)", async () => {
    await get(LOCAL);
    await caches.default.delete(wxKey("40.71", "-74.01"));
    await get(LOCAL);
    expect(calls).toHaveLength(1);
  });

  it.each(DOWN)("source down (%s): last good up to 2 h, then wx null", async (_n, reply) => {
    await get(LOCAL);
    wx = reply;
    later(7200);
    const last = await get(LOCAL);
    expect(last.status).toBe(200);
    expect(last.body.wx.at).toBe(T0_S);
    expect(last.body.poll).toBe(300);
    later(1);
    const gone = await get(LOCAL);
    expect(gone.status).toBe(200);
    expect(gone.body).toEqual({ v: 1, ts: T0_S + 7201, poll: 300, wx: null });
    expect(gone.headers.get("access-control-allow-origin")).toBe("*");
    noPlaceLogged();
  });

  it("source down with nothing kept: 200, wx null", async () => {
    wx = "neterr";
    const r = await get(LOCAL);
    expect(r.status).toBe(200);
    expect(r.body.wx).toBeNull();
    noPlaceLogged();
  });

  it("gives up on a hanging source after 2.5 s", async () => {
    wx = "hang";
    const t = performance.now();
    expect((await get(LOCAL)).body.wx).toBeNull();
    expect(performance.now() - t).toBeLessThan(3500);
    noPlaceLogged();
  });

  it("a last good copy from before local midnight starts at today", async () => {
    vi.setSystemTime(Date.parse("2026-12-31T04:30:00Z")); // 23:30 there
    await get(LOCAL);
    wx = "neterr";
    later(3600);
    expect((await get(LOCAL)).body.wx.daily.map((d: any) => d.dow)).toEqual(["THU", "FRI", "SAT"]);
  });

  // Each asks the source itself: a Worker request must not wait on a promise that belongs to another request.
  it("concurrent requests for one place all get an answer, and leave one cached copy", async () => {
    const all = await Promise.all([get(LOCAL), get(LOCAL), get(LOCAL)]);
    expect(all.map((r) => r.body.wx.at)).toEqual([T0_S, T0_S, T0_S]);
    const before = calls.length;
    await get(LOCAL);
    expect(calls).toHaveLength(before);
    expect(_memorySizes().wx).toBe(1);
  });

  it("memory stays bounded, oldest out", async () => {
    for (let i = 0; i <= MEM_MAX_KEYS; i++) await get(`/v2/local?lat=${(i / 100).toFixed(2)}&lon=1`);
    expect(_memorySizes().wx).toBe(MEM_MAX_KEYS);
    for (let i = 0; i <= MEM_MAX_KEYS; i++) await get(`/v2/place?zip=${20000 + i}`);
    expect(_memorySizes()).toEqual({ wx: MEM_MAX_KEYS, place: MEM_MAX_KEYS });
    await caches.default.delete(wxKey("0.00", "1.00"));
    const before = calls.length;
    await get("/v2/local?lat=0&lon=1"); // the first one was dropped
    expect(calls).toHaveLength(before + 1);
  }, 30_000);
});

describe("GET /", () => {
  it("lists both endpoints", async () => {
    const r = await get("/");
    expect(r.body.endpoints).toEqual(expect.arrayContaining(["/v2/place?zip=<zip>", "/v2/local?lat=<lat>&lon=<lon>"]));
  });
});
