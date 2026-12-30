/** Pure mappers for /v2/place and /v2/local, on real Open-Meteo captures (2026-12-30, postcode lists trimmed). */
import { describe, expect, it } from "vitest";
import { parseLatLon, roundCoord } from "../src/geo";
import { asciiName, mapPlace } from "../src/place";
import { currentDays, mapWx, wxUrl } from "../src/wx";

import g10001 from "./fixtures/wx/geo-10001.json";
import g60601 from "./fixtures/wx/geo-60601.json";
import g99501 from "./fixtures/wx/geo-99501.json";
import g96813 from "./fixtures/wx/geo-96813.json";
import g00501 from "./fixtures/wx/geo-00501.json";
import g20001 from "./fixtures/wx/geo-20001.json";
import g99999 from "./fixtures/wx/geo-99999.json";
import nyc from "./fixtures/wx/wx-nyc.json";
import honolulu from "./fixtures/wx/wx-honolulu.json";

const copy = (x: unknown) => structuredClone(x) as any;
/** 2026-12-30 14:15 in New York. */
const NOW_S = Date.parse("2026-12-30T19:15:00Z") / 1000;

describe("mapPlace", () => {
  it.each([
    ["10001", g10001, "New York, NY", 40.71, -74.01],
    ["60601", g60601, "Chicago, IL", 41.85, -87.65],
    ["99501", g99501, "Anchorage, AK", 61.22, -149.9],
    ["96813", g96813, "Honolulu, HI", 21.31, -157.86],
    ["00501", g00501, "Holtsville, NY", 40.82, -73.05],
    ["20001", g20001, "Washington, DC", 38.9, -77.04],
  ])("%s", (zip, fixture, name, lat, lon) => {
    expect(mapPlace(fixture, zip)).toEqual({ name, lat, lon });
  });

  it("unknown ZIP (the reply has no results key) -> null", () => {
    expect(mapPlace(g99999, "99999")).toBeNull();
    expect(mapPlace({ results: [], generationtime_ms: 1 }, "99999")).toBeNull();
  });

  const one = (over: object) => ({ results: [{ ...copy(g10001).results[0], ...over }] });

  it("drops results outside the US and results whose postcodes lack the ZIP", () => {
    expect(mapPlace(one({ country_code: "DE" }), "10001")).toBeNull();
    expect(mapPlace(one({ postcodes: ["10002"] }), "10001")).toBeNull();
    expect(mapPlace(one({ postcodes: undefined }), "10001")?.name).toBe("New York, NY");
  });

  it("prefers a town that lists the ZIP over a park and over a result without postcodes", () => {
    const town = copy(g10001).results[0];
    const results = [
      { ...town, name: "No Codes", postcodes: undefined },
      { ...town, name: "Some Park", feature_code: "PRK" },
      town,
    ];
    expect(mapPlace({ results }, "10001")?.name).toBe("New York, NY");
  });

  it("unknown or missing admin1 -> town only", () => {
    expect(mapPlace(one({ admin1: "Somewhere" }), "10001")?.name).toBe("New York");
    expect(mapPlace(one({ admin1: undefined }), "10001")?.name).toBe("New York");
  });

  it("folds to printable ASCII, at most 40 characters with the state", () => {
    expect(mapPlace(one({ name: "Cañon City", admin1: "Colorado" }), "10001")?.name).toBe("Canon City, CO");
    expect(asciiName("Līhuʻe")).toBe("Lihue");
    expect(asciiName("Coeur d’Alene")).toBe("Coeur d'Alene");
    const long = mapPlace(one({ name: "A".repeat(60) }), "10001")!.name;
    expect(long).toHaveLength(40);
    expect(long.endsWith(", NY")).toBe(true);
  });

  it("-0 coordinates come out as 0", () => {
    expect(Object.is(mapPlace(one({ latitude: -0.001 }), "10001")!.lat, 0)).toBe(true);
  });

  it.each([
    ["not an object", "oops"],
    ["empty object", {}],
    ["an error body", { error: true, reason: "x" }],
    ["results not a list", { results: {} }],
    ["a result that is not an object", { results: [1] }],
    ["no latitude", one({ latitude: undefined })],
    ["latitude out of range", one({ latitude: 200 })],
    ["no name", one({ name: undefined })],
  ])("throws on %s", (_n, raw) => {
    expect(() => mapPlace(raw, "10001")).toThrow();
  });
});

describe("coordinates", () => {
  it("rounds to 2 decimals; -0.00 is 0.00", () => {
    expect(roundCoord("40.7128", 90)).toBe("40.71");
    expect(roundCoord("-74.006", 180)).toBe("-74.01");
    expect(roundCoord("-0.001", 90)).toBe("0.00");
    expect(roundCoord("-0", 90)).toBe("0.00");
  });

  it.each([null, "", "abc", "90.01", "1e1", "NaN", "Infinity", "0x10", "40,7"])("rejects %s", (raw) => {
    expect(roundCoord(raw, 90)).toBeNull();
  });

  it("needs both", () => {
    expect(parseLatLon(new URLSearchParams("lat=1"))).toBeNull();
    expect(parseLatLon(new URLSearchParams("lat=1&lon=181"))).toBeNull();
    expect(parseLatLon(new URLSearchParams("lat=1&lon=2"))).toEqual({ lat: "1.00", lon: "2.00" });
  });
});

describe("mapWx", () => {
  it("asks for Fahrenheit, mph, local time and one spare day", () => {
    const u = new URL(wxUrl({ lat: "40.71", lon: "-74.01" }));
    expect(u.origin + u.pathname).toBe("https://api.open-meteo.com/v1/forecast");
    expect(Object.fromEntries(u.searchParams)).toEqual({
      latitude: "40.71",
      longitude: "-74.01",
      current: "temperature_2m,apparent_temperature,relative_humidity_2m,wind_speed_10m,weather_code,is_day",
      daily: "weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max",
      timezone: "auto",
      forecast_days: "4",
      temperature_unit: "fahrenheit",
      wind_speed_unit: "mph",
    });
  });

  it("maps the New York capture", () => {
    const wx = mapWx(nyc, NOW_S);
    expect(wx.at).toBe(NOW_S);
    expect(wx.utcOffset).toBe(-18000);
    expect(wx.cur).toEqual({ t: 42, feels: 33, rh: 64, wind: 12, code: 0, day: true });
    expect(currentDays(wx, NOW_S)).toEqual([
      { dow: "WED", hi: 43, lo: 32, code: 73, pop: 93 },
      { dow: "THU", hi: 42, lo: 31, code: 3, pop: 0 },
      { dow: "FRI", hi: 45, lo: 32, code: 3, pop: 2 },
    ]);
  });

  it("maps the Honolulu capture", () => {
    const wx = mapWx(honolulu, NOW_S);
    expect(wx.cur).toEqual({ t: 75, feels: 72, rh: 54, wind: 13, code: 1, day: true });
    expect(currentDays(wx, NOW_S)?.map((d) => d.dow)).toEqual(["WED", "THU", "FRI"]);
  });

  it("daily starts at the place's own today, across its midnight", () => {
    const wx = mapWx(nyc, NOW_S);
    const at = (iso: string) => currentDays(wx, Date.parse(iso) / 1000)?.map((d) => d.dow);
    expect(at("2026-12-31T04:59:59Z")).toEqual(["WED", "THU", "FRI"]); // 23:59 there, already Thursday in UTC
    expect(at("2026-12-31T05:00:00Z")).toEqual(["THU", "FRI", "SAT"]);
    expect(currentDays(wx, Date.parse("2027-01-01T05:00:00Z") / 1000)).toBeNull(); // fewer than 3 days left
  });

  it("missing optional numbers -> null", () => {
    const raw = copy(nyc);
    delete raw.current.apparent_temperature;
    raw.current.relative_humidity_2m = null;
    delete raw.current.wind_speed_10m;
    raw.daily.temperature_2m_max = [null, null, null, null];
    delete raw.daily.temperature_2m_min;
    delete raw.daily.precipitation_probability_max;
    const wx = mapWx(raw, NOW_S);
    expect(wx.cur).toEqual({ t: 42, feels: null, rh: null, wind: null, code: 0, day: true });
    expect(currentDays(wx, NOW_S)![0]).toEqual({ dow: "WED", hi: null, lo: null, code: 73, pop: null });
  });

  it("a spare day without a code is just dropped", () => {
    const raw = copy(nyc);
    raw.daily.weather_code[3] = null;
    expect(mapWx(raw, NOW_S).days).toHaveLength(3);
  });

  it.each([
    ["not an object", () => "oops"],
    ["no current block", (r: any) => (delete r.current, r)],
    ["no temperature", (r: any) => (delete r.current.temperature_2m, r)],
    ["no weather code", (r: any) => ((r.current.weather_code = null), r)],
    ["no daily code", (r: any) => ((r.daily.weather_code[1] = null), r)],
    ["no UTC offset", (r: any) => (delete r.utc_offset_seconds, r)],
    ["bad daily date", (r: any) => ((r.daily.time[0] = "x"), r)],
    ["daily too short", (r: any) => ((r.daily.time = r.daily.time.slice(0, 2)), r)],
  ])("throws on %s", (_n, mutate) => {
    expect(() => mapWx(mutate(copy(nyc)), NOW_S)).toThrow();
  });
});
