import { describe, expect, it } from "vitest";
import { AHL_TEAMS, NHL_TEAMS, oppBg } from "../src/teams";
import { DEFAULT_OPP_COLORS } from "../src/colors";
import schedule from "./fixtures/nhl/club-schedule-season-BUF.json";

describe("teams", () => {
  it("every_schedule_opponent_has_colors", () => {
    const games = (schedule as { games: { homeTeam: { abbrev: string }; awayTeam: { abbrev: string } }[] }).games;
    expect(games.length).toBeGreaterThan(0);
    const missing = new Set<string>();
    for (const g of games) for (const a of [g.homeTeam.abbrev, g.awayTeam.abbrev]) if (!(a in NHL_TEAMS)) missing.add(a);
    expect([...missing]).toEqual([]);
  });

  it("has 32 NHL teams with valid hex", () => {
    expect(Object.keys(NHL_TEAMS)).toHaveLength(32);
    for (const t of Object.values(NHL_TEAMS)) {
      expect(t.color).toMatch(/^[0-9A-F]{6}$/);
      expect(t.alt).toMatch(/^[0-9A-F]{6}$/);
    }
    expect(AHL_TEAMS).toEqual({});
  });

  it("opp_bg_is_hex", () => {
    expect(oppBg("nhl", "SEA")).toMatch(/^[0-9A-F]{6}$/);
    expect(oppBg("nhl", "XXX")).toBe(DEFAULT_OPP_COLORS.bg);
    expect(oppBg("ahl", "ROC")).toBe(DEFAULT_OPP_COLORS.bg);
  });
});
