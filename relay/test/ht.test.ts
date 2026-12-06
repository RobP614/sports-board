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
});
