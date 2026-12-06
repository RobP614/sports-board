import { describe, expect, it } from "vitest";
import { AHL_IDS, AHL_TEAMS, NHL_TEAMS, oppBg } from "../src/teams";
import { DEFAULT_OPP_COLORS } from "../src/colors";
import ahlSchedule from "./fixtures/ahl/schedule-323.json";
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
  });

  it("opp_bg_is_hex", () => {
    expect(oppBg("nhl", "SEA")).toMatch(/^[0-9A-F]{6}$/);
    expect(oppBg("nhl", "XXX")).toBe(DEFAULT_OPP_COLORS.bg);
    expect(oppBg("ahl", "XXX")).toBe(DEFAULT_OPP_COLORS.bg);
    expect(oppBg("ahl", "HFD")).not.toBe(DEFAULT_OPP_COLORS.bg);
    expect(oppBg("ahl", "HFD")).toMatch(/^[0-9A-F]{6}$/);
  });

  it("has 32 AHL teams with valid hex", () => {
    expect(Object.keys(AHL_TEAMS)).toHaveLength(32);
    for (const t of Object.values(AHL_TEAMS)) {
      expect(t.color).toMatch(/^[0-9A-F]{6}$/);
      expect(t.alt).toMatch(/^[0-9A-F]{6}$/);
    }
  });

  it("ahl_ids_map_to_team_codes", () => {
    expect(Object.keys(AHL_IDS)).toHaveLength(32);
    expect(new Set(Object.values(AHL_IDS)).size).toBe(32);
    for (const code of Object.values(AHL_IDS)) expect(AHL_TEAMS).toHaveProperty(code);
    expect(AHL_IDS["323"]).toBe("ROC");
    expect(AHL_IDS["307"]).toBe("HFD");
  });

  it("every_ahl_schedule_opponent_id_is_known", () => {
    const rows = (ahlSchedule as any)[0].sections[0].data as { prop: Record<string, { teamLink: string }> }[];
    expect(rows.length).toBeGreaterThan(0);
    const missing = new Set<string>();
    for (const r of rows)
      for (const k of ["home_team_city", "visiting_team_city"]) {
        const id = r.prop[k].teamLink;
        if (!(id in AHL_IDS)) missing.add(id);
      }
    expect([...missing]).toEqual([]);
  });
});
