import { describe, expect, it } from "vitest";
import { etDateKey, etDay, etHour, etTime } from "../src/et";

const ts = (iso: string) => Date.parse(iso) / 1000;

describe("et", () => {
  it("et_format", () => {
    const t = ts("2026-12-07T01:00:00Z");
    expect(etDay(t)).toBe("SUN 12/6");
    expect(etTime(t)).toBe("8:00 PM");
    expect(etHour(t)).toBe(20);
    expect(etDateKey(t)).toBe("2026-12-06");
  });

  it("et_format_across_dst", () => {
    const t = ts("2027-03-14T23:00:00Z");
    expect(etDay(t)).toBe("SUN 3/14");
    expect(etTime(t)).toBe("7:00 PM");
    expect(etHour(t)).toBe(19);
  });

  it("midnight hour is 0", () => {
    expect(etHour(ts("2026-12-07T05:00:00Z"))).toBe(0);
    expect(etDateKey(ts("2026-12-07T05:00:00Z"))).toBe("2026-12-07");
  });
});
