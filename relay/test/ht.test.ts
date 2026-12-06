import { describe, expect, it } from "vitest";
import { parseSchedule, pickHtGames } from "../src/ht";
import type { Json } from "../src/types";

import scheduleRaw from "./fixtures/ahl/schedule-323.json";

const s = (iso: string): number => Math.floor(Date.parse(iso) / 1000);
const rows = () => parseSchedule(structuredClone(scheduleRaw) as Json, s("2026-12-05T20:00:00-05:00"));
const byId = (id: string) => rows().find((r) => r.gameId === id)!;

describe("parseSchedule", () => {
  it("parses all rows chronologically with inferred years", () => {
    const r = rows();
    expect(r).toHaveLength(72);
    expect(r[0].gameId).toBe("1029077");
    expect(r[0].dateKey).toBe("2026-10-02");
    expect(r[71].dateKey).toBe("2027-04-10");
  });
  it("reads a final home game", () => {
    expect(byId("1029448")).toMatchObject({ home: true, oppCode: "BEL", final: true, fin: "", usGoals: 3, oppGoals: 4 });
  });
  it("reads SO finals and away rows", () => {
    expect(byId("1029416")).toMatchObject({ fin: "SO", home: false, usGoals: 3, oppGoals: 2 });
    expect(byId("1029477")).toMatchObject({ final: false, home: false, oppCode: "HFD" });
  });
  it("guesses start from the time string", () => {
    expect(byId("1029477").guessStartS).toBe(s("2026-12-11T19:00:00-05:00"));
    expect(byId("1029494").guessStartS).toBe(s("2026-12-12T18:05:00-05:00"));
  });
  it("reads EDT times with the EDT offset", () => {
    expect(byId("1030043").guessStartS).toBe(s("2027-03-16T19:00:00-04:00"));
  });
  it("a live-looking row (clock status, numeric goals) is not final", () => {
    const j = structuredClone(scheduleRaw) as Json;
    const item = j[0].sections[0].data.find((x: Json) => x.row.game_id === "1029477");
    item.row.game_status = "08:05 3rd";
    item.row.home_goal_count = "2";
    item.row.visiting_goal_count = "1";
    const r = parseSchedule(j, s("2026-12-05T20:00:00-05:00")).find((x) => x.gameId === "1029477")!;
    expect(r.final).toBe(false);
    expect(r.fin).toBe("");
    expect(r.guessStartS).toBe(s("2026-12-11T19:00:00-05:00")); // unparseable time -> 19:00 ET
  });
  it("tolerates unknown opponent, numeric goals and missing prop", () => {
    const j = structuredClone(scheduleRaw) as Json;
    const data = j[0].sections[0].data;
    data[0].prop.visiting_team_city.teamLink = "99999";
    data[1].row.home_goal_count = 5;
    data[1].row.visiting_goal_count = 2;
    delete data[2].prop;
    const r = parseSchedule(j, s("2026-12-05T20:00:00-05:00"));
    expect(r).toHaveLength(72);
    expect(r[0].oppCode).toBe("");
    expect(r[2].oppCode).toBe("");
    const home1 = data[1].prop.home_team_city.teamLink === "323";
    expect(home1 ? r[1].usGoals : r[1].oppGoals).toBe(5);
  });
  it("throws on an unrecognised shape", () => {
    expect(() => parseSchedule({} as Json, 0)).toThrow();
    expect(() => parseSchedule([{ foo: 1 }] as Json, 0)).toThrow();
  });
});

describe("pickHtGames", () => {
  const pick = (iso: string) => {
    const p = pickHtGames(rows(), s(iso));
    return { current: p.current?.gameId ?? null, next: p.next?.gameId ?? null };
  };
  it("game day evening: finished game is current", () => {
    expect(pick("2026-12-05T20:00:00-05:00")).toEqual({ current: "1029448", next: "1029477" });
  });
  it("post window until 06:00 ET", () => {
    expect(pick("2026-12-06T05:30:00-05:00")).toEqual({ current: "1029448", next: "1029477" });
    expect(pick("2026-12-06T07:00:00-05:00")).toEqual({ current: null, next: "1029477" });
  });
  it("pre: today's unplayed game is current", () => {
    expect(pick("2026-12-11T12:00:00-05:00")).toEqual({ current: "1029477", next: "1029494" });
  });
  it("back-to-back: after midnight yesterday's final stays current, today's game is next", () => {
    const j = structuredClone(scheduleRaw) as Json;
    const item = j[0].sections[0].data.find((x: Json) => x.row.game_id === "1029416");
    item.row.game_status = "7:05 pm EST";
    item.row.home_goal_count = "-";
    item.row.visiting_goal_count = "-";
    const now = s("2026-11-29T03:00:00-05:00");
    const p = pickHtGames(parseSchedule(j, now), now);
    expect(p.current?.gameId).toBe("1029409");
    expect(p.next?.gameId).toBe("1029416");
  });
});
