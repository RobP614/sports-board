/** Real ESPN bodies captured during BUF @ NE (401873105) on 2026-12-06; see fixtures/espn-live-20261206/README.md. */
import { describe, expect, it } from "vitest";
import { PAT_WINDOW_S, buildBills, redZoneOver, redZonePlay } from "../src/map";
import { expectValidContract } from "./helpers";
import type { Json } from "../src/types";

import sb183104 from "./fixtures/espn-live-20261206/sb-183104.json";
import sum183104 from "./fixtures/espn-live-20261206/sum-183104.json";
import sb183137 from "./fixtures/espn-live-20261206/sb-183137.json";
import sum183137 from "./fixtures/espn-live-20261206/sum-183137.json";
import sb183445 from "./fixtures/espn-live-20261206/sb-183445.json";
import sum183445 from "./fixtures/espn-live-20261206/sum-183445.json";
import sb184604 from "./fixtures/espn-live-20261206/sb-184604.json";
import sb185420 from "./fixtures/espn-live-20261206/sb-185420.json";
import sum185420 from "./fixtures/espn-live-20261206/sum-185420.json";
import sb192106 from "./fixtures/espn-live-20261206/sb-192106.json";
import sum192106 from "./fixtures/espn-live-20261206/sum-192106.json";

/** File names are local (EST) capture times: 183104 = 18:31:04 EST (-05:00). */
const at = (hhmmss: string): number =>
  Date.parse(`2026-12-06T${hhmmss.slice(0, 2)}:${hhmmss.slice(2, 4)}:${hhmmss.slice(4, 6)}-05:00`);

const situationOf = (sb: Json): Json =>
  sb.events.find((e: Json) => e.id === "401873105").competitions[0].situation;

describe("real live captures 2026-12-06: red zone", () => {
  it("183104 (TD just logged, isRedZone still true, no possession): red zone off", () => {
    const out = buildBills({ scoreboard: sb183104, summary: sum183104 }, at("183104"));
    expectValidContract(out);
    expect(out.state).toBe("in");
    expect(out.redzone).toBe(false);
  });

  it("183137 (Official Timeout after the TD, isRedZone true, BUF possession, no spot): red zone off", () => {
    const sit = situationOf(sb183137);
    expect(sit.isRedZone).toBe(true); // the trap: ESPN still says red zone ...
    expect(sit.possession).toBe("2"); // ... with BUF on the ball
    for (const summary of [sum183137, undefined]) {
      const out = buildBills({ scoreboard: sb183137, summary }, at("183137"));
      expectValidContract(out);
      expect(out.poss).toBe("BUF");
      expect(out.redzone).toBe(false);
    }
  });

  it("183137: each part of the fix alone turns it off", () => {
    const sit = situationOf(sb183137);
    // (a) no spot, no summary
    expect(redZoneOver(sit, "NE")).toBe(true);
    // (b) with the summary the rules see the touchdown, not the Official Timeout (even with a spot)
    expect(redZonePlay(sit, sum183137, "401873105").type.text).toBe("Passing Touchdown");
    expect(redZoneOver({ ...sit, possessionText: "NE 8" }, "NE", sum183137, "401873105")).toBe(true);
    // without the summary and with a spot, the old rule would have shown it
    expect(redZoneOver({ ...sit, possessionText: "NE 8" }, "NE")).toBe(false);
  });

  it("184604 (End Period, BUF ball at its own 33): red zone off and valid", () => {
    const out = buildBills({ scoreboard: sb184604 }, at("184604"));
    expectValidContract(out);
    expect(out.redzone).toBe(false);
    expect(out.q).toBe("Q4");
  });

  it("183445 (kickoff after the PAT): valid, red zone off", () => {
    const out = buildBills({ scoreboard: sb183445, summary: sum183445 }, at("183445"));
    expectValidContract(out);
    expect(out.redzone).toBe(false);
  });
});

describe("real live captures 2026-12-06: brk", () => {
  it("183137 Official Timeout -> tv; 184604 End Period (END QUARTER 3, status already Q4 15:00) -> end3; real plays -> none", () => {
    expect(buildBills({ scoreboard: sb183137, summary: sum183137 }, at("183137")).brk).toBe("tv");
    expect(buildBills({ scoreboard: sb184604 }, at("184604")).brk).toBe("end3");
    expect(buildBills({ scoreboard: sb183104, summary: sum183104 }, at("183104"))).not.toHaveProperty("brk");
    expect(buildBills({ scoreboard: sb183445, summary: sum183445 }, at("183445"))).not.toHaveProperty("brk");
  });

  it("185420 Timeout by NE (lastPlay.team is BUF, the team with the ball) -> to_opp; red zone stays on", () => {
    expect(situationOf(sb185420).lastPlay.team.id).toBe("2");
    for (const summary of [sum185420, undefined]) {
      const out = buildBills({ scoreboard: sb185420, summary }, at("185420"));
      expectValidContract(out);
      expect(out.brk).toBe("to_opp");
      expect(out.spot).toBe("NE 5");
      expect(out.redzone).toBe(true); // a timeout inside the 20 does not end the red zone
    }
  });
});

describe("real live captures 2026-12-06: PAT", () => {
  const tdWall = Date.parse("2026-12-06T23:30:22Z"); // wallclock of TD play 4018731052718

  it("183104: no PAT (this summary lags the scoreboard: the TD play is not in it yet)", () => {
    const out = buildBills({ scoreboard: sb183104, summary: sum183104 }, at("183104"));
    expect(out.event).toBeNull();
  });

  it("183137: the TD play text ends at TOUCHDOWN. -> TD event; no PAT from it at any time", () => {
    expect(buildBills({ scoreboard: sb183137, summary: sum183137 }, at("183137")).event).toEqual({ id: "4018731052718", type: "TD" });
    expect(buildBills({ scoreboard: sb183137, summary: sum183137 }, tdWall + 300_000).event).toBeNull();
  });

  it("183445: the summary's TD play now carries the extra point -> PAT event 4018731052718-pat", () => {
    const out = buildBills({ scoreboard: sb183445, summary: sum183445 }, at("183445"));
    expect(at("183445") - tdWall).toBeGreaterThan(240_000); // past the TD's own window
    expect(out.event).toEqual({ id: "4018731052718-pat", type: "PAT" });
    expect(buildBills({ scoreboard: sb183445, summary: sum183445 }, tdWall + (PAT_WINDOW_S + 1) * 1000).event).toBeNull();
  });
});

describe("real live capture 192106: two-minute warning", () => {
  it("BUF 4th & Goal at NE 1 during the two-minute warning: brk 2min, red zone stays on", () => {
    for (const summary of [sum192106, undefined]) {
      const out = buildBills({ scoreboard: sb192106, summary }, at("192106"));
      expectValidContract(out);
      expect(out.brk).toBe("2min");
      expect(out.poss).toBe("BUF");
      expect(out.redzone).toBe(true);
    }
  });
});
