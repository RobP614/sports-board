import { describe, expect, it } from "vitest";
import { EVENT_WINDOW_S, PAT_WINDOW_S, breakOf, buildBills, emptyResponse, findNextGame, patOf, redZoneOver } from "../src/map";
import { caseByName, cases, expectValidContract } from "./helpers";
import type { Case } from "./helpers";
import type { Json } from "../src/types";

import espnScoreboard from "./fixtures/espn-scoreboard-raw.json";
import espnScoreboardLoss from "./fixtures/espn-scoreboard-20261004-loss-raw.json";
import espnScoreboardWin from "./fixtures/espn-scoreboard-20261126-win-raw.json";
import espnTeam from "./fixtures/espn-team-buf-raw.json";
import espnSchedule from "./fixtures/espn-schedule-buf-raw.json";
import summaryHou from "./fixtures/espn-summary-buf-hou-401872660-raw.json";
import summaryNeBuf from "./fixtures/espn-summary-ne-buf-401872971-raw.json";
import summaryLive from "./fixtures/espn-summary-live-401873096-raw.json";
import timeTbd from "./fixtures/espn-time-tbd-20270101.json";

const run = (c: Case, nowMs = Date.parse(c.now)) =>
  buildBills({ scoreboard: c.scoreboard, team: c.team, summary: c.summary }, nowMs);

describe("fixture cases", () => {
  const entries = Object.entries(cases);

  it("has all required cases", () => {
    const names = entries.map(([p]) => p.replace(/^.*\/(.+)\.json$/, "$1")).sort();
    expect(names).toEqual(
      [
        "pregame-gameday", "pregame-week", "live-bills-ball", "live-opp-ball", "redzone", "redzone-after-fg", "redzone-after-td", "opp-redzone", "halftime", "bills-td",
        "bills-td-old", "bills-fg", "bills-safety", "takeaway-int", "takeaway-fumble", "opp-td", "opp-int", "overtime", "final-win",
        "final-loss", "bye-week", "summary-missing", "brk-tv", "brk-to-opp", "bills-pat", "bills-2pt",
      ].sort(),
    );
  });

  for (const [path, c] of entries) {
    const name = path.replace(/^.*\/(.+)\.json$/, "$1");
    it(`${name}: matches expected and honors the contract`, () => {
      const out = run(c);
      expect(out).toMatchObject(c.expected);
      expect(out.ts).toBe(Math.floor(Date.parse(c.now) / 1000));
      expectValidContract(out);
    });
  }
});

describe("real ESPN captures", () => {
  const boards: Array<[string, Json, string]> = [
    ["current scoreboard", espnScoreboard, "2026-12-03T23:30:00Z"],
    ["current scoreboard (mid-game clock)", espnScoreboard, "2026-12-04T03:30:00Z"],
    ["loss scoreboard", espnScoreboardLoss, "2026-10-04T21:00:00Z"],
    ["win scoreboard", espnScoreboardWin, "2026-11-27T04:30:00Z"],
  ];

  for (const [label, scoreboard, now] of boards) {
    it(`${label}: does not throw and returns a valid shape (with and without team/schedule)`, () => {
      for (const inputs of [
        { scoreboard, team: espnTeam },
        { scoreboard },
        { scoreboard, team: espnTeam, schedule: espnSchedule },
      ]) {
        expectValidContract(buildBills(inputs, Date.parse(now)));
      }
    });
  }

  it("current scoreboard: BUF @ NE is pre (BUF is not the live KC @ LAR game)", () => {
    const out = buildBills({ scoreboard: espnScoreboard, team: espnTeam }, Date.parse("2026-12-03T23:30:00Z"));
    expect(out.state).toBe("pre");
    expect(out.opp.abbr).toBe("NE");
    expect(out.poll).toBe(900);
  });

  it("current scoreboard without the BUF event (live KC @ LAR remains): state none", () => {
    const sb = structuredClone(espnScoreboard) as Json;
    sb.events = sb.events.filter((e: Json) => !/BUF/.test(e.shortName));
    expect(sb.events.some((e: Json) => e.shortName === "KC @ LAR")).toBe(true);
    const out = buildBills({ scoreboard: sb, team: espnTeam }, Date.parse("2026-12-03T23:30:00Z"));
    expect(out.state).toBe("none");
    expect(out.poll).toBe(3600);
    expect(out.next?.opp).toBe("AT PATRIOTS");
    expect(out.buf.rec).toBe("10-1");
  });

  it("schedule fallback gives the same next game when the team capture has no nextEvent", () => {
    const team = structuredClone(espnTeam) as Json;
    delete team.team.nextEvent;
    expect(findNextGame(team, undefined, null)).toBeNull();
    const out = buildBills(
      { scoreboard: { events: [] }, team, schedule: espnSchedule },
      Date.parse("2026-12-03T23:30:00Z"),
    );
    expect(out.next).toMatchObject({ day: "SUN 12/6", time: "4:25 PM", opp: "AT PATRIOTS", tv: "CBS", kickoff: 1796592300 });
  });

  it("shortens Prime Video to PRIME", () => {
    const team = structuredClone(espnTeam) as Json;
    team.team.nextEvent[0].competitions[0].broadcasts[0].media.shortName = "Prime Video";
    const out = buildBills({ scoreboard: { events: [] }, team }, 0);
    expect(out.next?.tv).toBe("PRIME");
  });

  it("post block: opp stays the last game's opponent, next carries the NEXT opponent's abbr and bar color", () => {
    const c = caseByName("final-loss"); // last game NE 29 @ BUF 26
    const comp = c.team.team.nextEvent[0].competitions[0];
    const chi = comp.competitors.find((x: Json) => x.team.abbreviation === "NE");
    chi.team = { ...chi.team, abbreviation: "chi", displayName: "Chicago Bears", location: "Chicago", shortDisplayName: "Bears", color: "0B162A", alternateColor: "C83803" };
    const out = buildBills({ scoreboard: c.scoreboard, team: c.team }, Date.parse(c.now));
    expect(out.state).toBe("post");
    expect(out.opp.abbr).toBe("NE");
    expect(out.next).toMatchObject({ abbr: "CHI", bg: "C83803", opp: "AT BEARS" });
    expectValidContract(out);
  });

  it("next.bg is the gray default when ESPN sends no team colors; abbr is still set", () => {
    const out = buildBills({ scoreboard: { events: [] }, team: espnTeam }, 0);
    expect(out.next).toMatchObject({ abbr: "NE", bg: "969696" });
  });

  describe("TV network preferred over streaming", () => {
    const withBroadcasts = (b: unknown[], geo?: unknown[]) => {
      const team = structuredClone(espnTeam) as Json;
      const comp = team.team.nextEvent[0].competitions[0];
      comp.broadcasts = b;
      if (geo) comp.geoBroadcasts = geo;
      return buildBills({ scoreboard: { events: [] }, team }, 0).next?.tv;
    };
    const bc = (name: string, type: string, market: string) => ({
      media: { shortName: name },
      type: { shortName: type },
      market: { type: market },
    });

    it("picks a local TV broadcast over a national Prime Video stream", () => {
      expect(withBroadcasts([bc("Prime Video", "Streaming", "National"), bc("WGRZ", "TV", "Local")])).toBe("WGRZ");
    });

    it("prefers a national TV entry over local TV and streaming", () => {
      expect(
        withBroadcasts([bc("WIVB", "TV", "Local"), bc("Netflix", "Streaming", "National"), bc("NBC", "TV", "National")]),
      ).toBe("NBC");
    });

    it("uses geoBroadcasts type TV over a streaming scoreboard name", () => {
      expect(
        withBroadcasts(
          [{ market: "national", names: ["Prime Video"] }],
          [
            { type: { shortName: "Streaming" }, market: { type: "National" }, media: { shortName: "Prime Video" } },
            { type: { shortName: "TV" }, market: { type: "Local" }, media: { shortName: "WKBW" } },
          ],
        ),
      ).toBe("WKBW");
    });

    it("streaming-only game gives PRIME / NETFLIX / ESPN+", () => {
      expect(withBroadcasts([bc("Prime Video", "Streaming", "National")])).toBe("PRIME");
      expect(withBroadcasts([bc("Netflix", "Streaming", "National")])).toBe("NETFLIX");
      expect(withBroadcasts([bc("ESPN+", "Streaming", "National")])).toBe("ESPN+");
    });

    it("truncates to 7 chars and uppercases", () => {
      expect(withBroadcasts([bc("Longchannelname", "TV", "National")])).toBe("LONGCHA");
    });

    it("is null-safe on odd broadcast entries", () => {
      expect(withBroadcasts([null, 1, {}, { media: null }])).toBe("");
    });

    it("real fixtures still give CBS (scoreboard, team nextEvent, schedule)", () => {
      const sb = structuredClone(espnScoreboard) as Json;
      const cbs = sb.events.find((e: Json) => JSON.stringify(e).includes('"CBS"'));
      expect(cbs).toBeTruthy();
      expect(withBroadcasts((espnTeam as Json).team.nextEvent[0].competitions[0].broadcasts)).toBe("CBS");
      const out = buildBills({ scoreboard: { events: [] }, team: espnTeam }, 0);
      expect(out.next?.tv).toBe("CBS");
    });
  });
});

/** NYJ @ BUF as ESPN listed it on 2027-01-01: 05:00Z (midnight ET) is a placeholder, flagged timeValid:false. */
describe("a game whose time is not set", () => {
  const now = Date.parse("2027-01-05T17:00:00Z");
  const { schedule, scoreboard } = timeTbd as Json;
  const tbd = { day: "SUN 1/10", time: "TBD", opp: "VS JETS", abbr: "NYJ", kickoff: 1799557200 };
  const teamWith = (ev: Json): Json => ({ team: { ...(espnTeam as Json).team, nextEvent: [ev] } });

  it("no Bills game this week (none): TBD from the team's next event and from the schedule", () => {
    expect(buildBills({ scoreboard: { events: [] }, team: teamWith(schedule) }, now).next).toMatchObject(tbd);
    const fromSchedule = buildBills({ scoreboard: { events: [] }, team: teamWith(null), schedule: { events: [schedule] } }, now);
    expect(fromSchedule.next).toMatchObject(tbd);
  });

  it("the game on the scoreboard (pre): TBD, flagged on the competition only", () => {
    expect(scoreboard.timeValid).toBeUndefined();
    const out = buildBills({ scoreboard: { events: [scoreboard] } }, now);
    expect(out.state).toBe("pre");
    expect(out.next).toMatchObject(tbd);
    expectValidContract(out);
  });

  it("the time is back once ESPN sets it", () => {
    const ev = structuredClone(schedule);
    ev.date = ev.competitions[0].date = "2027-01-10T18:00Z";
    ev.timeValid = true;
    delete ev.competitions[0].timeValid;
    expect(buildBills({ scoreboard: { events: [] }, team: teamWith(ev) }, now).next).toMatchObject({ day: "SUN 1/10", time: "1:00 PM" });
  });
});

describe("robustness", () => {
  const junk: unknown[] = [undefined, null, {}, [], "x", 42, { events: null }, { events: [null, 1, {}] }, { events: [{ competitions: [] }] }];
  for (const [i, scoreboard] of junk.entries()) {
    it(`junk scoreboard #${i} never throws`, () => {
      expectValidContract(buildBills({ scoreboard, team: junk[(i + 3) % junk.length] as Json }, 1_700_000_000_000));
    });
  }

  it("missing inputs object", () => {
    expectValidContract(buildBills(undefined as never, 0));
  });

  it("emptyResponse is valid", () => {
    expectValidContract(emptyResponse(0));
  });

  it("a live game with scrambled fields still returns a valid body", () => {
    const c = caseByName("live-bills-ball");
    const comp = c.scoreboard.events[0].competitions[0];
    comp.competitors[0].score = { value: "x" };
    comp.competitors[1].records = "nope";
    comp.situation = { possession: { id: "2" }, shortDownDistanceText: 5, possessionText: null, isRedZone: "yes" };
    comp.status.period = "three";
    const out = run(c);
    expectValidContract(out);
    expect(out.state).toBe("in");
    expect(out.poss).toBe("BUF");
    expect(out.redzone).toBe(false);
  });

  it("truncates long dd / spot", () => {
    const c = caseByName("live-bills-ball");
    const sit = c.scoreboard.events[0].competitions[0].situation;
    sit.shortDownDistanceText = "2nd & Goal at the opponent one";
    sit.possessionText = "Jacksonville 1";
    const out = run(c);
    expect(out.dd).toBe("2ND & GOAL");
    expect(out.spot).toBe("JACKSO");
  });

  it("prefers the in-progress BUF event when several are present", () => {
    const live = caseByName("live-bills-ball");
    const pre = caseByName("pregame-gameday");
    const out = buildBills(
      { scoreboard: { events: [pre.scoreboard.events[0], live.scoreboard.events[0]] }, team: live.team },
      Date.parse(live.now),
    );
    expect(out.state).toBe("in");
  });
});

describe("event rules", () => {
  const tdCase = () => {
    const c = caseByName("bills-td");
    const tdPlay = c.summary.drives.previous[0].plays.find((p: Json) => p.scoringPlay);
    return { c, tdPlay };
  };

  it("test helper finds the TD play", () => {
    expect(tdCase().tdPlay.id).toBe("401873105640");
  });

  it(`TD is emitted up to ${EVENT_WINDOW_S}s after its wallclock, not later`, () => {
    const { c, tdPlay } = tdCase();
    const wall = Date.parse(tdPlay.wallclock);
    expect(run(c, wall + EVENT_WINDOW_S * 1000).event).toEqual({ id: tdPlay.id, type: "TD" });
    expect(run(c, wall + (EVENT_WINDOW_S + 1) * 1000).event).toBeNull();
  });

  it("pick-six: a play that is both TD and TAKEAWAY is a TD", () => {
    const { c, tdPlay } = tdCase();
    tdPlay.type = { id: "0", text: "Interception Return Touchdown" };
    tdPlay.start.team.id = "17"; // opponent had the ball
    tdPlay.end.team.id = "2";
    expect(run(c).event).toEqual({ id: tdPlay.id, type: "TD" });
  });

  it("without wallclock, only plays among the last 6 qualify", () => {
    const { c, tdPlay } = tdCase();
    delete tdPlay.wallclock;
    expect(run(c).event).toEqual({ id: tdPlay.id, type: "TD" }); // 4 plays total
    const cur = c.summary.drives.current.plays;
    for (let i = 0; i < 6; i++) {
      cur.push({ ...cur[0], id: `401873105${700 + i}`, sequenceNumber: `${700 + i}00`, type: { id: "5", text: "Rush" } });
    }
    expect(run(c).event).toBeNull();
  });

  it("most recent candidate wins by numeric sequence (not string order)", () => {
    const c = caseByName("takeaway-int");
    const now = Date.parse(c.now);
    // Add an older (smaller number, longer string-sorting trap) Bills FG inside the window.
    const fg = {
      id: "4018731059", sequenceNumber: "900", type: { id: "59", text: "Field Goal Good" }, text: "FG", period: { number: 3 },
      clock: { displayValue: "9:00" }, scoringPlay: true, wallclock: new Date(now - 100_000).toISOString().replace(/\.\d+Z$/, "Z"),
      start: { team: { id: "2" } }, end: { team: { id: "2" } }, scoringType: { name: "field-goal" },
    };
    c.summary.drives.previous.push({ id: "x", team: { id: "2" }, plays: [fg] });
    c.summary.scoringPlays.push({ id: fg.id, type: fg.type, team: { id: "2" }, scoringType: fg.scoringType });
    expect(run(c).event).toMatchObject({ type: "TAKEAWAY" }); // seq 66000 > 900
  });

  it("summary lacking drives/scoringPlays falls back to lastPlay", () => {
    const c = caseByName("summary-missing");
    c.summary = { header: { id: "401873105" } };
    expect(run(c).event).toEqual({ id: "4018731051234", type: "TD" });
  });

  it("lastPlay fallback classifies FG, safety and takeaways; ignores opponent scores", () => {
    const base = () => caseByName("summary-missing");
    const withLp = (lp: Json) => {
      const c = base();
      c.scoreboard.events[0].competitions[0].situation.lastPlay = { id: "99", ...lp };
      return run(c).event;
    };
    expect(withLp({ type: { text: "Field Goal Good" }, team: { id: "2" } })).toEqual({ id: "99", type: "FG" });
    expect(withLp({ type: { text: "Safety" }, team: { id: "2" } })).toEqual({ id: "99", type: "SAFETY" });
    expect(
      withLp({ type: { text: "Pass Interception Return" }, team: { id: "2" }, start: { team: { id: "17" } }, end: { team: { id: "2" } } }),
    ).toEqual({ id: "99", type: "TAKEAWAY", kind: "INT" });
    expect(
      withLp({ type: { text: "Fumble Recovery (Opponent)" }, team: { id: "2" }, start: { team: { id: "17" } }, end: { team: { id: "2" } } }),
    ).toEqual({ id: "99", type: "TAKEAWAY", kind: "FUMBLE" });
    expect(withLp({ type: { text: "Passing Touchdown" }, team: { id: "17" } })).toBeNull();
    expect(
      withLp({ type: { text: "Pass Interception Return" }, team: { id: "17" }, start: { team: { id: "2" } }, end: { team: { id: "17" } } }),
    ).toBeNull();
  });
});

describe("real ESPN summaries (BUF @ HOU 401872660)", () => {
  // Live scoreboard shape with the game id swapped, so play ids / wallclocks come from the real summary.
  // The summary is truncated to plays that had happened by `atIso`, as it would have been live.
  const at = (full: Json, gameId: string, atIso: string) => {
    const c = caseByName("live-bills-ball");
    c.scoreboard.events[0].id = gameId;
    const summary = structuredClone(full) as Json;
    const seen = new Set<string>();
    for (const d of summary.drives.previous) {
      d.plays = d.plays.filter((p: Json) => !p.wallclock || Date.parse(p.wallclock) <= Date.parse(atIso));
      for (const p of d.plays) seen.add(p.id);
    }
    summary.drives.previous = summary.drives.previous.filter((d: Json) => d.plays.length);
    summary.scoringPlays = summary.scoringPlays.filter((sp: Json) => seen.has(sp.id));
    return buildBills({ scoreboard: c.scoreboard, team: c.team, summary }, Date.parse(atIso));
  };
  const plusS = (iso: string, s: number) => new Date(Date.parse(iso) + s * 1000).toISOString();

  it("Bills passing TD (real play 4018726601885) 30 s after its wallclock", () => {
    // This summary was saved after the game, so the TD play already carries its extra point: the PAT (newer than its TD)
    // is announced. Live, ESPN adds the PAT sentence ~3 min later, so the TD goes out first (see live_20261206.test.ts).
    expect(at(summaryHou, "401872660", plusS("2026-09-13T18:22:12Z", 30)).event).toEqual({ id: "4018726601885-pat", type: "PAT" });
    const noPat = structuredClone(summaryHou) as Json;
    for (const d of noPat.drives.previous)
      for (const p of d.plays)
        if (p.id === "4018726601885") {
          p.text = p.text.replace(/TOUCHDOWN\..*$/, "TOUCHDOWN.");
          delete p.pointAfterAttempt; // as first logged: "Not Available"
        }
    expect(at(noPat, "401872660", plusS("2026-09-13T18:22:12Z", 30)).event).toEqual({ id: "4018726601885", type: "TD" });
  });

  it("Bills field goal (real play 401872660449)", () => {
    expect(at(summaryHou, "401872660", plusS("2026-09-13T17:18:37Z", 10)).event).toEqual({ id: "401872660449", type: "FG" });
  });

  it("Sack Opp Fumble Recovery (real play 4018726604486) is a TAKEAWAY", () => {
    expect(at(summaryHou, "401872660", plusS("2026-09-13T20:17:16Z", 10)).event).toEqual({ id: "4018726604486", type: "TAKEAWAY", kind: "FUMBLE" });
  });

  it("kind is INT / FUMBLE only on TAKEAWAY; other events omit it", () => {
    expect(caseByName("takeaway-int").expected.event.kind).toBe("INT");
    expect(caseByName("takeaway-fumble").expected.event.kind).toBe("FUMBLE");
    for (const n of ["bills-td", "bills-fg", "bills-safety", "final-win"]) {
      const ev = run(caseByName(n)).event;
      expect(ev).not.toBeNull();
      expect(ev).not.toHaveProperty("kind");
    }
  });

  it("opponent scores and own-fumble recoveries are not events", () => {
    // HOU TD 4018726602081 at 18:29:35Z, Bills own fumble recovery 4018726603768 at 19:49:30Z
    // 443 s after the Bills TD: its PAT (600 s window) is still the newest Bills event, never the HOU TD.
    expect(at(summaryHou, "401872660", plusS("2026-09-13T18:29:35Z", 10)).event).toEqual({ id: "4018726601885-pat", type: "PAT" });
    expect(at(summaryHou, "401872660", plusS("2026-09-13T19:49:30Z", 10)).event).toBeNull();
  });

  it("other real summaries map without throwing", () => {
    expectValidContract(at(summaryNeBuf, "401872971", "2026-10-04T18:00:00Z"));
    expectValidContract(at(summaryLive, "401873096", "2026-12-04T03:30:00Z"));
  });
});

describe("redZoneOver", () => {
  const sit = (lastPlay: Json, possessionText = "NE 8"): Json => ({ lastPlay, possessionText, isRedZone: true });
  const snap = { type: { text: "Rush" }, start: { team: { id: "2" } }, end: { team: { id: "2" } } };

  it("a normal snap inside the 20 is not over", () => {
    expect(redZoneOver(sit(snap), "NE")).toBe(false);
  });
  it("a scoring play is over (scoringPlay or scoreValue)", () => {
    expect(redZoneOver(sit({ ...snap, scoringPlay: true }), "NE")).toBe(true);
    expect(redZoneOver(sit({ ...snap, scoreValue: 3 }), "NE")).toBe(true);
  });
  it("kick, score and turnover play types are over", () => {
    for (const t of ["Field Goal Good", "Extra Point Good", "Two-Point Pass", "Kickoff", "Rushing Touchdown", "Pass Interception Return", "Punt", "Safety", "Turnover on Downs"])
      expect(redZoneOver(sit({ ...snap, type: { text: t } }), "NE"), t).toBe(true);
  });
  it("a fumble is over unless the offence kept it", () => {
    expect(redZoneOver(sit({ type: { text: "Fumble Recovery (Opponent)" } }), "NE")).toBe(true); // no teams given
    expect(redZoneOver(sit({ ...snap, type: { text: "Fumble Recovery (Own)" } }), "NE")).toBe(false);
    expect(redZoneOver(sit({ type: { text: "Fumble Recovery (Opponent)" }, start: { team: { id: "2" } }, end: { team: { id: "17" } } }), "NE")).toBe(true);
  });
  it("a possession change is over", () => {
    expect(redZoneOver(sit({ ...snap, end: { team: { id: "17" } } }), "NE")).toBe(true);
    expect(redZoneOver(sit({ type: { text: "Rush" }, start: { team: { id: "2" } } }), "NE")).toBe(false); // one team missing: ignored
  });
  it("the spot decides: inside the opponent 20 only", () => {
    expect(redZoneOver(sit(snap, "NE 8"), "NE")).toBe(false);
    expect(redZoneOver(sit(snap, "NE 20"), "NE")).toBe(false);
    expect(redZoneOver(sit(snap, "NE 35"), "NE")).toBe(true);
    expect(redZoneOver(sit(snap, "BUF 40"), "NE")).toBe(true);
    expect(redZoneOver(sit(snap, "50"), "NE")).toBe(false);
    expect(redZoneOver(sit(snap, "garbage"), "NE")).toBe(false);
  });
  it("missing lastPlay and situation are tolerated", () => {
    expect(redZoneOver({ possessionText: "NE 8" }, "NE")).toBe(false);
    expect(redZoneOver({}, "NE")).toBe(false);
  });
});

describe("redZoneOver: stoppages and the missing spot", () => {
  const snap = { type: { text: "Rush" }, start: { team: { id: "2" } }, end: { team: { id: "2" } } };
  const tv = { id: "9", type: { text: "Official Timeout" }, start: { team: { id: "2" } }, end: { team: { id: "2" } } };
  const summaryWith = (...plays: Json[]): Json => ({
    drives: { previous: [{ plays: plays.map((p, i) => ({ id: `401${i + 1}`, sequenceNumber: String((i + 1) * 100), ...p })) }] },
  });

  it("isRedZone with no possessionText is over", () => {
    expect(redZoneOver({ lastPlay: snap, isRedZone: true }, "NE")).toBe(true);
    expect(redZoneOver({ lastPlay: snap, isRedZone: true, possessionText: "" }, "NE")).toBe(true);
    expect(redZoneOver({ lastPlay: snap, isRedZone: true, possessionText: "NE 8" }, "NE")).toBe(false);
  });
  it("a stoppage lastPlay is skipped: the latest real play in the summary decides", () => {
    const sit = { lastPlay: tv, isRedZone: true, possessionText: "NE 8" };
    for (const t of ["Official Timeout", "Timeout", "Two-minute warning", "End Period", "End of Half"]) {
      expect(redZoneOver({ ...sit, lastPlay: { ...tv, type: { text: t } } }, "NE", summaryWith({ ...snap, type: { text: "Passing Touchdown" } })), t).toBe(true);
    }
    expect(redZoneOver(sit, "NE", summaryWith({ ...snap, type: { text: "Passing Touchdown" } }, tv))).toBe(true);
    expect(redZoneOver(sit, "NE", summaryWith({ ...snap, type: { text: "Kickoff" } }, snap, tv))).toBe(false); // a snap after the kick
    expect(redZoneOver(sit, "NE", summaryWith(tv))).toBe(false); // only stoppages: falls back to lastPlay
    expect(redZoneOver(sit, "NE")).toBe(false); // no summary: plain lastPlay rules
  });
  it("a real lastPlay wins over an older summary", () => {
    const sit = { lastPlay: snap, isRedZone: true, possessionText: "NE 8" };
    expect(redZoneOver(sit, "NE", summaryWith({ ...snap, type: { text: "Pass Interception Return" } }))).toBe(false);
  });
});

describe("brk (stoppage label)", () => {
  const withLp = (lp: Json, mutate?: (c: Case) => void) => {
    const c = caseByName("live-bills-ball");
    c.scoreboard.events[0].competitions[0].situation.lastPlay = { id: "401873105999", team: { id: "2" }, ...lp };
    mutate?.(c);
    return run(c);
  };

  it("maps each stoppage type", () => {
    expect(withLp({ type: { text: "Official Timeout" }, text: "Official Timeout at 05:16." }).brk).toBe("tv");
    expect(withLp({ type: { text: "Two-minute warning" }, text: "Two-Minute Warning" }).brk).toBe("2min");
    expect(withLp({ type: { text: "End Period" }, text: "END QUARTER 1" }).brk).toBe("end1");
    expect(withLp({ type: { text: "End Period" }, text: "END QUARTER 3" }).brk).toBe("end3");
    expect(withLp({ type: { text: "End Period" }, text: "END QUARTER 4" }).brk).toBe("end4");
    expect(withLp({ type: { text: "End Period" }, text: "", period: { number: 3 } }).brk).toBe("end3"); // period fallback
    expect(withLp({ type: { text: "End Period" }, text: "END QUARTER 2" })).not.toHaveProperty("brk");
    expect(withLp({ type: { text: "End Period" }, text: "" })).not.toHaveProperty("brk"); // quarter unknown
  });
  it("Timeout: the caller comes from the text, not lastPlay.team (the team with the ball)", () => {
    expect(withLp({ type: { text: "Timeout" }, text: "Timeout #1 by NE at 09:05.", team: { id: "2" } }).brk).toBe("to_opp");
    expect(withLp({ type: { text: "Timeout" }, text: "Timeout #1 by BUF at 00:46.", team: { id: "17" } }).brk).toBe("to_buf");
    // ESPN's own abbreviations ("HST", "LA") never match ours exactly: anything not BUF is the opponent.
    expect(withLp({ type: { text: "Timeout" }, text: "Timeout #2 by HST at 00:46." }).brk).toBe("to_opp");
    expect(withLp({ type: { text: "Timeout" }, text: "Timeout #2 by the officials." })).not.toHaveProperty("brk");
    expect(withLp({ type: { text: "Timeout" }, text: "Timeout at 00:46." })).not.toHaveProperty("brk"); // unparseable
    expect(withLp({ type: { text: "Timeout" } })).not.toHaveProperty("brk");
  });
  it("absent for real plays, halftime, End of Half, and when not live", () => {
    expect(withLp({ type: { text: "Rush" }, text: "J.Cook up the middle" })).not.toHaveProperty("brk");
    expect(withLp({ type: { text: "End of Half" }, text: "END QUARTER 2" })).not.toHaveProperty("brk");
    expect(run(caseByName("halftime"))).not.toHaveProperty("brk");
    for (const n of ["pregame-week", "final-win", "final-loss", "bye-week"]) expect(run(caseByName(n)), n).not.toHaveProperty("brk");
    const half = withLp({ type: { text: "Official Timeout" } }, (c) => {
      c.scoreboard.events[0].competitions[0].status.type = { name: "STATUS_HALFTIME", state: "in", shortDetail: "Halftime" };
    });
    expect(half.q).toBe("HALF");
    expect(half).not.toHaveProperty("brk");
  });
  it("only the brk-* fixture cases carry brk", () => {
    for (const [path, c] of Object.entries(cases)) {
      const name = path.replace(/^.*\/(.+)\.json$/, "$1");
      expect("brk" in run(c), name).toBe(name.startsWith("brk-"));
    }
  });
  it("breakOf tolerates missing input", () => {
    expect(breakOf(null)).toBeUndefined();
    expect(breakOf({ type: { text: "Timeout" } })).toBeUndefined();
    expect(breakOf({ type: { text: "Timeout" }, text: "Timeout #1 by NE" })).toBe("to_opp");
  });
  it("the latest play is the higher sequence of the summary's last play and lastPlay", () => {
    // Summary ahead of the scoreboard: its newer Official Timeout shows TV BREAK although lastPlay is the TD before it.
    const c = caseByName("bills-td");
    const sit = c.scoreboard.events[0].competitions[0].situation;
    sit.lastPlay = { id: "401873105640", type: { text: "Passing Touchdown" }, team: { id: "2" } };
    const cur = c.summary.drives.current.plays;
    cur.push({ ...cur[cur.length - 1], id: "401873105660", sequenceNumber: "66000", type: { text: "Official Timeout" }, text: "Official Timeout at 09:00." });
    expect(run(c).brk).toBe("tv");
    // Scoreboard ahead (the usual case): its newer real play clears the label the summary still has.
    sit.lastPlay = { id: "401873105670", type: { text: "Rush" }, team: { id: "2" } };
    expect(run(c)).not.toHaveProperty("brk");
    // ... and a newer stoppage on the scoreboard shows although the summary ends on a real play.
    cur.pop();
    sit.lastPlay = { id: "401873105670", type: { text: "Timeout" }, text: "Timeout #1 by BUF at 08:59.", team: { id: "2" } };
    expect(run(c).brk).toBe("to_buf");
  });
});

describe("PAT / 2PT events", () => {
  const tdText = "J.Allen pass deep right to K.Coleman for 31 yards, TOUCHDOWN.";
  /** bills-td with the TD play's text replaced (drives and scoringPlays); wallclock 23:09:00Z. */
  const withTdText = (text: string, scoringText = text) => {
    const c = caseByName("bills-td");
    for (const d of c.summary.drives.previous) for (const p of d.plays) if (p.id === "401873105640") p.text = text;
    c.summary.scoringPlays[0].text = scoringText;
    return c;
  };
  const tdWall = Date.parse("2026-12-06T23:09:00Z");

  it("patOf: good kicks and successful conversions only", () => {
    expect(patOf(`${tdText} T.Bass extra point is GOOD, Center-R.Ferguson, Holder-S.Martin.`)).toBe("PAT");
    expect(patOf("Dalton Kincaid 7 Yd pass from Josh Allen (Tyler Bass Kick)")).toBe("PAT");
    expect(patOf(`${tdText} TWO-POINT CONVERSION ATTEMPT. J.Cook rushes up the middle. ATTEMPT SUCCEEDS.`)).toBe("2PT");
    expect(patOf("James Cook 2 Yd Run (Josh Allen Pass to Khalil Shakir for Two-Point Conversion)")).toBe("2PT");
    for (const bad of [
      tdText,
      `${tdText} T.Bass extra point is No Good, Wide Right, Center-R.Ferguson, Holder-S.Martin.`,
      `${tdText} T.Bass extra point is BLOCKED (C.Barmore), Center-R.Ferguson.`,
      `${tdText} TWO-POINT CONVERSION ATTEMPT. J.Allen pass to K.Shakir is incomplete. ATTEMPT FAILS.`,
      "Dalton Kincaid 7 Yd pass from Josh Allen (Kick failed)",
      "James Cook 2 Yd Run (Two-Point Pass Conversion Failed)",
      `${tdText} T.Bass extra point is Aborted.`,
      "",
    ])
      expect(patOf(bad), bad).toBeNull();
    // pointAfterAttempt is the fallback when the text says nothing about the try
    expect(patOf(tdText, { id: "61", text: "Extra Point Good", value: 1 })).toBe("PAT");
    expect(patOf(tdText, { id: "15", text: "Two Point Pass", value: 2 })).toBe("2PT");
    expect(patOf(tdText, { id: "15", text: "Two Point Pass", value: 0 })).toBeNull();
    expect(patOf(tdText, { id: "0", text: "Not Available" })).toBeNull();
    expect(patOf(`${tdText} T.Bass extra point is No Good.`, { id: "61", text: "Extra Point Good", value: 1 })).toBeNull(); // text first
        // Only the text after the last TOUCHDOWN counts: a blocked punt returned for a TD still has a good kick.
    expect(patOf("T.Morstead punt is BLOCKED by T.Johnson, recovered by BUF-T.Johnson, TOUCHDOWN. T.Bass extra point is GOOD.")).toBe("PAT");
  });

  it("the PAT replaces its TD once ESPN appends it, with its own 600 s window from the TD wallclock", () => {
    const c = withTdText(`${tdText} T.Bass extra point is GOOD, Center-R.Ferguson, Holder-S.Martin.`);
    expect(run(c, tdWall + 60_000).event).toEqual({ id: "401873105640-pat", type: "PAT" });
    expect(run(c, tdWall + (EVENT_WINDOW_S + 60) * 1000).event).toEqual({ id: "401873105640-pat", type: "PAT" }); // TD alone would be gone
    expect(run(c, tdWall + PAT_WINDOW_S * 1000).event).toEqual({ id: "401873105640-pat", type: "PAT" });
    expect(run(c, tdWall + (PAT_WINDOW_S + 1) * 1000).event).toBeNull();
    expect(run(withTdText(tdText), tdWall + 60_000).event).toEqual({ id: "401873105640", type: "TD" });
  });

  it("a failed try gives no event beyond the TD", () => {
    const failed = withTdText(`${tdText} T.Bass extra point is No Good, Wide Left.`, "x (Kick failed)");
    expect(run(failed, tdWall + 60_000).event).toEqual({ id: "401873105640", type: "TD" });
    expect(run(failed, tdWall + 300_000).event).toBeNull();
  });

  it("pointAfterAttempt on the TD play is the fallback", () => {
    const c = withTdText(tdText);
    for (const d of c.summary.drives.previous)
      for (const p of d.plays) if (p.id === "401873105640") p.pointAfterAttempt = { id: "61", text: "Extra Point Good", value: 1 };
    expect(run(c, tdWall + 60_000).event).toEqual({ id: "401873105640-pat", type: "PAT" });
  });

  it("the scoringPlays text is used only when the TD play is missing from the drives", () => {
    const c = withTdText(tdText, "Keon Coleman 31 Yd pass from Josh Allen (Tyler Bass Kick)");
    expect(run(c, tdWall + 60_000).event).toEqual({ id: "401873105640", type: "TD" }); // drive text wins
    c.summary.drives.previous[0].plays = c.summary.drives.previous[0].plays.filter((p: Json) => p.id !== "401873105640");
    expect(run(c, tdWall + 60_000).event).toMatchObject({ id: "401873105640-pat", type: "PAT" });
  });

  it("any later Bills event beats the PAT", () => {
    const c = withTdText(`${tdText} T.Bass extra point is GOOD.`);
    const now = tdWall + 200_000;
    const fg = {
      id: "401873105700", sequenceNumber: "70000", type: { id: "59", text: "Field Goal Good" }, text: "FG", scoringPlay: true,
      wallclock: new Date(now - 10_000).toISOString().replace(/\.\d+Z$/, "Z"), start: { team: { id: "2" } }, end: { team: { id: "2" } },
      scoringType: { name: "field-goal" },
    };
    c.summary.drives.current.plays.push(fg);
    c.summary.scoringPlays.push({ id: fg.id, type: fg.type, team: { id: "2" }, scoringType: fg.scoringType });
    expect(run(c, now).event).toEqual({ id: "401873105700", type: "FG" });
  });

  it("only for a Bills touchdown, and never from the lastPlay fallback", () => {
    expect(run(caseByName("opp-td")).event).toBeNull(); // NE TD with a good PAT
    const c = caseByName("summary-missing");
    c.scoreboard.events[0].competitions[0].situation.lastPlay = {
      id: "77", type: { text: "Passing Touchdown" }, team: { id: "2" }, text: "x, TOUCHDOWN. T.Bass extra point is GOOD.",
    };
    expect(run(c).event).toEqual({ id: "77", type: "TD" });
  });
});
