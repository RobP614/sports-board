import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { NHL, _resetNhlMemo, fetchSabres, mapSabres, pickGames, ppFromSituation } from "../src/nhl";
import { oppBg } from "../src/teams";
import type { Json } from "../src/types";

import scheduleRaw from "./fixtures/nhl/club-schedule-season-BUF.json";
import landing441Raw from "./fixtures/nhl/landing-2026020441.json";
import landing462Raw from "./fixtures/nhl/landing-2026020462.json";
import landingFut481Raw from "./fixtures/nhl/landing-FUT-2026020481.json";
// Copy of the live capture 20261207T012741Z-landing.json: BUF @ SEA, 1st period, SEA on a 5-on-4 power play (2:00 left), SOG SEA 3, BUF 7.
import landingPp481Raw from "./fixtures/nhl/sog-pp/landing-LIVE-481-pp.json";
import standingsRaw from "./fixtures/nhl/standings-now.json";
// Real captures of BUF @ SEA (2026020481, 2026-12-06); see fixtures/nhl/live/README.md. BUF is the away team.
import cap010734 from "./fixtures/nhl/live/20261207T010734Z-landing.json";
import cap011135 from "./fixtures/nhl/live/20261207T011135Z-landing.json";
import cap012741 from "./fixtures/nhl/live/20261207T012741Z-landing.json";
import cap013243 from "./fixtures/nhl/live/20261207T013243Z-landing.json";
import cap013444 from "./fixtures/nhl/live/20261207T013444Z-landing.json";
import cap013745 from "./fixtures/nhl/live/20261207T013745Z-landing.json";
import cap023407 from "./fixtures/nhl/live/20261207T023407Z-landing.json";
import cap024913 from "./fixtures/nhl/live/20261207T024913Z-landing.json";
import cap033933 from "./fixtures/nhl/live/20261207T033933Z-landing.json";
import capFinal from "./fixtures/nhl/live/20261207T034134Z-landing.json";
import capOff from "./fixtures/nhl/live/20261207T040945Z-landing.json";
// Real live and intermission states, replacing the hand-edited 462 copies: the minute after BUF's first goal (3rd, 17:45, BUF 1-3)
// and the 2nd intermission (BUF 0-3).
import landingLiveRaw from "./fixtures/nhl/live/20261207T031022Z-landing.json";
import landingIntRaw from "./fixtures/nhl/live/20261207T024913Z-landing.json";

const s = (iso: string): number => Math.floor(Date.parse(iso) / 1000);
const clone = <T>(x: T): T => structuredClone(x);
const schedule = (): Json => clone(scheduleRaw);
/** Schedule with one game's gameState overridden (e.g. to LIVE while its landing says LIVE). */
function scheduleWith(id: number, patch: Record<string, unknown>): Json {
  const sc = schedule();
  const g = sc.games.find((x: Json) => x.id === id);
  Object.assign(g, patch);
  return sc;
}
const HEX = /^[0-9A-F]{6}$/;

// 462: BUF @ VAN, 2026-12-05T02:00Z (9 PM ET Dec 4), final 6-4 BUF.
// 441: BUF @ EDM, 2026-12-02T01:00Z (8 PM ET Dec 1), lost 2-3 in a shootout.
// 481: BUF @ SEA, 2026-12-07T01:00Z (8 PM ET Dec 6).
const LIVE_NOW = s("2026-12-05T03:15:00Z"); // 10:15 PM ET Dec 4, mid second period
const NOW481 = s("2026-12-07T03:10:30Z"); // 10:10 PM ET Dec 6, 3rd period of 481 (the capture minute of landingLiveRaw)
const live481 = (): Json => scheduleWith(2026020481, { gameState: "LIVE" });

describe("pickGames", () => {
  it("finished game today is current; next skips it", () => {
    const { current, next } = pickGames(schedule(), s("2026-12-05T06:00:00Z"));
    expect(current?.id).toBe(2026020462);
    expect(next?.id).toBe(2026020481);
  });

  it("no current game on an idle morning", () => {
    const { current, next } = pickGames(schedule(), s("2026-12-06T15:00:00Z"));
    expect(current).toBeNull();
    expect(next?.id).toBe(2026020481);
  });
});

describe("mapSabres", () => {
  it("future_game_is_next", () => {
    const b = mapSabres(schedule(), landingFut481Raw, standingsRaw, s("2026-12-06T15:00:00Z"));
    expect(b.state).toBe("pre");
    expect(b.src).toBe("nhl");
    expect(b.next).toEqual({ start: 1796605200, day: "SUN 12/6", time: "8:00 PM", home: false, abbr: "SEA", bg: oppBg("nhl", "SEA") });
    expect(b.next?.bg).toMatch(HEX);
    expect(b.event).toBeNull();
    expect(b.pp).toBeNull();
    expect(b.poll).toBe(900); // start is 10 h away
  });

  it("final_win_462", () => {
    // 5 min after the end fallback (start 02:00Z + 2 h 40 min = 04:40Z): the first WIN id, polled every minute.
    const b = mapSabres(schedule(), landing462Raw, standingsRaw, s("2026-12-05T04:45:00Z"));
    expect(b).toMatchObject({
      state: "post",
      detail: true,
      home: false,
      us: { score: 6 },
      opp: { abbr: "VAN", score: 4, bg: oppBg("nhl", "VAN") },
      fin: "",
      per: "",
      clock: "",
      brk: false,
      so: null,
      pp: null,
      event: { id: "2026020462-final", type: "WIN", who: "" },
      endTs: s("2026-12-05T04:40:00Z"),
      poll: 60,
      src: "nhl",
    });
    expect(b.next?.abbr).toBe("SEA");
    // 1 AM ET, past the 45 min win window: still the final, no WIN event, back to the 900 s post poll.
    const later = mapSabres(schedule(), landing462Raw, standingsRaw, s("2026-12-05T06:00:00Z"));
    expect(later).toMatchObject({ state: "post", event: null, endTs: s("2026-12-05T04:40:00Z"), poll: 900 });
  });

  it("shootout_loss_441", () => {
    const now = s("2026-12-02T06:00:00Z"); // 1 AM ET Dec 2, about 2 h after the shootout ended
    const b = mapSabres(schedule(), landing441Raw, standingsRaw, now);
    expect(b).toMatchObject({ state: "post", fin: "SO", us: { score: 2 }, opp: { abbr: "EDM", score: 3 }, event: null });
    expect(b.so).toEqual({ us: 0, opp: 2 });
  });

  it("live_goal_event", () => {
    // Real capture, 3rd period 17:45: BUF 1-3 SEA, the last BUF goal listed is J. Quinn, eventId 823 (3rd, 02:15).
    const b = mapSabres(live481(), landingLiveRaw, standingsRaw, NOW481);
    expect(b).toMatchObject({
      state: "in",
      detail: true,
      home: false,
      us: { score: 1 },
      opp: { abbr: "SEA", score: 3, bg: oppBg("nhl", "SEA") },
      per: "3RD",
      clock: "17:45",
      brk: false,
      fin: "",
      so: null,
      pp: null,
      event: { id: "2026020481-823", type: "GOAL", who: "QUINN" },
      poll: 10,
    });
  });

  it("live: landing state wins over a schedule still saying FUT after puck drop", () => {
    const b = mapSabres(schedule(), landingLiveRaw, standingsRaw, NOW481);
    expect(b.state).toBe("in");
    expect(b.event?.id).toBe("2026020481-823");
  });

  it("intermission", () => {
    // The break clock counts down the intermission (16:19 left), and the period number is still the one that ended.
    const b = mapSabres(live481(), landingIntRaw, standingsRaw, NOW481);
    expect(b).toMatchObject({ state: "in", per: "2ND", brk: true, clock: "16:19", us: { score: 0 }, opp: { abbr: "SEA", score: 3 } });
  });

  it("goal events: list order within a period, never a shootout goal", () => {
    // 462 final period 3 lists 780 BUF, 829 VAN, 502 BUF: eventIds are not monotonic, list order is.
    const live = clone(landing462Raw) as Json;
    live.gameState = "LIVE";
    const b = mapSabres(scheduleWith(2026020462, { gameState: "LIVE" }), live, standingsRaw, LIVE_NOW);
    expect(b.event).toEqual({ id: "2026020462-502", type: "GOAL", who: "BENSON" });

    // 441 in the shootout: BUF's latest regulation goal (Norris, 508), not an SO entry.
    const so = clone(landing441Raw) as Json;
    so.gameState = "LIVE";
    so.summary.scoring[4].goals.push({ ...so.summary.scoring[4].goals[0], eventId: 999, teamAbbrev: { default: "BUF" }, name: { default: "T. Thompson" } });
    const b2 = mapSabres(scheduleWith(2026020441, { gameState: "LIVE" }), so, standingsRaw, s("2026-12-02T03:30:00Z"));
    expect(b2.per).toBe("SO");
    expect(b2.event).toEqual({ id: "2026020441-508", type: "GOAL", who: "NORRIS" });
  });

  it("post_until_6am_et", () => {
    // 462 started 9 PM ET Dec 4. 05:59 EST Dec 5 = 10:59Z.
    const before = mapSabres(schedule(), landing462Raw, standingsRaw, s("2026-12-05T10:59:00Z"));
    expect(before.state).toBe("post");
    expect(before.opp.abbr).toBe("VAN");
    const after = mapSabres(schedule(), null, standingsRaw, s("2026-12-05T11:01:00Z"));
    expect(after.state).toBe("pre");
    expect(after.next).toMatchObject({ start: 1796605200, abbr: "SEA" });
    expect(after.event).toBeNull();
  });

  it("started game still FUT in the schedule stays current (pre, 60 s), not the following game", () => {
    const b = mapSabres(scheduleWith(2026020462, { gameState: "FUT" }), null, null, LIVE_NOW);
    expect(b).toMatchObject({ state: "pre", opp: { abbr: "VAN" }, poll: 60, next: { abbr: "VAN", start: s("2026-12-05T02:00:00Z"), home: false } });
    expect(pickGames(scheduleWith(2026020462, { gameState: "FUT" }), LIVE_NOW).current?.id).toBe(2026020462);
  });

  it("schedule-PRE game past its start is current and next (delayed puck drop)", () => {
    const sc = scheduleWith(2026020462, { gameState: "PRE" });
    const { current, next } = pickGames(sc, LIVE_NOW);
    expect(current?.id).toBe(2026020462);
    expect(next?.id).toBe(2026020462);
    const b = mapSabres(sc, null, null, LIVE_NOW);
    expect(b).toMatchObject({ state: "pre", opp: { abbr: "VAN" }, poll: 60, next: { abbr: "VAN", day: "FRI 12/4", time: "9:00 PM" } });
  });

  it("PRE game before its start is current and next", () => {
    const now = s("2026-12-05T01:40:00Z");
    const { current, next } = pickGames(scheduleWith(2026020462, { gameState: "PRE" }), now);
    expect(current?.id).toBe(2026020462);
    expect(next?.id).toBe(2026020462);
  });

  it("skips_postponed_next", () => {
    const sc = scheduleWith(2026020481, { gameScheduleState: "PPD" });
    const b = mapSabres(sc, null, standingsRaw, s("2026-12-06T15:00:00Z"));
    expect(b.next).toMatchObject({ abbr: "EDM", home: true, start: s("2026-12-11T00:00:00Z") });
  });

  it("record_from_standings", () => {
    const b = mapSabres(schedule(), landing462Raw, standingsRaw, s("2026-12-05T06:00:00Z"));
    expect(b.us.rec).toMatch(/^\d+-\d+-\d+$/);
    expect(b.us.rec).toBe("13-11-5");
    expect(mapSabres(schedule(), landing462Raw, null, s("2026-12-05T06:00:00Z")).us.rec).toBe("");
  });

  it("post without landing falls back to the schedule entry", () => {
    const b = mapSabres(schedule(), null, null, s("2026-12-02T06:00:00Z"));
    expect(b).toMatchObject({ state: "post", fin: "SO", us: { score: 2 }, opp: { abbr: "EDM", score: 3 }, event: null, so: null });
  });

  it("landing for another game is ignored", () => {
    const b = mapSabres(schedule(), landing441Raw, null, s("2026-12-05T06:00:00Z"));
    expect(b).toMatchObject({ state: "post", us: { score: 6 }, opp: { abbr: "VAN", score: 4 }, fin: "" });
  });

  it("pre within 3 h polls 60 s; no games at all is none", () => {
    expect(mapSabres(schedule(), null, null, s("2026-12-06T23:30:00Z")).poll).toBe(60);
    const empty = mapSabres({ games: [] }, null, null, LIVE_NOW);
    expect(empty).toMatchObject({ state: "none", detail: false, next: null, poll: 21600, src: "nhl" });
  });
});

describe("ppFromSituation", () => {
  const sit = (situationCode: string, timeRemaining?: string): Json => ({ situationCode, ...(timeRemaining === undefined ? {} : { timeRemaining }) });

  it("real capture: BUF away, SEA on the PP with 2:00 left", () => {
    const real = { situationCode: "1451", timeRemaining: "02:00", homeTeam: { strength: 5 }, awayTeam: { strength: 4 } };
    expect(ppFromSituation(real, false)).toEqual({ side: "opp", clock: "2:00" });
    expect(ppFromSituation(real, true)).toEqual({ side: "us", clock: "2:00" });
  });

  it("the side with more skaters has it (5v3, 4v5)", () => {
    expect(ppFromSituation(sit("1351", "01:10"), false)).toEqual({ side: "opp", clock: "1:10" });
    expect(ppFromSituation(sit("1541", "01:10"), false)).toEqual({ side: "us", clock: "1:10" });
  });

  it("4-on-4 and 5-on-5 are not a power play", () => {
    expect(ppFromSituation(sit("1441", "01:00"), false)).toBeNull();
    expect(ppFromSituation(sit("1551", "01:00"), true)).toBeNull();
  });

  it("a pulled goalie (6v5 either way) is not a power play", () => {
    expect(ppFromSituation(sit("0651", "01:00"), false)).toBeNull();
    expect(ppFromSituation(sit("1560", "01:00"), false)).toBeNull();
    expect(ppFromSituation(sit("0651", "01:00"), true)).toBeNull();
    expect(ppFromSituation(sit("1560", "01:00"), true)).toBeNull();
  });

  it("clock: leading zero dropped, empty when absent", () => {
    expect(ppFromSituation(sit("1451", "00:45"), true)).toEqual({ side: "us", clock: "0:45" });
    expect(ppFromSituation(sit("1451"), true)).toEqual({ side: "us", clock: "" });
  });

  it("no situation: null", () => {
    expect(ppFromSituation(undefined, false)).toBeNull();
    expect(ppFromSituation({}, false)).toBeNull();
    expect(ppFromSituation({ situationCode: 1451 }, false)).toBeNull();
    expect(ppFromSituation({ situationCode: "abc" }, false)).toBeNull();
  });
});

describe("mapSabres pp from the real capture (landing.situation)", () => {
  const NOW = s("2026-12-07T01:30:00Z");
  const live = (landing: Json): ReturnType<typeof mapSabres> =>
    mapSabres(scheduleWith(2026020481, { gameState: "LIVE" }), landing, standingsRaw, NOW);

  it("pp_us: BUF (away) 5-on-4, 2:00 left (1st, 7:08) and 1:06 left (2nd, 6:29)", () => {
    expect(cap013444.situation).toMatchObject({ situationCode: "1541", timeRemaining: "02:00" });
    expect(live(cap013444).pp).toEqual({ side: "us", clock: "2:00" });
    expect(live(cap023407).pp).toEqual({ side: "us", clock: "1:06" });
  });

  it("pp_opp: SEA (home) 5-on-4, 2:00 left", () => {
    expect(live(cap012741).pp).toEqual({ side: "opp", clock: "2:00" });
  });

  it("pp_even: even strength has no situation at all -> null (also puck drop)", () => {
    expect(cap011135).not.toHaveProperty("situation");
    expect(live(cap011135)).toMatchObject({ state: "in", per: "1ST", clock: "18:21", pp: null });
    expect(live(cap010734).pp).toBeNull();
  });

  it("a power play whose situation has no timeRemaining: side known, clock empty (both sides)", () => {
    expect(cap013243.situation).not.toHaveProperty("timeRemaining");
    expect(live(cap013243).pp).toEqual({ side: "opp", clock: "" });
    expect(cap013745.situation).not.toHaveProperty("timeRemaining");
    expect(live(cap013745).pp).toEqual({ side: "us", clock: "" });
  });

  it("the pulled BUF goalie at the end (0651, EN) is not a power play; sog still set", () => {
    const b = live(cap033933);
    expect(cap033933.situation.situationCode).toBe("0651");
    expect(b).toMatchObject({ state: "in", pp: null });
    expect(b.sog).toEqual({ us: cap033933.awayTeam.sog, opp: cap033933.homeTeam.sog });
  });

  it("the 2nd intermission landing still carries SEA's power play, but pp is not read between periods", () => {
    expect(cap024913.situation).toMatchObject({ situationCode: "1451", timeRemaining: "00:31" });
    expect(live(cap024913)).toMatchObject({ state: "in", brk: true, per: "2ND", pp: null });
  });
});

describe("mapSabres pp and sog", () => {
  const NOW = s("2026-12-07T01:27:41Z");
  const sched481 = (): Json => scheduleWith(2026020481, { gameState: "LIVE" });

  it("live capture: SEA on the power play, shots BUF 7 SEA 3", () => {
    const b = mapSabres(sched481(), landingPp481Raw, standingsRaw, NOW);
    expect(b).toMatchObject({ state: "in", home: false, per: "1ST", brk: false });
    expect(b.pp).toEqual({ side: "opp", clock: "2:00" });
    expect(b.sog).toEqual({ us: landingPp481Raw.awayTeam.sog, opp: landingPp481Raw.homeTeam.sog });
    expect(b.sog).toEqual({ us: 7, opp: 3 });
  });

  it("intermission: pp null (the situation would be stale), sog kept for the intermission screen", () => {
    // The real 2nd-intermission landing still carries SEA's power play (1451, 0:31): it must not show.
    const int = landingIntRaw as Json;
    expect(int.situation.situationCode).toBe("1451");
    const b = mapSabres(live481(), int, standingsRaw, NOW481);
    expect(b).toMatchObject({ state: "in", brk: true });
    expect(b.pp).toBeNull();
    expect(b.sog).not.toBeNull();
    const inter481 = clone(landingPp481Raw) as Json;
    inter481.clock.inIntermission = true;
    const b2 = mapSabres(sched481(), inter481, standingsRaw, NOW);
    expect(b2.pp).toBeNull();
    // BUF is the away team in 481.
    expect(b2.sog).toEqual({ us: inter481.awayTeam.sog, opp: inter481.homeTeam.sog });
  });

  it("a landing for a different game: pp and sog null", () => {
    const b = mapSabres(scheduleWith(2026020462, { gameState: "LIVE" }), landingPp481Raw, standingsRaw, LIVE_NOW);
    expect(b.pp).toBeNull();
    expect(b.sog).toBeNull();
  });

  it("no landing and pre: pp and sog null", () => {
    expect(mapSabres(sched481(), null, standingsRaw, NOW)).toMatchObject({ pp: null, sog: null });
    expect(mapSabres(scheduleWith(2026020481, { gameState: "FUT" }), null, null, NOW)).toMatchObject({ pp: null, sog: null });
  });

  it("OVER (the minutes between the horn and FINAL) is post: the win shows at once, not the next game", () => {
    // 2026-12-22 BUF @ PIT: the landing said OVER after the horn, the relay sent the next game (pre, poll 900 s), and
    // the board first saw the win at the r1 replay, 25 min late. 462: BUF won 6-4 at VAN.
    const END = s("2026-12-05T04:25:00Z"); // before the start + 2 h 40 min estimate, so endTs is now
    const over = clone(landing462Raw) as Json;
    over.gameState = "OVER";
    const sc = scheduleWith(2026020462, { gameState: "OVER" });
    expect(pickGames(sc, END).current?.id).toBe(2026020462);
    const b = mapSabres(sc, over, standingsRaw, END);
    expect(b).toMatchObject({ state: "post", us: { score: 6 }, opp: { score: 4 }, endTs: END, poll: 60 });
    expect(b.event).toEqual({ id: "2026020462-final", type: "WIN", who: "" });
  });

  it("post: final shots from the current game's landing (FINAL and OFF captures), pp null", () => {
    // Real 481 captures: FINAL at the horn (BUF 37, SEA 22) and OFF 28 min later (BUF 38 after the stat review).
    const AFTER = s("2026-12-07T04:10:00Z");
    expect(capFinal.gameState).toBe("FINAL");
    expect(capOff.gameState).toBe("OFF");
    const fin = mapSabres(scheduleWith(2026020481, { gameState: "FINAL" }), capFinal, standingsRaw, AFTER);
    expect(fin).toMatchObject({ state: "post", home: false, us: { score: 3 }, opp: { score: 5 }, pp: null });
    expect(fin.sog).toEqual({ us: capFinal.awayTeam.sog, opp: capFinal.homeTeam.sog });
    expect(fin.sog).toEqual({ us: 37, opp: 22 });
    const off = mapSabres(scheduleWith(2026020481, { gameState: "OFF" }), capOff, standingsRaw, AFTER);
    expect(off.sog).toEqual({ us: 38, opp: 22 });
    // 462 (BUF @ VAN, OFF): BUF away, 19 shots to 25.
    expect(mapSabres(schedule(), landing462Raw, standingsRaw, s("2026-12-05T06:00:00Z"))).toMatchObject({
      state: "post",
      pp: null,
      sog: { us: 19, opp: 25 },
    });
    // A finished game without its landing, or with another game's, has no shots.
    expect(mapSabres(scheduleWith(2026020481, { gameState: "OFF" }), null, standingsRaw, AFTER).sog).toBeNull();
    expect(mapSabres(scheduleWith(2026020481, { gameState: "OFF" }), landing462Raw, standingsRaw, AFTER).sog).toBeNull();
    // Missing shots in the final landing: null, never 0.
    const noSog = clone(capOff) as Json;
    delete noSog.homeTeam.sog;
    expect(mapSabres(scheduleWith(2026020481, { gameState: "OFF" }), noSog, standingsRaw, AFTER).sog).toBeNull();
  });

  it("pulled goalie and 4-on-4 in a live landing: pp null, sog still set", () => {
    for (const code of ["0651", "1560", "1441"]) {
      const l = clone(landingPp481Raw) as Json;
      l.situation.situationCode = code;
      const b = mapSabres(sched481(), l, standingsRaw, NOW);
      expect(b.pp).toBeNull();
      expect(b.sog).toEqual({ us: 7, opp: 3 });
    }
  });

  it("our power play: BUF away with more skaters is side us", () => {
    const l = clone(landingPp481Raw) as Json;
    l.situation.situationCode = "1541";
    expect(mapSabres(sched481(), l, standingsRaw, NOW).pp).toEqual({ side: "us", clock: "2:00" });
  });

  it("shots missing or not numbers: sog null, never 0-0", () => {
    const l = clone(landingPp481Raw) as Json;
    delete l.homeTeam.sog;
    expect(mapSabres(sched481(), l, standingsRaw, NOW).sog).toBeNull();
    l.homeTeam.sog = "";
    expect(mapSabres(sched481(), l, standingsRaw, NOW).sog).toBeNull();
    l.homeTeam.sog = 3;
    l.awayTeam.sog = null;
    expect(mapSabres(sched481(), l, standingsRaw, NOW).sog).toBeNull();
  });

  it("real live landing 3rd period: sog from the team blocks, pp null without a situation", () => {
    const b = mapSabres(live481(), landingLiveRaw, standingsRaw, NOW481);
    expect(b.sog).toEqual({ us: landingLiveRaw.awayTeam.sog, opp: landingLiveRaw.homeTeam.sog });
    expect(b.pp).toBeNull();
  });
});

describe("fetchSabres", () => {
  beforeEach(() => _resetNhlMemo());
  afterEach(() => vi.unstubAllGlobals());

  function stub(map: Record<string, () => Response>) {
    const calls: { url: string; init?: RequestInit }[] = [];
    vi.stubGlobal(
      "fetch",
      vi.fn((input: RequestInfo | URL, init?: RequestInit) => {
        const url = typeof input === "string" ? input : input instanceof URL ? input.href : input.url;
        calls.push({ url, init });
        const f = map[url];
        return Promise.resolve(f ? f() : new Response("not found", { status: 404 }));
      }),
    );
    return calls;
  }

  it("fetches schedule, landing for the current game and standings, following redirects", async () => {
    const calls = stub({
      [NHL.schedule]: () => Response.json(scheduleRaw),
      [NHL.landing(2026020462)]: () => Response.json(landing462Raw),
      [NHL.standings]: () => Response.json(standingsRaw),
    });
    const b = await fetchSabres(s("2026-12-05T04:45:00Z")); // inside the win window (end fallback 04:40Z)
    expect(b).toMatchObject({ state: "post", us: { score: 6, rec: "13-11-5" }, event: { type: "WIN" } });
    expect(calls.map((c) => c.url).sort()).toEqual([NHL.landing(2026020462), NHL.schedule, NHL.standings].sort());
    for (const c of calls) expect(c.init?.redirect).toBe("follow");
  });

  it("nhl_requests_send_user_agent", async () => {
    const calls = stub({
      [NHL.schedule]: () => Response.json(scheduleRaw),
      [NHL.landing(2026020462)]: () => Response.json(landing462Raw),
      [NHL.standings]: () => Response.json(standingsRaw),
    });
    await fetchSabres(s("2026-12-05T06:00:00Z"));
    expect(calls.length).toBe(3);
    for (const c of calls) {
      const h = new Headers(c.init?.headers);
      expect(h.get("user-agent")).toBe("Mozilla/5.0 (compatible; sports-board-relay/0.1)");
      expect(h.get("accept")).toBe("application/json");
    }
  });

  it("no current game: no landing fetch", async () => {
    const calls = stub({ [NHL.schedule]: () => Response.json(scheduleRaw), [NHL.standings]: () => Response.json(standingsRaw) });
    const b = await fetchSabres(s("2026-12-06T15:00:00Z"));
    expect(b.state).toBe("pre");
    expect(calls.some((c) => c.url.includes("/gamecenter/"))).toBe(false);
  });

  it("schedule still FUT after puck drop: the landing's LIVE state wins", async () => {
    const fut = scheduleWith(2026020481, { gameState: "FUT" });
    const calls = stub({
      [NHL.schedule]: () => Response.json(fut),
      [NHL.landing(2026020481)]: () => Response.json(landingLiveRaw),
      [NHL.standings]: () => Response.json(standingsRaw),
    });
    const b = await fetchSabres(NOW481);
    expect(b).toMatchObject({ state: "in", per: "3RD", clock: "17:45", event: { id: "2026020481-823" }, opp: { abbr: "SEA" } });
    expect(b.next?.abbr).not.toBe("SEA"); // the game after this one
    expect(calls.some((c) => c.url === NHL.landing(2026020481))).toBe(true);
  });

  it("started_but_fut_landing_fails_throws", async () => {
    // 462 started 02:00Z; at 03:15Z the schedule still says FUT and the landing is down: serve last-good, not the next game.
    stub({ [NHL.schedule]: () => Response.json(scheduleWith(2026020462, { gameState: "FUT" })), [NHL.standings]: () => Response.json(standingsRaw) });
    await expect(fetchSabres(LIVE_NOW)).rejects.toThrow();
  });

  it("started_but_still_fut_keeps_game", async () => {
    const futLanding = clone(landingLiveRaw) as Json;
    futLanding.gameState = "FUT";
    stub({
      [NHL.schedule]: () => Response.json(scheduleWith(2026020481, { gameState: "FUT" })),
      [NHL.landing(2026020481)]: () => Response.json(futLanding),
      [NHL.standings]: () => Response.json(standingsRaw),
    });
    const b = await fetchSabres(NOW481);
    expect(b).toMatchObject({ state: "pre", opp: { abbr: "SEA" }, poll: 60, next: { abbr: "SEA", start: s("2026-12-07T01:00:00Z") } });
  });

  it("standings failure is best-effort (rec empty)", async () => {
    stub({ [NHL.schedule]: () => Response.json(scheduleRaw), [NHL.landing(2026020462)]: () => Response.json(landing462Raw) });
    const b = await fetchSabres(s("2026-12-05T06:00:00Z"));
    expect(b.us.rec).toBe("");
    expect(b.state).toBe("post");
  });

  it("schedule non-2xx, non-JSON or missing games throws", async () => {
    stub({ [NHL.schedule]: () => new Response("boom", { status: 500 }) });
    await expect(fetchSabres(s("2026-12-06T15:00:00Z"))).rejects.toThrow();
    stub({ [NHL.schedule]: () => new Response("<html>nope", { status: 200 }) });
    await expect(fetchSabres(s("2026-12-06T15:00:00Z"))).rejects.toThrow();
    stub({ [NHL.schedule]: () => Response.json({ nope: true }) });
    await expect(fetchSabres(s("2026-12-06T15:00:00Z"))).rejects.toThrow();
  });

  it("live game with a failing landing throws (serve last-good rather than a clockless guess)", async () => {
    stub({ [NHL.schedule]: () => Response.json(scheduleWith(2026020462, { gameState: "LIVE" })) });
    await expect(fetchSabres(LIVE_NOW)).rejects.toThrow();
  });

  describe("isolate memory (schedule and standings only)", () => {
    const POST_NOW = s("2026-12-05T06:00:00Z"); // after the final; Dec 5 ET is not a game day -> schedule TTL 3600
    const count = (calls: { url: string }[], url: string) => calls.filter((c) => c.url === url).length;
    const full = () => ({
      [NHL.schedule]: () => Response.json(scheduleRaw),
      [NHL.landing(2026020462)]: () => Response.json(landing462Raw),
      [NHL.standings]: () => Response.json(standingsRaw),
    });

    it("a build inside the TTL refetches only the landing; after the TTL the schedule and standings are refetched", async () => {
      const calls = stub(full());
      const first = await fetchSabres(POST_NOW);
      const second = await fetchSabres(POST_NOW + 3599);
      expect(second).toEqual(first);
      expect(count(calls, NHL.schedule)).toBe(1);
      expect(count(calls, NHL.standings)).toBe(1);
      expect(count(calls, NHL.landing(2026020462))).toBe(2); // live-changing: never kept in memory
      await fetchSabres(POST_NOW + 3600);
      expect(count(calls, NHL.schedule)).toBe(2);
      expect(count(calls, NHL.standings)).toBe(2);
    });

    it("game day: the schedule copy lasts 600 s (the game-day cacheTtl), standings still 3600 s", async () => {
      const live = live481();
      const calls = stub({ ...full(), [NHL.schedule]: () => Response.json(live), [NHL.landing(2026020481)]: () => Response.json(landingLiveRaw) });
      await fetchSabres(NOW481);
      await fetchSabres(NOW481 + 599);
      expect(count(calls, NHL.schedule)).toBe(1);
      await fetchSabres(NOW481 + 600);
      expect(count(calls, NHL.schedule)).toBe(2);
      expect(count(calls, NHL.standings)).toBe(1);
      expect(count(calls, NHL.landing(2026020481))).toBe(3);
    });

    it("failures are not kept: a failed schedule or standings is retried on the next build", async () => {
      let calls = stub({ [NHL.schedule]: () => new Response("boom", { status: 500 }), [NHL.standings]: () => new Response("boom", { status: 500 }) });
      await expect(fetchSabres(POST_NOW)).rejects.toThrow();
      calls = stub(full());
      const b = await fetchSabres(POST_NOW + 1);
      expect(b.us.rec).toBe("13-11-5");
      expect(count(calls, NHL.schedule)).toBe(1);
      expect(count(calls, NHL.standings)).toBe(1);
    });

    it("the landing's state is not written into the cached schedule", async () => {
      // Build 1: schedule FUT after puck drop, landing says OFF. If OFF leaked into the cached schedule, build 2 would treat
      // the game as done (landing best-effort) and resolve; as fetched (FUT, started) the landing is required.
      stub({ ...full(), [NHL.schedule]: () => Response.json(scheduleWith(2026020462, { gameState: "FUT" })) });
      expect((await fetchSabres(LIVE_NOW)).state).toBe("post");
      const calls = stub({ [NHL.standings]: () => Response.json(standingsRaw) }); // landing 404 now, schedule from memory
      await expect(fetchSabres(LIVE_NOW + 1)).rejects.toThrow();
      expect(count(calls, NHL.schedule)).toBe(0);
    });
  });
});

describe("mapSabres perSum (intermission period summary)", () => {
  const inSched = (): Json => live481();

  it("the real 2nd intermission: BUF scored 0, SEA 1 in the period; no per-period shots in the landing", () => {
    const b = mapSabres(inSched(), landingIntRaw, standingsRaw, NOW481);
    expect(b).toMatchObject({ state: "in", per: "2ND", brk: true });
    expect(b.perSum).toEqual({ per: "2ND", goals: { us: 0, opp: 1 }, sog: null });
  });

  it("counts by team, ours first, whichever side we are", () => {
    const l = clone(landingIntRaw) as Json;
    l.periodDescriptor.number = 1;
    expect(mapSabres(inSched(), l, standingsRaw, NOW481).perSum).toEqual({ per: "1ST", goals: { us: 0, opp: 2 }, sog: null });
  });

  it("a scoreless period is 0-0 (its entry is present); a missing entry is unknown, not 0-0", () => {
    const l = clone(landingIntRaw) as Json;
    l.summary.scoring[1].goals = [];
    expect(mapSabres(inSched(), l, standingsRaw, NOW481).perSum).toEqual({ per: "2ND", goals: { us: 0, opp: 0 }, sog: null });
    l.summary.scoring.splice(1, 1);
    expect(mapSabres(inSched(), l, standingsRaw, NOW481).perSum).toBeNull();
    delete l.summary.scoring;
    expect(mapSabres(inSched(), l, standingsRaw, NOW481).perSum).toBeNull();
  });

  it("null when not in a break", () => {
    const l = clone(landingIntRaw) as Json;
    l.clock.inIntermission = false;
    const b = mapSabres(inSched(), l, standingsRaw, NOW481);
    expect(b.brk).toBe(false);
    expect(b.perSum).toBeNull();
    expect(mapSabres(inSched(), landingLiveRaw, standingsRaw, NOW481).perSum).toBeNull();
    expect(mapSabres(schedule(), landing462Raw, standingsRaw, s("2026-12-05T06:00:00Z")).perSum).toBeNull();
  });

  it("the break before overtime labels the 3rd; a shootout break has none", () => {
    const l = clone(landingIntRaw) as Json;
    l.periodDescriptor.number = 3;
    l.summary.scoring.push({ periodDescriptor: { number: 3, periodType: "REG", maxRegulationPeriods: 3 }, goals: [{ teamAbbrev: { default: "SEA" } }] });
    expect(mapSabres(inSched(), l, standingsRaw, NOW481).perSum).toEqual({ per: "3RD", goals: { us: 0, opp: 1 }, sog: null });
    l.periodDescriptor = { number: 5, periodType: "SO", maxRegulationPeriods: 3 };
    expect(mapSabres(inSched(), l, standingsRaw, NOW481).perSum).toBeNull();
  });
});
