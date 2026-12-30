/** Open-Meteo forecast -> current conditions and 3 days (Fahrenheit, mph, whole numbers). */
import { SourceError, isObj } from "./http";
import type { LatLon } from "./geo";

export interface Day {
  dow: string;
  hi: number | null;
  lo: number | null;
  code: number;
  pop: number | null;
}

/** What is kept for a place. `days` has one day to spare, so a copy kept past local midnight still has 3. */
export interface Wx {
  at: number;
  utcOffset: number;
  cur: { t: number; feels: number | null; rh: number | null; wind: number | null; code: number; day: boolean };
  days: (Day & { date: string })[];
}

export function wxUrl(q: LatLon): string {
  const p = new URLSearchParams({
    latitude: q.lat,
    longitude: q.lon,
    current: "temperature_2m,apparent_temperature,relative_humidity_2m,wind_speed_10m,weather_code,is_day",
    daily: "weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max",
    timezone: "auto",
    forecast_days: "4",
    temperature_unit: "fahrenheit",
    wind_speed_unit: "mph",
  });
  return `https://api.open-meteo.com/v1/forecast?${p}`;
}

const DOW = ["SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"];

const optInt = (x: unknown): number | null => (typeof x === "number" && Number.isFinite(x) ? Math.round(x) + 0 : null);

function reqInt(x: unknown, what: string): number {
  const n = optInt(x);
  if (n === null) throw new SourceError(`missing ${what}`);
  return n;
}

/** The 3 days from the place's own today, or null if the copy no longer reaches that far. */
export function currentDays(wx: Wx, nowS: number): Day[] | null {
  const today = new Date((nowS + wx.utcOffset) * 1000).toISOString().slice(0, 10);
  const days = wx.days.filter((d) => d.date >= today).slice(0, 3);
  return days.length === 3 ? days.map(({ date: _date, ...day }) => day) : null;
}

/** Throws SourceError when a required field is missing; optional numbers become null. */
export function mapWx(raw: unknown, nowS: number): Wx {
  if (!isObj(raw) || !isObj(raw.current) || !isObj(raw.daily)) throw new SourceError("unexpected shape");
  const c = raw.current;
  const d = raw.daily;
  const cur = {
    t: reqInt(c.temperature_2m, "temperature"),
    feels: optInt(c.apparent_temperature),
    rh: optInt(c.relative_humidity_2m),
    wind: optInt(c.wind_speed_10m),
    code: reqInt(c.weather_code, "weather code"),
    day: c.is_day === 1,
  };

  const column = (x: unknown): unknown[] => (Array.isArray(x) ? x : []);
  const codes = column(d.weather_code), hi = column(d.temperature_2m_max), lo = column(d.temperature_2m_min);
  const pop = column(d.precipitation_probability_max);
  const days: Wx["days"] = [];
  for (const [i, date] of column(d.time).entries()) {
    const ms = typeof date === "string" && /^\d{4}-\d{2}-\d{2}$/.test(date) ? Date.parse(date) : NaN;
    if (!Number.isFinite(ms)) throw new SourceError("bad daily date");
    const code = optInt(codes[i]);
    if (code === null) break; // the list ends at the first day without a code
    days.push({ date: date as string, dow: DOW[new Date(ms).getUTCDay()]!, hi: optInt(hi[i]), lo: optInt(lo[i]), code, pop: optInt(pop[i]) });
  }

  const wx: Wx = { at: nowS, utcOffset: reqInt(raw.utc_offset_seconds, "UTC offset"), cur, days };
  if (!currentDays(wx, nowS)) throw new SourceError("daily does not cover 3 days");
  return wx;
}
