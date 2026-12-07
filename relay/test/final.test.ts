/** Post-game rule (SPEC §7.1 endTs, §7.2 WIN replays, §8.5): end times per team and the time-bucketed WIN ids. */
import { afterEach, describe, expect, it, vi } from "vitest";
import { ESPN_URLS, _resetEspnMemo, fetchInputs } from "../src/espn";
import { mapSabresEspn } from "../src/espn_nhl";
import {
  BILLS_END_FALLBACK_S,
  FINAL_HOLD_LOSS_S,
  FINAL_HOLD_WIN_S,
  HOCKEY_END_FALLBACK_S,
  WIN_REPLAY_EVERY_S,
  clampEnd,
  postPoll,
  winEventId,
} from "../src/final";
import { htEndS, mapRoc, parseSchedule, type RocInputs } from "../src/ht";
import { billsEndS, buildBills } from "../src/map";
import { mapSabres } from "../src/nhl";
import type { Json } from "../src/types";
import { caseByName, expectValidContract } from "./helpers";

import summaryHou from "./fixtures/espn-summary-buf-hou-401872660-raw.json";
import summaryNeBuf from "./fixtures/espn-summary-ne-buf-401872971-raw.json";
import nhlSchedule from "./fixtures/nhl/club-schedule-season-BUF.json";
import landing441 from "./fixtures/nhl/landing-2026020441.json";
import landing462 from "./fixtures/nhl/landing-2026020462.json";
import nhlStandings from "./fixtures/nhl/standings-now.json";
import espnNhlScoreboard from "./fixtures/nhl-espn/scoreboard.json";
import ahlSchedule from "./fixtures/ahl/schedule-323.json";
import ahlStandings from "./fixtures/ahl/standings.json";
import clock409 from "./fixtures/ahl/game-1029409-gc-clock.json";
import clock424 from "./fixtures/ahl/game-1029424-gc-clock.json";
import clock448 from "./fixtures/ahl/game-1029448-gc-clock.json";
import sum409 from "./fixtures/ahl/game-1029409-statview-gameSummary.json";
import sum416 from "./fixtures/ahl/game-1029416-statview-gameSummary.json";
import sum424 from "./fixtures/ahl/game-1029424-statview-gameSummary.json";
import sum448 from "./fixtures/ahl/game-1029448-statview-gameSummary.json";
import sum477 from "./fixtures/ahl/game-1029477-statview-gameSummary.json";

const s = (iso: string): number => Math.floor(Date.parse(iso) / 1000);
const j = (x: unknown): Json => structuredClone(x) as Json;
const MIN = 60;

/** The six probe points of the brief: end +0, +14:59, +15:00, +30:00, +44:59, +45:00. */
const PROBES: [number, string | null][] = [
  [0, "-final"],
  [15 * MIN - 1, "-final"],
  [15 * MIN, "-final-r1"],
  [30 * MIN, "-final-r2"],
  [45 * MIN - 1, "-final-r2"],
  [45 * MIN, null],
];

describe("constants match the firmware (config.h)", () => {
  it("20 / 45 / 15 min", () => {
    expect(FINAL_HOLD_LOSS_S).toBe(1200);
    expect(FINAL_HOLD_WIN_S).toBe(2700);
    expect(WIN_REPLAY_EVERY_S).toBe(900);
    expect(BILLS_END_FALLBACK_S).toBe(3 * 3600 + 15 * 60);
    expect(HOCKEY_END_FALLBACK_S).toBe(2 * 3600 + 40 * 60);
  });
});

describe("winEventId / clampEnd / postPoll", () => {
  it("buckets by time since the end", () => {
    const end = 1_800_000_000;
    for (const [dt, suffix] of PROBES) expect(winEventId("123", end, end + dt), `+${dt}s`).toBe(suffix && `123${suffix}`);
    expect(winEventId("123", end, end + 5 * 3600)).toBeNull();
  });
  it("no end known: the plain -final id; no game id: null", () => {
    expect(winEventId("123", undefined, 5)).toBe("123-final");
    expect(winEventId("", 0, 5)).toBeNull();
  });
  it("a now before the end counts as the end", () => {
    expect(winEventId("9", 100, 50)).toBe("9-final");
  });
  it("clampEnd never returns a future time", () => {
    expect(clampEnd(200.7, 100)).toBe(100);
    expect(clampEnd(99.9, 100)).toBe(99);
    expect(clampEnd(NaN, 100)).toBeUndefined();
    expect(clampEnd(undefined, 100)).toBeUndefined();
  });
  it("postPoll: 60 s only with a WIN event and a known end", () => {
    expect(postPoll({ id: "x" }, 1, 900)).toBe(60);
    expect(postPoll(null, 1, 900)).toBe(900);
    expect(postPoll({ id: "x" }, undefined, 900)).toBe(900);
  });
});

/* ---------- Bills ---------- */

const HOU_GAME = "401872660";
const HOU_KICK = Date.parse("2026-09-13T17:00:00Z");
const HOU_END = s("2026-09-13T20:18:13Z"); // the summary's "End of Game" play wallclock (= the final kneel)
const NE_END = s("2026-10-04T20:11:48Z");

/** final-loss (NE 29 @ BUF 26, game 401872971) with the scores swapped: a Bills win with a real summary. */
function neWin(): { scoreboard: Json; team: Json } {
  const c = caseByName("final-loss");
  for (const comp of c.scoreboard.events[0].competitions[0].competitors) comp.score = comp.team.abbreviation === "BUF" ? "29" : "26";
  return { scoreboard: c.scoreboard, team: c.team };
}

describe("Bills endTs", () => {
  it("End of Game play wallclock from the summary", () => {
    expect(billsEndS(j(summaryHou), HOU_GAME, HOU_KICK, Date.parse("2026-09-14T00:00:00Z"))).toBe(HOU_END);
    expect(billsEndS(j(summaryNeBuf), "401872971", Date.parse("2026-10-04T17:00:00Z"), Date.parse("2026-10-04T21:00:00Z"))).toBe(NE_END);
  });

  it("End of Game wins over a later play; without it the latest play (by sequence) with a wallclock", () => {
    const sum = j(summaryHou);
    const plays = sum.drives.previous.flatMap((d: Json) => d.plays);
    const eog = plays.find((p: Json) => p.type?.text === "End of Game");
    eog.wallclock = "2026-09-13T20:25:00Z";
    const kneel = plays.find((p: Json) => p.id === "4018726604516");
    kneel.wallclock = "2026-09-13T20:30:00Z";
    expect(billsEndS(sum, HOU_GAME, HOU_KICK, Date.parse("2026-09-14T00:00:00Z"))).toBe(s("2026-09-13T20:25:00Z"));
    for (const d of sum.drives.previous) d.plays = d.plays.filter((p: Json) => p.type?.text !== "End of Game");
    expect(billsEndS(sum, HOU_GAME, HOU_KICK, Date.parse("2026-09-14T00:00:00Z"))).toBe(s("2026-09-13T20:30:00Z"));
  });

  it("summary without plays: meta.lastPlayWallClock", () => {
    const sum = { drives: { previous: [] }, meta: j(summaryHou).meta }; // lastPlayWallClock 2026-09-13T20:18:13Z
    expect(billsEndS(sum, HOU_GAME, HOU_KICK, Date.parse("2026-09-14T00:00:00Z"))).toBe(HOU_END);
    sum.meta.lastPlayWallClock = "2026-09-13T16:00:00Z"; // before kickoff: ignored
    expect(billsEndS(sum, HOU_GAME, HOU_KICK, Date.parse("2026-09-14T00:00:00Z"))).toBe(HOU_KICK / 1000 + BILLS_END_FALLBACK_S);
  });

  it("no summary: kickoff + 3 h 15 min, clamped to now; no kickoff and no summary: none", () => {
    const now = Date.parse("2026-09-14T00:00:00Z");
    expect(billsEndS(undefined, HOU_GAME, HOU_KICK, now)).toBe(HOU_KICK / 1000 + BILLS_END_FALLBACK_S);
    expect(billsEndS(undefined, HOU_GAME, HOU_KICK, HOU_KICK + 3600_000)).toBe(HOU_KICK / 1000 + 3600);
    expect(billsEndS(undefined, HOU_GAME, undefined, now)).toBeUndefined();
  });

  it("a play wallclock in the future is clamped to now; one before kickoff is ignored", () => {
    const at = Date.parse("2026-09-13T20:00:00Z"); // before the End of Game wallclock
    expect(billsEndS(j(summaryHou), HOU_GAME, HOU_KICK, at)).toBe(at / 1000);
    expect(billsEndS(j(summaryHou), HOU_GAME, Date.parse("2026-09-14T00:00:00Z"), Date.parse("2026-09-15T00:00:00Z"))).toBe(
      s("2026-09-14T00:00:00Z") + BILLS_END_FALLBACK_S,
    );
  });

  it("buildBills loss: endTs from the summary, no event, poll 900", () => {
    const c = caseByName("final-loss");
    const out = buildBills({ scoreboard: c.scoreboard, team: c.team, summary: j(summaryNeBuf) }, Date.parse(c.now));
    expect(out).toMatchObject({ state: "post", endTs: NE_END, event: null, poll: 900 });
    expectValidContract(out);
    for (const [dt] of PROBES) expect(buildBills({ ...c, summary: j(summaryNeBuf) }, (NE_END + dt) * 1000).event).toBeNull();
  });

  it("buildBills win: WIN id buckets at end +0 .. +45 min, poll 60 inside the window", () => {
    const { scoreboard, team } = neWin();
    for (const [dt, suffix] of PROBES) {
      const out = buildBills({ scoreboard: j(scoreboard), team, summary: j(summaryNeBuf) }, (NE_END + dt) * 1000);
      expect(out.endTs).toBe(NE_END);
      expect(out.event, `+${dt}s`).toEqual(suffix ? { id: `401872971${suffix}`, type: "WIN" } : null);
      expect(out.poll).toBe(suffix ? 60 : 900);
      expectValidContract(out);
    }
  });

  it("a postponed game (state post, never played): no endTs", () => {
    const c = caseByName("final-loss");
    c.scoreboard.events[0].competitions[0].status.type = { name: "STATUS_POSTPONED", state: "post", completed: false };
    const out = buildBills({ scoreboard: c.scoreboard, team: c.team }, Date.parse(c.now));
    expect(out.state).toBe("post");
    expect("endTs" in out).toBe(false);
  });

  it("state in/pre: no endTs", () => {
    for (const name of ["live-bills-ball", "halftime", "pregame-week"]) {
      const c = caseByName(name);
      expect("endTs" in buildBills(c, Date.parse(c.now)), name).toBe(false);
    }
  });
});

describe("fetchInputs: the post summary (endTs)", () => {
  afterEach(() => {
    vi.useRealTimers();
    vi.unstubAllGlobals();
    _resetEspnMemo();
  });

  async function urlsAt(iso: string): Promise<string[]> {
    const c = caseByName("final-loss"); // kickoff 2026-10-04T17:00Z, game 401872971
    const urls: string[] = [];
    vi.useFakeTimers({ toFake: ["Date"] });
    vi.setSystemTime(Date.parse(iso));
    vi.stubGlobal(
      "fetch",
      vi.fn((input: RequestInfo | URL) => {
        const url = typeof input === "string" ? input : input instanceof URL ? input.href : input.url;
        urls.push(url);
        if (url === ESPN_URLS.scoreboard) return Promise.resolve(Response.json(c.scoreboard));
        if (url === ESPN_URLS.team) return Promise.resolve(Response.json(c.team));
        if (url === ESPN_URLS.summary("401872971")) return Promise.resolve(Response.json(summaryNeBuf));
        return Promise.resolve(new Response("{}", { status: 404 }));
      }),
    );
    const inputs = await fetchInputs();
    expect(inputs.summary !== undefined).toBe(urls.includes(ESPN_URLS.summary("401872971")));
    return urls;
  }

  it("fetched within 6 h of kickoff, not later", async () => {
    expect(await urlsAt("2026-10-04T21:00:00Z")).toContain(ESPN_URLS.summary("401872971"));
    expect(await urlsAt("2026-10-04T23:30:00Z")).not.toContain(ESPN_URLS.summary("401872971"));
  });
});

/* ---------- Sabres ---------- */

describe("Sabres endTs (start + 2 h 40 min: the NHL API has no end time)", () => {
  const END_462 = s("2026-12-05T02:00:00Z") + HOCKEY_END_FALLBACK_S; // 04:40Z
  const END_441 = s("2026-12-02T01:00:00Z") + HOCKEY_END_FALLBACK_S;

  it("win 462: endTs and WIN id buckets", () => {
    for (const [dt, suffix] of PROBES) {
      const b = mapSabres(j(nhlSchedule), j(landing462), j(nhlStandings), END_462 + dt);
      expect(b.endTs).toBe(END_462);
      expect(b.event, `+${dt}s`).toEqual(suffix ? { id: `2026020462${suffix}`, type: "WIN", who: "" } : null);
      expect(b.poll).toBe(suffix ? 60 : 900);
    }
  });

  it("shootout loss 441: endTs, never an event", () => {
    for (const [dt] of PROBES) {
      const b = mapSabres(j(nhlSchedule), j(landing441), j(nhlStandings), END_441 + dt);
      expect(b).toMatchObject({ state: "post", endTs: END_441, event: null, poll: 900 });
    }
  });

  it("before the fallback end: endTs is now (never in the future)", () => {
    const now = END_462 - 600;
    expect(mapSabres(j(nhlSchedule), j(landing462), j(nhlStandings), now)).toMatchObject({ endTs: now, event: { id: "2026020462-final" } });
  });

  it("live and pre blocks carry no endTs", () => {
    const pre = mapSabres(j(nhlSchedule), null, j(nhlStandings), s("2026-12-06T15:00:00Z"));
    expect(pre.state).toBe("pre");
    expect("endTs" in pre).toBe(false);
  });

  it("ESPN fallback: same rule from the scoreboard start, ESPN event id", () => {
    for (const [dt, suffix] of PROBES) {
      const b = mapSabresEspn(j(espnNhlScoreboard), END_462 + dt);
      expect(b.endTs).toBe(END_462);
      expect(b.event?.id ?? null, `+${dt}s`).toBe(suffix && `401892857${suffix}`);
    }
  });
});

/* ---------- Amerks ---------- */

/** The schedule as it looked at `iso`: rows captured as finals after that day are turned back into unplayed rows. */
function rowsAt(iso: string, unplayed: string[] = []) {
  const raw = j(ahlSchedule);
  for (const item of raw[0].sections[0].data) {
    if (!unplayed.includes(item.row.game_id)) continue;
    item.row.game_status = "7:00 pm EST";
    item.row.home_goal_count = "-";
    item.row.visiting_goal_count = "-";
  }
  return parseSchedule(raw, s(iso));
}
const inputs = (over: Partial<RocInputs>): RocInputs => ({ rows: [], clock: null, nextClock: null, summary: null, standings: j(ahlStandings), ...over });

describe("Amerks endTs", () => {
  it("statview details.endTime of every final fixture", () => {
    expect(htEndS(j(sum409))).toBe(s("2026-11-28T18:35:00-05:00"));
    expect(htEndS(j(sum416))).toBe(s("2026-11-29T18:39:00-05:00"));
    expect(htEndS(j(sum424))).toBe(s("2026-12-02T21:40:00-05:00"));
    expect(htEndS(j(sum448))).toBe(s("2026-12-05T19:49:00-05:00"));
  });

  it("not final (a future game, or a copy fetched mid-game) gives no end", () => {
    expect(htEndS(j(sum477))).toBeNaN();
    const mid = j(sum424);
    mid.details.final = "0";
    mid.details.status = "In Progress";
    expect(htEndS(mid)).toBeNaN();
    expect(htEndS(null)).toBeNaN();
  });

  it("no endTime: startTime + duration; nothing usable: NaN", () => {
    const x = j(sum424);
    x.details.endTime = "";
    expect(htEndS(x)).toBe(s("2026-12-02T19:08:00-05:00") + 2 * 3600 + 32 * 60);
    x.details.duration = "";
    expect(htEndS(x)).toBeNaN();
  });

  it("an end past midnight is on the next day; an end over 6 h after the start is rejected", () => {
    const x = j(sum424);
    x.details.endTime = "12:10 am EST";
    expect(htEndS(x)).toBe(s("2026-12-03T00:10:00-05:00"));
    x.details.endTime = "3:30 am EST";
    x.details.duration = "";
    expect(htEndS(x)).toBeNaN();
  });

  it("away win 1029424: endTs from statview, WIN id buckets", () => {
    const end = s("2026-12-02T21:40:00-05:00");
    const r = rowsAt("2026-12-02T23:30:00-05:00", ["1029424", "1029448"]);
    for (const [dt, suffix] of PROBES) {
      const b = mapRoc(inputs({ rows: r, clock: j(clock424), summary: j(sum424) }), end + dt);
      expect(b.endTs).toBe(end);
      expect(b.event, `+${dt}s`).toEqual(suffix ? { id: `1029424${suffix}`, type: "WIN", who: "" } : null);
      expect(b.poll).toBe(suffix ? 60 : 900);
    }
  });

  it("away win without a final statview: the clock start + 2 h 40 min", () => {
    const r = rowsAt("2026-12-02T23:30:00-05:00", ["1029424", "1029448"]);
    const b = mapRoc(inputs({ rows: r, clock: j(clock424), summary: null }), s("2026-12-02T23:30:00-05:00"));
    expect(b.endTs).toBe(s("2026-12-02T19:00:00-05:00") + HOCKEY_END_FALLBACK_S);
  });

  it("away loss 1029409: endTs, never an event", () => {
    const end = s("2026-11-28T18:35:00-05:00");
    const r = rowsAt("2026-11-28T22:00:00-05:00", ["1029409", "1029416", "1029424", "1029448"]);
    for (const [dt] of PROBES) {
      const b = mapRoc(inputs({ rows: r, clock: j(clock409), summary: j(sum409) }), end + dt);
      expect(b).toMatchObject({ endTs: end, event: null, poll: 900 });
    }
  });

  it("home win: hold only (endTs = clock start + 2 h 40 min), never a WIN event or replay", () => {
    const c = j(clock448);
    c.GC.Clock.home_goal_count = "5"; // 5-4 home win
    const end = s("2026-12-05T17:05:00-05:00") + HOCKEY_END_FALLBACK_S;
    for (const [dt] of PROBES) {
      const b = mapRoc(inputs({ rows: rowsAt("2026-12-05T20:30:00-05:00"), clock: c, summary: j(sum448) }), end + dt);
      expect(b).toMatchObject({ state: "post", detail: false, us: { score: 5 }, endTs: end, event: null, poll: 900 });
    }
  });

  it("no clock (start is only the schedule's 19:00 placeholder): no endTs", () => {
    const b = mapRoc(inputs({ rows: rowsAt("2026-12-05T20:30:00-05:00") }), s("2026-12-05T22:30:00-05:00"));
    expect(b.state).toBe("post");
    expect("endTs" in b).toBe(false);
  });
});
