/** GET /v2/alerts: the NWS mapping, then the endpoint: caching, limits, no logging of places. */
import { createExecutionContext, waitOnExecutionContext } from "cloudflare:test";
import { env } from "cloudflare:workers";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import worker from "../src/index";
import { currentAlerts, mapAlerts } from "../src/alerts";
import { MEM_MAX_KEYS, _alertsMemorySize, _resetLocalMemory, alertsKey } from "../src/local";

import eureka from "./fixtures/nws/eureka.json";
import mtr from "./fixtures/nws/mtr-flood.json";
import lox from "./fixtures/nws/lox-watch.json";
import leftOut from "./fixtures/nws/left-out.json";
import outOfBounds from "./fixtures/nws/out-of-bounds-400.json";

/** Just after the capture. */
const T0 = Date.parse("2026-12-30T22:27:00Z");
const T0_S = T0 / 1000;
const at = (iso: string) => Date.parse(iso) / 1000;
const iso = (s: number) => new Date(s * 1000).toISOString();

type Props = Record<string, unknown>;
const vtec = (action: string, office: string, ph: string, sig: string, n: number) =>
  `/O.${action}.${office}.${ph}.${sig}.${String(n).padStart(4, "0")}.000000T0000Z-270101T1200Z/`;
/** One synthetic feature; `v` = VTEC strings. */
function f(event: string, over: Props = {}, v?: unknown) {
  return {
    properties: {
      event,
      messageType: "Alert",
      status: "Actual",
      urgency: "Expected",
      severity: "Moderate",
      onset: iso(T0_S - 100),
      effective: iso(T0_S - 200),
      ends: iso(T0_S + 3600),
      expires: iso(T0_S + 1800),
      parameters: v === undefined ? {} : { VTEC: v },
      ...over,
    },
  };
}
const map = (...features: unknown[]) => mapAlerts({ features }, T0_S);
const events = (...features: unknown[]) => map(...features).map((a) => a.event);

describe("mapAlerts: filters", () => {
  it.each([
    ["Tornado Warning", "warning"],
    ["Winter Storm Watch", "watch"],
    ["Wind Advisory", "advisory"],
    ["Ice Storm Warning", "warning"],
    ["Tropical Storm Watch", "watch"],
    ["Coastal Flood Advisory", "advisory"],
    ["Dense Fog Advisory", "advisory"],
    ["Hurricane Warning", "warning"],
  ])("keeps %s as %s", (event, level) => {
    expect(map(f(event))).toMatchObject([{ event: event.toUpperCase(), level }]);
  });

  const marine = ["Small Craft", "Gale", "Storm", "Hurricane Force Wind", "Hazardous Seas", "Heavy Freezing Spray", "Freezing Spray", "Brisk Wind", "Rough Bar", "Special Marine", "Low Water", "Marine Dense Fog", "Marine Dense Smoke"];
  const other = ["High Surf", "Rip Current", "Air Stagnation", "Air Quality"];
  it.each([...marine, ...other].flatMap((n) => [`${n} Warning`, `${n} Watch`, `${n} Advisory`]))("leaves out %s", (event) => {
    expect(events(f(event))).toEqual([]);
  });

  it.each(["Test Tornado Warning", "Tornado Warning TEST", "Special Weather Statement", "Hydrologic Outlook", "Air Quality Alert", "Evacuation Immediate", "Test Message", "Warning Test"])(
    "leaves out %s",
    (event) => expect(events(f(event))).toEqual([]),
  );

  it("drops Cancel, urgency Past, ended and run-out messages, and non-Actual status", () => {
    expect(events(f("Wind Advisory", { messageType: "Cancel" }))).toEqual([]);
    expect(events(f("Wind Advisory", { urgency: "Past" }))).toEqual([]);
    expect(events(f("Wind Advisory", { ends: iso(T0_S) }))).toEqual([]);
    expect(events(f("Wind Advisory", { expires: iso(T0_S) }))).toEqual([]);
    expect(events(f("Wind Advisory", { status: "Exercise" }))).toEqual([]);
    expect(events(f("Wind Advisory", { messageType: "Update" }))).toEqual(["WIND ADVISORY"]);
  });

  it("drops an alert whose VTEC actions are all CAN, EXP or UPG", () => {
    for (const a of ["CAN", "EXP", "UPG"]) expect(events(f("Wind Advisory", {}, [vtec(a, "KOKX", "WI", "Y", 1)]))).toEqual([]);
    expect(events(f("Wind Advisory", {}, [vtec("CAN", "KOKX", "WI", "Y", 1), vtec("UPG", "KOKX", "WI", "Y", 2)]))).toEqual([]);
    for (const a of ["NEW", "CON", "EXT", "EXA", "EXB", "COR", "ROU"]) expect(events(f("Wind Advisory", {}, [vtec(a, "KOKX", "WI", "Y", 1)]))).toHaveLength(1);
  });
});

describe("mapAlerts: fields and VTEC", () => {
  it("answers the contract fields", () => {
    expect(map(f("Winter Storm Warning", {}, [vtec("CON", "KOKX", "WS", "W", 8)]))).toEqual([
      { id: "KOKX.WS.W.0008", event: "WINTER STORM WARNING", level: "warning", fast: false, from: T0_S - 100, until: T0_S + 3600 },
    ]);
  });

  it("takes the live entry among several, the one matching the level first", () => {
    const upg = vtec("UPG", "KOKX", "WS", "A", 3);
    const neu = vtec("NEW", "KOKX", "WS", "W", 4);
    expect(map(f("Winter Storm Warning", {}, [upg, neu]))[0]!.id).toBe("KOKX.WS.W.0004");
    expect(map(f("Winter Storm Warning", {}, [vtec("CON", "KOKX", "FA", "Y", 9), neu]))[0]!.id).toBe("KOKX.WS.W.0004");
  });

  it.each([
    ["missing", undefined],
    ["empty", []],
    ["not an array", "/O.CAN.KOKX.WI.Y.0001.000000T0000Z-270101T1200Z/"],
    ["damaged", ["/O.CAN.KOKX.WI", "", 7, null, {}]],
    ["hydrologic only", ["/00000.0.ER.000000T0000Z.000000T0000Z.000000T0000Z.OO/"]],
  ])("VTEC %s: the event name is the id", (_n, v) => {
    expect(map(f("Wind Advisory", {}, v))[0]!.id).toBe("WIND ADVISORY");
  });

  it("skips hydrologic and damaged entries beside a good one", () => {
    const v = ["/00000.N.ER.000000T0000Z.000000T0000Z.000000T0000Z.OO/", "junk", vtec("EXT", "KMTR", "FA", "W", 7)];
    expect(map(f("Flood Warning", {}, v))[0]!.id).toBe("KMTR.FA.W.0007");
  });

  it("parameters missing or odd", () => {
    expect(events(f("Wind Advisory", { parameters: undefined }))).toHaveLength(1);
    expect(events(f("Wind Advisory", { parameters: "x" }))).toHaveLength(1);
  });

  it("from = onset, else effective, else 0", () => {
    expect(map(f("Wind Advisory", { onset: null }))[0]!.from).toBe(T0_S - 200);
    expect(map(f("Wind Advisory", { onset: null, effective: "soon" }))[0]!.from).toBe(0);
  });

  it("until = ends, 0 when not given; never expires", () => {
    for (const ends of [null, undefined, "later", 5]) expect(map(f("Wind Advisory", { ends }))[0]!.until).toBe(0);
  });

  it("fast only for the four warnings", () => {
    for (const e of ["Tornado Warning", "Severe Thunderstorm Warning", "Flash Flood Warning", "Snow Squall Warning"]) expect(map(f(e))[0]!.fast).toBe(true);
    for (const e of ["Tornado Watch", "Flood Warning", "Severe Thunderstorm Watch", "Winter Storm Warning"]) expect(map(f(e))[0]!.fast).toBe(false);
  });

  it("event at most 40 characters; level from the whole name; unprintable names skipped", () => {
    const long = `${"Very ".repeat(12)}Long Warning`;
    expect(map(f(long))[0]).toMatchObject({ event: long.toUpperCase().slice(0, 40), level: "warning" });
    expect(events(f("Wind\u0001 Advisory"))).toEqual([]);
    expect(events(f("Vent\u00e9 Advisory"))).toEqual([]);
  });

  it("skips odd features; an odd body throws SourceError", () => {
    expect(events(null, 3, "x", [], {}, { properties: null }, { properties: { event: 5 } }, f(""), f("Wind Advisory"))).toEqual(["WIND ADVISORY"]);
    for (const raw of [null, 3, "x", [], {}, { features: {} }]) expect(() => mapAlerts(raw, T0_S)).toThrow("unexpected shape");
  });
});

describe("mapAlerts: merge and order", () => {
  it("same event once: highest number, earliest from, latest until", () => {
    const a = f("Flood Warning", { onset: iso(T0_S - 500), ends: iso(T0_S + 100) }, [vtec("CON", "KOKX", "FA", "W", 9)]);
    const b = f("Flood Warning", { onset: iso(T0_S - 50), ends: iso(T0_S + 900) }, [vtec("CON", "KOKX", "FA", "W", 12)]);
    const c = f("Flood Warning", { onset: null, effective: null }); // no VTEC, unknown from
    for (const list of [[a, b, c], [c, b, a]]) {
      expect(map(...list)).toEqual([{ id: "KOKX.FA.W.0012", event: "FLOOD WARNING", level: "warning", fast: false, from: T0_S - 500, until: T0_S + 3600 }]);
    }
  });

  it("an open end wins", () => {
    for (const list of [[f("Flood Warning"), f("Flood Warning", { ends: null })], [f("Flood Warning", { ends: null }), f("Flood Warning")]]) {
      expect(map(...list)[0]!.until).toBe(0);
    }
  });

  it("an ended or cancelled copy takes no part", () => {
    const gone = f("Flood Warning", { ends: null }, [vtec("CAN", "KOKX", "FA", "W", 99)]);
    expect(map(gone, f("Flood Warning", {}, [vtec("CON", "KOKX", "FA", "W", 1)]))).toMatchObject([{ id: "KOKX.FA.W.0001", until: T0_S + 3600 }]);
  });

  it("fast warnings, warnings, watches, advisories", () => {
    expect(
      events(f("Wind Advisory", { severity: "Extreme" }), f("Flood Watch", { severity: "Extreme" }), f("Blizzard Warning", { severity: "Extreme" }), f("Snow Squall Warning", { severity: "Minor" })),
    ).toEqual(["SNOW SQUALL WARNING", "BLIZZARD WARNING", "FLOOD WATCH", "WIND ADVISORY"]);
  });

  it("then NWS severity (unknown = Minor), then from", () => {
    expect(
      events(
        f("A Warning", { severity: "Unknown", onset: iso(T0_S - 900) }),
        f("B Warning", { severity: "Minor", onset: iso(T0_S - 800) }),
        f("C Warning", { severity: "Severe" }),
        f("D Warning", { severity: "Extreme" }),
        f("E Warning", { severity: "Moderate", onset: iso(T0_S - 10) }),
        f("F Warning", { severity: "Moderate", onset: iso(T0_S - 20) }),
      ),
    ).toEqual(["D WARNING", "C WARNING", "F WARNING", "E WARNING", "A WARNING", "B WARNING"]);
  });

  it("currentAlerts: ended ones out first, then the limit of 3", () => {
    const list = map(f("Tornado Warning", { ends: iso(T0_S + 10) }), f("Flood Warning"), f("Flood Watch", { ends: null }), f("Wind Advisory"));
    expect(currentAlerts(list, T0_S).map((a) => a.event)).toEqual(["TORNADO WARNING", "FLOOD WARNING", "FLOOD WATCH"]);
    expect(currentAlerts(list, T0_S + 10).map((a) => a.event)).toEqual(["FLOOD WARNING", "FLOOD WATCH", "WIND ADVISORY"]);
    expect(currentAlerts(list, T0_S + 9999).map((a) => a.event)).toEqual(["FLOOD WATCH"]);
  });
});

describe("mapAlerts: captured alerts (2026-12-30)", () => {
  it("Eureka: two events", () => {
    expect(mapAlerts(eureka, T0_S).map((a) => [a.id, a.level, a.until])).toEqual([
      ["KEKA.WS.W.0008", "warning", at("2027-01-01T04:00:00-08:00")],
      ["KEKA.WW.Y.0009", "advisory", at("2026-12-31T08:00:00-08:00")],
    ]);
  });

  it("Bay Area: flash flood first, the highest number", () => {
    expect(mapAlerts(mtr, T0_S).map((a) => [a.id, a.fast])).toEqual([
      ["KMTR.FF.W.0011", true],
      ["KMTR.FA.W.0007", false],
    ]);
  });

  it("Los Angeles: the upgraded watch is out, the other merged", () => {
    expect(mapAlerts(lox, T0_S)).toEqual([
      { id: "KLOX.HW.A.0010", event: "HIGH WIND WATCH", level: "watch", fast: false, from: at("2026-12-31T21:00:00-08:00"), until: at("2027-01-02T09:00:00-08:00") },
    ]);
  });

  it("marine, surf, air and statements: nothing", () => {
    expect(mapAlerts(leftOut, T0_S)).toEqual([]);
  });
});

type Reply = { status?: number; body: unknown } | "hang" | "neterr";
let nws: Reply;
let calls: { url: string; headers: Record<string, string> }[];
let logged: unknown[][];
const PATH = "/v2/alerts?lat=40.80&lon=-124.16";

beforeEach(async () => {
  nws = { body: eureka };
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
      calls.push({ url: input, headers: init?.headers as Record<string, string> });
      const r = nws;
      if (r === "hang") {
        return new Promise<Response>((_, reject) => {
          init?.signal?.addEventListener("abort", () => reject(new DOMException("aborted", "AbortError")));
        });
      }
      if (r === "neterr") return Promise.reject(new TypeError(`failed: ${input}`));
      const text = typeof r.body === "string" ? r.body : JSON.stringify(r.body);
      return Promise.resolve(new Response(text, { status: r.status ?? 200 }));
    }),
  );
  _resetLocalMemory();
  for (const k of [alertsKey("40.80", "-124.16"), alertsKey("0.00", "1.00")]) await caches.default.delete(k);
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
const nothingLogged = () => expect(JSON.stringify(logged.map((a) => a.map(String)))).not.toMatch(/40\.8|124\.|KEKA|WARNING|Warning|Advisory|https?:/);

describe("GET /v2/alerts", () => {
  it("answers the contract, with CORS and the generic User-Agent", async () => {
    const r = await get(PATH);
    expect(r.status).toBe(200);
    expect(r.body).toEqual({ v: 1, ts: T0_S, poll: 120, at: T0_S, alerts: mapAlerts(eureka, T0_S) });
    expect(r.headers.get("access-control-allow-origin")).toBe("*");
    expect(calls.map((c) => c.url)).toEqual(["https://api.weather.gov/alerts/active?point=40.80,-124.16&status=actual&message_type=alert,update"]);
    expect(calls[0]!.headers["User-Agent"]).toBe("Mozilla/5.0 (compatible; sports-board-relay/0.1)");
    expect(logged).toEqual([]);
  });

  it.each(["", "?lat=40.8", "?lat=91&lon=0", "?lat=0&lon=-181", "?lat=x&lon=0"])("400 for '%s'", async (q) => {
    const r = await get(`/v2/alerts${q}`);
    expect(r.status).toBe(400);
    expect(typeof r.body.error).toBe("string");
    expect(r.headers.get("access-control-allow-origin")).toBe("*");
    expect(calls).toHaveLength(0);
  });

  it("the reply stays under 1 KB with the longest entries", async () => {
    nws = { body: { features: ["A", "B", "C", "D"].map((x) => f(`${x.repeat(60)} Advisory`)) } };
    const r = await get(PATH);
    expect(r.body.alerts).toHaveLength(3);
    expect(r.text.length).toBeLessThan(1024);
  });

  it("none is [], cached like any answer", async () => {
    nws = { body: { features: [] } };
    expect((await get(PATH)).body).toEqual({ v: 1, ts: T0_S, poll: 120, at: T0_S, alerts: [] });
    await get(PATH);
    expect(calls).toHaveLength(1);
  });

  it("outside NWS coverage (400 out of bounds): [], not a failure", async () => {
    nws = { status: 400, body: outOfBounds };
    const r = await get(PATH);
    expect(r.body).toEqual({ v: 1, ts: T0_S, poll: 120, at: T0_S, alerts: [] });
    expect(logged).toEqual([]);
    await get(PATH);
    expect(calls).toHaveLength(1);
  });

  it("fresh for 60 s: same at, new ts", async () => {
    await get(PATH);
    later(59);
    const r = await get(PATH);
    expect(r.body.at).toBe(T0_S);
    expect(r.body.ts).toBe(T0_S + 59);
    expect(calls).toHaveLength(1);
    later(1);
    expect((await get(PATH)).body.at).toBe(T0_S + 60);
    expect(calls).toHaveLength(2);
  });

  it("the Cache API copy works without memory, and holds only the mapped form", async () => {
    await get(PATH);
    const stored = await (await caches.default.match(alertsKey("40.80", "-124.16")))!.json();
    expect(stored).toEqual({ at: T0_S, alerts: mapAlerts(eureka, T0_S) });
    _resetLocalMemory();
    later(30);
    expect((await get(PATH)).body.at).toBe(T0_S);
    expect(calls).toHaveLength(1);
  });

  it("memory works alone", async () => {
    await get(PATH);
    await caches.default.delete(alertsKey("40.80", "-124.16"));
    await get(PATH);
    expect(calls).toHaveLength(1);
  });

  it.each<[string, Reply]>([
    ["HTTP 500", { status: 500, body: "boom" }],
    ["HTTP 502", { status: 502, body: "<html>" }],
    ["another 400", { status: 400, body: { detail: "bad something" } }],
    ["503 naming out of bounds", { status: 503, body: "out of bounds" }],
    ["bad JSON", { body: "<html>" }],
    ["an unexpected shape", { body: {} }],
    ["a network error", "neterr"],
  ])("source down (%s): last good up to 10 min, then null", async (_n, reply) => {
    await get(PATH);
    nws = reply;
    later(600);
    const last = await get(PATH);
    expect(last.status).toBe(200);
    expect(last.body).toEqual({ v: 1, ts: T0_S + 600, poll: 120, at: T0_S, alerts: mapAlerts(eureka, T0_S) });
    later(1);
    const gone = await get(PATH);
    expect(gone.status).toBe(200);
    expect(gone.body).toEqual({ v: 1, ts: T0_S + 601, poll: 120, at: 0, alerts: null });
    expect(gone.headers.get("access-control-allow-origin")).toBe("*");
    nothingLogged();
  });

  it("source down with nothing kept: not known", async () => {
    nws = "neterr";
    expect((await get(PATH)).body).toEqual({ v: 1, ts: T0_S, poll: 120, at: 0, alerts: null });
    nothingLogged();
  });

  it("gives up on a hanging source after 2.5 s", async () => {
    nws = "hang";
    const t = performance.now();
    expect((await get(PATH)).body.alerts).toBeNull();
    expect(performance.now() - t).toBeLessThan(3500);
    nothingLogged();
  });

  it("one that ended while cached is not returned, and the fourth moves up", async () => {
    nws = { body: { features: [f("Tornado Warning", { ends: iso(T0_S + 30) }), f("Flood Warning"), f("Flood Watch"), f("Wind Advisory", { ends: iso(T0_S + 300) })] } };
    expect((await get(PATH)).body.alerts.map((a: any) => a.event)).toEqual(["TORNADO WARNING", "FLOOD WARNING", "FLOOD WATCH"]);
    later(30);
    expect((await get(PATH)).body.alerts.map((a: any) => a.event)).toEqual(["FLOOD WARNING", "FLOOD WATCH", "WIND ADVISORY"]);
    nws = "neterr";
    later(330);
    expect((await get(PATH)).body.alerts.map((a: any) => a.event)).toEqual(["FLOOD WARNING", "FLOOD WATCH"]);
    expect(calls).toHaveLength(2);
    nothingLogged();
  });

  it("concurrent requests for one place all get an answer", async () => {
    const all = await Promise.all([get(PATH), get(PATH), get(PATH)]);
    expect(all.map((r) => r.body.at)).toEqual([T0_S, T0_S, T0_S]);
    expect(_alertsMemorySize()).toBe(1);
  });

  it("memory stays bounded, oldest out", async () => {
    for (let i = 0; i <= MEM_MAX_KEYS; i++) await get(`/v2/alerts?lat=${(i / 100).toFixed(2)}&lon=1`);
    expect(_alertsMemorySize()).toBe(MEM_MAX_KEYS);
    await caches.default.delete(alertsKey("0.00", "1.00"));
    const before = calls.length;
    await get("/v2/alerts?lat=0&lon=1");
    expect(calls).toHaveLength(before + 1);
  }, 30_000);

  it("is listed at /", async () => {
    expect((await get("/")).body.endpoints).toContain("/v2/alerts?lat=<lat>&lon=<lon>");
  });
});
