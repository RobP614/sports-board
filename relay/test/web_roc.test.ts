import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { etDay, etTime } from "../src/et";
import { AHL_IDS, AHL_NAMES } from "../src/teams";
import { AMERKS_URL, _resetWebCache, fetchRocWeb, mapRocWeb, parseAmerksGames } from "../src/web_roc";

import excerpt from "./fixtures/ahl/amerks-games-excerpt.html?raw";

const s = (iso: string): number => Math.floor(Date.parse(iso) / 1000);
const NOW = s("2026-12-05T11:00:00-05:00"); // capture time
const parsed = () => parseAmerksGames(excerpt, NOW);

describe("AHL_NAMES", () => {
  it("maps all 32 full names to known codes", () => {
    expect(Object.keys(AHL_NAMES)).toHaveLength(32);
    expect(new Set(Object.values(AHL_NAMES))).toEqual(new Set(Object.values(AHL_IDS)));
    expect(AHL_NAMES["Hartford Wolf Pack"]).toBe("HFD");
    expect(AHL_NAMES["Wilkes-Barre/Scranton Penguins"]).toBe("WBS");
  });
});

describe("parseAmerksGames (real excerpt, 2026-12-05)", () => {
  it("last game: Wed 12/2 at Cleveland, W 4-2, final", () => {
    const { last } = parsed();
    expect(last).toEqual({ startS: s("2026-12-02T19:00:00-05:00"), home: false, oppCode: "CLE", final: true, usGoals: 4, oppGoals: 2 });
  });

  it("upcoming: the next 5 with ET start times and home/away", () => {
    const { upcoming } = parsed();
    const g = (iso: string, home: boolean, oppCode: string) => ({ startS: s(iso), home, oppCode, final: false, usGoals: 0, oppGoals: 0 });
    expect(upcoming).toEqual([
      g("2026-12-05T17:05:00-05:00", true, "BEL"),
      g("2026-12-11T19:00:00-05:00", false, "HFD"),
      g("2026-12-12T18:05:00-05:00", false, "SPR"),
      g("2026-12-13T15:05:00-05:00", false, "PRO"),
      g("2026-12-16T19:05:00-05:00", true, "SYR"),
    ]);
  });

  it("is DST-correct (same markup read in October uses EDT)", () => {
    const oct = excerpt.replace("Sat, Dec 05 ", "Sat, Oct 03 ");
    // Dec 2 is earlier than Oct 3 only if the year differs; keep the last game out of it.
    const { upcoming } = parseAmerksGames(oct.replace(/Wed, Dec 02/, "Wed, Sep 30"), s("2026-10-01T12:00:00-04:00"));
    expect(upcoming[0].startS).toBe(s("2026-10-03T17:05:00-04:00"));
  });

  it("infers the next year across New Year", () => {
    const jan = excerpt.replace("Wed, Dec 16 ", "Sat, Jan 02 ");
    const { upcoming } = parseAmerksGames(jan, NOW);
    expect(upcoming[4].startS).toBe(s("2027-01-02T19:05:00-05:00"));
  });

  it("throws when the games list is removed", () => {
    const start = excerpt.indexOf('<div class="upcoming_games');
    expect(start).toBeGreaterThan(0);
    const noList = excerpt.slice(0, start) + "</div></li>";
    expect(() => parseAmerksGames(noList, NOW)).toThrow();
  });

  it("throws without the widget at all", () => {
    expect(() => parseAmerksGames("<html><body>Schedule coming soon</body></html>", NOW)).toThrow();
  });

  it("throws on an unknown opponent name", () => {
    expect(() => parseAmerksGames(excerpt.replace('alt="Hartford Wolf Pack"', 'alt="Hartford Whalers"'), NOW)).toThrow(/opponent/);
  });

  it("throws on an unparseable time", () => {
    expect(() => parseAmerksGames(excerpt.replace(" 7:00PM ", " TBD "), NOW)).toThrow();
  });

  it("throws on a weekday that does not match the date", () => {
    expect(() => parseAmerksGames(excerpt.replace("Fri, Dec 11 ", "Mon, Dec 11 "), NOW)).toThrow();
  });

  it("throws on a missing Home/Away label", () => {
    const changed = excerpt.replace(/>\s*Away\s*</, ">Visiting<");
    expect(changed).not.toBe(excerpt);
    expect(() => parseAmerksGames(changed, NOW)).toThrow();
  });

  it("throws when the last game has no Amerks side", () => {
    expect(() => parseAmerksGames(excerpt.replace('alt="Rochester Americans"', 'alt="Syracuse Crunch"'), NOW)).toThrow();
  });

  it("throws when upcoming games are out of order", () => {
    expect(() => parseAmerksGames(excerpt.replace("Sat, Dec 12 ", "Thu, Dec 10 "), NOW)).toThrow(/order/);
  });

  it("a last game without the F mark is not final", () => {
    const { last } = parseAmerksGames(excerpt.replace('<div class="abbr">F</div>', '<div class="abbr">3rd</div>'), NOW);
    expect(last?.final).toBe(false);
  });
});

describe("mapRocWeb", () => {
  it("2026-12-05 18:00 ET (home game started 17:05): at-game, detail false, home", () => {
    const now = s("2026-12-05T18:00:00-05:00");
    const b = mapRocWeb(parseAmerksGames(excerpt, now), now);
    expect(b).toMatchObject({ state: "in", detail: false, home: true, src: "web", us: { score: 0, rec: "" }, opp: { abbr: "BEL", score: 0 }, event: null, fin: "" });
    expect(b.opp.bg).toMatch(/^[0-9A-F]{6}$/);
    expect(b.next).toMatchObject({ start: s("2026-12-11T19:00:00-05:00"), home: false, abbr: "HFD" });
    expect(b.poll).toBe(300); // rocPoll: home, in
  });

  it("capture time (11:00 ET, Dec 5): last night's window has passed -> pre for tonight; next is the game itself", () => {
    const b = mapRocWeb(parsed(), NOW);
    const start = s("2026-12-05T17:05:00-05:00");
    expect(b).toMatchObject({ state: "pre", detail: false, home: true, opp: { abbr: "BEL" }, src: "web" });
    expect(b.next).toEqual({ start, day: etDay(start), time: etTime(start), home: true, abbr: "BEL", bg: b.opp.bg });
    expect(b.next?.time).toBe("5:05 PM");
    expect(b.poll).toBe(900); // more than 3 h before the start
  });

  it("within 3 h of the start polls at 60 s", () => {
    const now = s("2026-12-05T15:00:00-05:00");
    expect(mapRocWeb(parseAmerksGames(excerpt, now), now).poll).toBe(60);
  });

  it("last game final, before 06:00 ET the next morning -> post with scores, no event", () => {
    const now = s("2026-12-03T01:30:00-05:00");
    const b = mapRocWeb(parseAmerksGames(excerpt, now), now);
    expect(b).toMatchObject({ state: "post", detail: false, home: false, us: { score: 4, rec: "" }, opp: { abbr: "CLE", score: 2 }, event: null, fin: "", src: "web" });
    expect(b.next).toMatchObject({ abbr: "BEL", home: true, start: s("2026-12-05T17:05:00-05:00") });
    expect(b.poll).toBe(900);
  });

  it("after 06:00 ET the post window closes", () => {
    const now = s("2026-12-03T06:00:00-05:00");
    expect(mapRocWeb(parseAmerksGames(excerpt, now), now).state).toBe("pre");
  });

  it("an away game in progress is still detail:false, and polls no faster than 60 s (rocPoll would say 20)", () => {
    const now = s("2026-12-11T19:30:00-05:00");
    const p = parseAmerksGames(excerpt, now);
    const b = mapRocWeb({ last: null, upcoming: p.upcoming.slice(1) }, now);
    expect(b).toMatchObject({ state: "in", detail: false, home: false, opp: { abbr: "HFD" } });
    expect(b.next).toMatchObject({ abbr: "SPR" });
    expect(b.poll).toBe(60);
  });

  it("a listed game 3 h past its start is skipped (the site has not moved it yet)", () => {
    const now = s("2026-12-05T20:05:00-05:00");
    const b = mapRocWeb(parseAmerksGames(excerpt, now), now);
    expect(b).toMatchObject({ state: "pre", opp: { abbr: "HFD" }, home: false });
  });

  it("nothing listed -> none", () => {
    expect(mapRocWeb({ last: null, upcoming: [] }, NOW)).toMatchObject({ state: "none", src: "web", poll: 21600 });
  });
});

describe("fetchRocWeb", () => {
  let calls: string[];
  let body: string | null;
  let status: number;

  beforeEach(() => {
    _resetWebCache();
    calls = [];
    body = excerpt;
    status = 200;
    vi.stubGlobal(
      "fetch",
      vi.fn(async (input: RequestInfo | URL, init?: RequestInit) => {
        const url = typeof input === "string" ? input : input instanceof URL ? input.href : input.url;
        calls.push(url);
        const ua = new Headers(init?.headers).get("user-agent") ?? "";
        expect(ua).toMatch(/sports-board-relay/);
        return new Response(body ?? "", { status });
      }),
    );
  });
  afterEach(() => {
    vi.unstubAllGlobals();
    vi.useRealTimers();
  });

  it("fetches amerks.com/games and maps it", async () => {
    const b = await fetchRocWeb(NOW);
    expect(calls).toEqual([AMERKS_URL]);
    expect(AMERKS_URL).toBe("https://www.amerks.com/games");
    expect(b).toMatchObject({ state: "pre", src: "web", opp: { abbr: "BEL" } });
  });

  it("times out at 1300 ms (HockeyTech 1600 + amerks.com 1300 < the 3 s block deadline)", async () => {
    vi.useFakeTimers({ toFake: ["setTimeout", "clearTimeout"] });
    vi.stubGlobal(
      "fetch",
      vi.fn(
        (_i: RequestInfo | URL, init?: RequestInit) =>
          new Promise<Response>((_, reject) => init?.signal?.addEventListener("abort", () => reject(new Error("aborted")))),
      ),
    );
    let err: Error | null = null;
    const p = fetchRocWeb(NOW).catch((e: Error) => (err = e));
    await vi.advanceTimersByTimeAsync(1299);
    expect(err).toBeNull();
    await vi.advanceTimersByTimeAsync(1);
    await p;
    expect(err!.message).toBe("amerks.com: timeout");
  });

  it("caches for 60 min normally", async () => {
    await fetchRocWeb(NOW);
    await fetchRocWeb(NOW + 3599);
    expect(calls).toHaveLength(1);
    await fetchRocWeb(NOW + 3600);
    expect(calls).toHaveLength(2);
  });

  it("caches for 10 min from start+2 h to start+4 h", async () => {
    const t = s("2026-12-05T19:10:00-05:00"); // 17:05 start + 2 h 5 min
    await fetchRocWeb(t);
    await fetchRocWeb(t + 599);
    expect(calls).toHaveLength(1);
    await fetchRocWeb(t + 600);
    expect(calls).toHaveLength(2);
  });

  it("F1. a first load that never settles does not block a later fetchRocWeb", async () => {
    const inner = globalThis.fetch;
    let n = 0;
    vi.stubGlobal(
      "fetch",
      vi.fn((input: RequestInfo | URL, init?: RequestInit) => {
        n++;
        if (n === 1) return new Promise<Response>(() => undefined); // never settles, abort or not
        return inner(input, init);
      }),
    );
    void fetchRocWeb(NOW).catch(() => undefined);
    const t0 = Date.now();
    const got = await Promise.race([
      fetchRocWeb(NOW).then(
        (b) => b.src,
        (e: Error) => `rejected: ${e.message}`,
      ),
      new Promise<string>((r) => setTimeout(() => r("blocked"), 2000)),
    ]);
    expect(got).toBe("web");
    expect(Date.now() - t0).toBeLessThan(1300);
    expect(calls).toEqual([AMERKS_URL]);
  });

  it("F1b. a fetch that ignores the abort signal still times out at 1300 ms", async () => {
    vi.stubGlobal("fetch", vi.fn(() => new Promise<Response>(() => undefined)));
    const t0 = Date.now();
    await expect(fetchRocWeb(NOW)).rejects.toThrow(/^amerks\.com: timeout$/);
    expect(Date.now() - t0).toBeLessThan(1700);
  });

  it("F8. each real request logs 'web call'; cache hits log nothing", async () => {
    const log = vi.spyOn(console, "log");
    await fetchRocWeb(NOW);
    await fetchRocWeb(NOW + 60);
    expect(log.mock.calls).toEqual([["web call"]]);
    log.mockRestore();
  });

  it("HTTP error and unparseable page throw and are not cached", async () => {
    status = 503;
    await expect(fetchRocWeb(NOW)).rejects.toThrow(/amerks\.com: http 503/);
    status = 200;
    body = "<html>maintenance</html>";
    await expect(fetchRocWeb(NOW + 60)).rejects.toThrow();
    body = excerpt;
    await expect(fetchRocWeb(NOW + 120)).resolves.toMatchObject({ src: "web" });
    expect(calls).toHaveLength(3);
  });

  it("C. a failure backs off 60 s without a request", async () => {
    status = 503;
    await expect(fetchRocWeb(NOW)).rejects.toThrow(/^amerks\.com: http 503$/);
    status = 200;
    await expect(fetchRocWeb(NOW + 20)).rejects.toThrow(/^amerks\.com: backing off$/);
    await expect(fetchRocWeb(NOW + 59)).rejects.toThrow(/^amerks\.com: backing off$/);
    expect(calls).toHaveLength(1);
    await expect(fetchRocWeb(NOW + 60)).resolves.toMatchObject({ src: "web" });
    expect(calls).toHaveLength(2);
  });
});
