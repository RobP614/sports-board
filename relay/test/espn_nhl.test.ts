import { afterEach, describe, expect, it, vi } from "vitest";
import { emptyHockey } from "../src/board";
import { ESPN_NHL, fetchSabresEspn, mapSabresEspn } from "../src/espn_nhl";
import { oppBg } from "../src/teams";
import type { Json } from "../src/types";

import scoreboardRaw from "./fixtures/nhl-espn/scoreboard.json";
import liveRaw from "./fixtures/nhl-espn/scoreboard-LIVE-buf3.json";
import summary857 from "./fixtures/nhl-espn/summary-401892857.json";
import summaryFut876 from "./fixtures/nhl-espn/summary-FUT-401892876.json";

const s = (iso: string): number => Math.floor(Date.parse(iso) / 1000);
const clone = <T>(x: T): T => structuredClone(x);

// 401892857: BUF @ VAN, 2026-12-05T02:00Z (9 PM ET Dec 4), final 6-4 BUF (scoreboard of 2026-12-04).
// 401892876: BUF @ SEA, 2026-12-07T01:00Z (8 PM ET Dec 6), scheduled.
const AFTER_WIN = s("2026-12-05T06:00:00Z"); // 1 AM ET Dec 5
const IN_WIN_WINDOW = s("2026-12-05T04:45:00Z"); // 5 min after the end fallback (02:00Z + 2 h 40 min)
const LIVE_NOW = s("2026-12-05T03:15:00Z");

/** A one-event scoreboard built from a summary's header (same competition shape as the scoreboard). */
function scoreboardFromSummary(summary: Json): Json {
  const h = summary.header;
  return { events: [{ id: h.id, date: h.competitions[0].date, season: h.season, competitions: [h.competitions[0]] }] };
}

describe("mapSabresEspn", () => {
  it("espn_final", () => {
    const hdr = (summary857 as Json).header.competitions[0];
    const buf = hdr.competitors.find((c: Json) => c.team.abbreviation === "BUF");
    const van = hdr.competitors.find((c: Json) => c.team.abbreviation !== "BUF");
    const b = mapSabresEspn(clone(scoreboardRaw), IN_WIN_WINDOW);
    expect(b).toMatchObject({
      state: "post",
      src: "espn",
      detail: true,
      home: false,
      us: { score: Number(buf.score), rec: "13-11-5" },
      opp: { abbr: van.team.abbreviation, score: Number(van.score), bg: oppBg("nhl", "VAN") },
      fin: "",
      pp: null,
      so: null,
      event: { id: "401892857-final", type: "WIN", who: "" },
      endTs: s("2026-12-05T04:40:00Z"), // start + 2 h 40 min: the scoreboard has no end time
      next: null, // the scoreboard lists no future BUF game
      poll: 60, // in the win window
    });
    expect(b.us.score).toBe(6);
    expect(b.opp.score).toBe(4);
    // past the window: no WIN event, 900 s
    expect(mapSabresEspn(clone(scoreboardRaw), AFTER_WIN)).toMatchObject({ state: "post", event: null, poll: 900 });
  });

  it("espn_goal_id_synth", () => {
    const b = mapSabresEspn(clone(liveRaw), LIVE_NOW);
    expect(b).toMatchObject({ state: "in", src: "espn", per: "2ND", clock: "8:42", brk: false, pp: null, poll: 10 });
    expect(b.us.score).toBe(3);
    expect(b.event).toEqual({ id: "401892857-g3", type: "GOAL", who: "" });
    expect(b.event?.id.endsWith("-g3")).toBe(true);
  });

  it("live with BUF scoreless: no event", () => {
    const sb = clone(liveRaw) as Json;
    sb.events[0].competitions[0].competitors.find((c: Json) => c.team.abbreviation === "BUF").score = "0";
    expect(mapSabresEspn(sb, LIVE_NOW).event).toBeNull();
  });

  it("intermission, OT and shootout periods", () => {
    const sb = clone(liveRaw) as Json;
    const st = sb.events[0].competitions[0].status;
    st.type.name = "STATUS_END_PERIOD";
    st.displayClock = "0:00";
    expect(mapSabresEspn(sb, LIVE_NOW)).toMatchObject({ brk: true, per: "2ND", clock: "0:00" });
    st.type.name = "STATUS_IN_PROGRESS";
    st.period = 4;
    expect(mapSabresEspn(sb, LIVE_NOW).per).toBe("OT");
    st.period = 5;
    expect(mapSabresEspn(sb, LIVE_NOW).per).toBe("SO");
  });

  it("a final in OT / SO sets fin; a loss has no event", () => {
    const sb = clone(scoreboardRaw) as Json;
    const ev = sb.events.find((e: Json) => e.id === "401892857");
    ev.competitions[0].status.type.detail = "Final/OT";
    expect(mapSabresEspn(sb, AFTER_WIN).fin).toBe("OT");
    ev.competitions[0].status.type.detail = "Final/SO";
    expect(mapSabresEspn(sb, AFTER_WIN).fin).toBe("SO");
    ev.competitions[0].competitors.find((c: Json) => c.team.abbreviation === "VAN").score = "7";
    expect(mapSabresEspn(sb, AFTER_WIN).event).toBeNull();
  });

  it("a scheduled BUF game is the next card", () => {
    const b = mapSabresEspn(scoreboardFromSummary(clone(summaryFut876)), s("2026-12-06T15:00:00Z"));
    expect(b).toMatchObject({ state: "pre", src: "espn", home: false, opp: { abbr: "SEA" }, event: null, poll: 900 });
    expect(b.next).toEqual({ start: 1796605200, day: "SUN 12/6", time: "8:00 PM", home: false, abbr: "SEA", bg: oppBg("nhl", "SEA") });
  });

  it("ESPN abbreviations are normalized to the NHL ones (SJ -> SJS)", () => {
    const sb = clone(liveRaw) as Json;
    sb.events[0].competitions[0].competitors.find((c: Json) => c.team.abbreviation === "VAN").team.abbreviation = "SJ";
    expect(mapSabresEspn(sb, LIVE_NOW).opp).toMatchObject({ abbr: "SJS", bg: oppBg("nhl", "SJS") });
  });

  it("no BUF event, or yesterday's final after 6 AM ET -> none", () => {
    const sb = clone(scoreboardRaw) as Json;
    sb.events = sb.events.filter((e: Json) => e.id !== "401892857");
    expect(mapSabresEspn(sb, AFTER_WIN)).toEqual(emptyHockey("espn"));
    expect(mapSabresEspn(clone(scoreboardRaw), s("2026-12-05T15:00:00Z")).state).toBe("none");
  });

  it("garbage in -> none, never throws", () => {
    for (const x of [null, {}, { events: "x" }, { events: [null, 1, { competitions: [] }] }]) {
      expect(mapSabresEspn(x as Json, AFTER_WIN)).toEqual(emptyHockey("espn"));
    }
  });
});

describe("fetchSabresEspn", () => {
  afterEach(() => vi.unstubAllGlobals());

  function stub(respond: (url: string) => Response) {
    vi.stubGlobal("fetch", vi.fn((input: RequestInfo | URL) => Promise.resolve(respond(String(input)))));
  }

  it("maps the scoreboard", async () => {
    stub((url) => (url === ESPN_NHL.scoreboard ? Response.json(scoreboardRaw) : new Response("", { status: 404 })));
    expect(await fetchSabresEspn(AFTER_WIN)).toMatchObject({ state: "post", src: "espn" });
  });

  it("espn_nhl_requests_send_user_agent", async () => {
    const fn = vi.fn((input: RequestInfo | URL, _init?: RequestInit) =>
      Promise.resolve(String(input) === ESPN_NHL.scoreboard ? Response.json(scoreboardRaw) : new Response("", { status: 404 })),
    );
    vi.stubGlobal("fetch", fn);
    await fetchSabresEspn(AFTER_WIN);
    expect(fn.mock.calls.length).toBeGreaterThan(0);
    for (const [, init] of fn.mock.calls) {
      const h = new Headers(init?.headers);
      expect(h.get("user-agent")).toBe("Mozilla/5.0 (compatible; sports-board-relay/0.1)");
      expect(h.get("accept")).toBe("application/json");
    }
  });

  it("throws on 500, HTML or an unexpected shape", async () => {
    stub(() => new Response("boom", { status: 500 }));
    await expect(fetchSabresEspn(AFTER_WIN)).rejects.toThrow();
    stub(() => new Response("<html>oops</html>", { status: 200 }));
    await expect(fetchSabresEspn(AFTER_WIN)).rejects.toThrow();
    stub(() => Response.json({}));
    await expect(fetchSabresEspn(AFTER_WIN)).rejects.toThrow();
  });

  it("throws when the scoreboard has no BUF game (last-good keeps the next card)", async () => {
    const sb = clone(scoreboardRaw) as Json;
    sb.events = sb.events.filter((e: Json) => e.id !== "401892857");
    stub(() => Response.json(sb));
    await expect(fetchSabresEspn(AFTER_WIN)).rejects.toThrow(/no Sabres game/);
  });
});
