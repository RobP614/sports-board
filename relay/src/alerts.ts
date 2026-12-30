/** NWS active alerts for a point -> the warnings, watches and advisories the board shows (merged and ordered). */
import { SourceError, isObj } from "./http";
import type { LatLon } from "./geo";

export type Level = "warning" | "watch" | "advisory";

export interface Alert {
  id: string;
  event: string;
  level: Level;
  fast: boolean;
  from: number;
  until: number; // 0: no end given
}

export const MAX_ALERTS = 3;
const MAX_EVENT_LEN = 40;
const LEVELS: readonly Level[] = ["warning", "watch", "advisory"];
/** Events (without their last word) that are never shown: marine, surf and beach, air. */
const LEFT_OUT = new Set([
  "small craft", "gale", "storm", "hurricane force wind", "hazardous seas", "heavy freezing spray", "freezing spray", "brisk wind",
  "rough bar", "special marine", "low water", "marine dense fog", "marine dense smoke",
  "high surf", "rip current",
  "air stagnation", "air quality",
]);
const FAST = new Set(["tornado warning", "severe thunderstorm warning", "flash flood warning", "snow squall warning"]);
const SEVERITY = ["Extreme", "Severe", "Moderate", "Minor"];
/** P-VTEC /class.action.office.phenomenon.significance.number. ... Hydrologic (/00000...) strings do not match. */
const VTEC_RE = /^\/[OTEX]\.([A-Z]{3})\.([A-Z]{4})\.([A-Z]{2})\.([A-Z])\.(\d{4})\./;
const OVER = new Set(["CAN", "EXP", "UPG"]);
const SIGNIFICANCE: Record<Level, string> = { warning: "W", watch: "A", advisory: "Y" };

export function alertsUrl(q: LatLon): string {
  return `https://api.weather.gov/alerts/active?point=${q.lat},${q.lon}&status=actual&message_type=alert,update`;
}

/** Epoch seconds, or 0 when absent or unreadable. */
function epoch(x: unknown): number {
  const ms = typeof x === "string" ? Date.parse(x) : NaN;
  return Number.isFinite(ms) ? Math.floor(ms / 1000) : 0;
}

/** The id from VTEC; "over" when every entry cancels, expires or upgrades; null without a usable entry. */
function readVtec(parameters: unknown, level: Level): { id: string; number: number } | "over" | null {
  const list = isObj(parameters) && Array.isArray(parameters.VTEC) ? parameters.VTEC : [];
  const all = list.flatMap((s) => {
    const m = typeof s === "string" ? VTEC_RE.exec(s) : null;
    return m ? [m] : [];
  });
  if (!all.length) return null;
  const live = all.filter((m) => !OVER.has(m[1]!));
  const m = live.find((x) => x[4] === SIGNIFICANCE[level]) ?? live[0];
  return m ? { id: `${m[2]}.${m[3]}.${m[4]}.${m[5]}`, number: Number(m[5]) } : "over";
}

interface Found extends Alert {
  number: number; // VTEC event number, -1 without VTEC
  severity: number;
}

function mapOne(f: unknown, nowS: number): Found | null {
  const p = isObj(f) && isObj(f.properties) ? f.properties : null;
  if (!p || typeof p.event !== "string") return null;
  const name = p.event.trim();
  if (!/^[ -~]+$/.test(name) || /\btest\b/i.test(name)) return null;
  const words = name.toLowerCase().split(/\s+/);
  const level = LEVELS.find((l) => l === words[words.length - 1]);
  if (!level || LEFT_OUT.has(words.slice(0, -1).join(" "))) return null;
  if (p.status !== undefined && p.status !== "Actual") return null;
  if (p.messageType === "Cancel" || p.urgency === "Past") return null;
  const until = epoch(p.ends);
  const expires = epoch(p.expires); // when the message runs out, not the event: never `until`
  if ((until && until <= nowS) || (expires && expires <= nowS)) return null;
  const vtec = readVtec(p.parameters, level);
  if (vtec === "over") return null;
  const event = name.toUpperCase().slice(0, MAX_EVENT_LEN);
  const severity = SEVERITY.indexOf(p.severity as string);
  return {
    id: vtec?.id ?? event,
    event,
    level,
    fast: FAST.has(words.join(" ")),
    from: epoch(p.onset) || epoch(p.effective),
    until,
    number: vtec?.number ?? -1,
    severity: severity < 0 ? SEVERITY.indexOf("Minor") : severity,
  };
}

/** One entry per event: highest number, earliest known start, latest end (open wins). */
function merge(a: Found, b: Found): Found {
  const top = b.number > a.number || (b.number === a.number && b.id > a.id) ? b : a;
  return {
    ...top,
    from: a.from && b.from ? Math.min(a.from, b.from) : a.from || b.from,
    until: a.until && b.until ? Math.max(a.until, b.until) : 0,
    severity: Math.min(a.severity, b.severity),
  };
}

const rank = (a: Alert) => (a.fast ? 0 : 1 + LEVELS.indexOf(a.level));

/** Every alert worth keeping, most urgent first. Not yet cut to MAX_ALERTS: see currentAlerts. */
export function mapAlerts(raw: unknown, nowS: number): Alert[] {
  if (!isObj(raw) || !Array.isArray(raw.features)) throw new SourceError("unexpected shape");
  const byEvent = new Map<string, Found>();
  for (const f of raw.features) {
    const a = mapOne(f, nowS);
    if (!a) continue;
    const seen = byEvent.get(a.event);
    byEvent.set(a.event, seen ? merge(seen, a) : a);
  }
  return [...byEvent.values()]
    .sort((a, b) => rank(a) - rank(b) || a.severity - b.severity || a.from - b.from || a.event.localeCompare(b.event))
    .map(({ number: _number, severity: _severity, ...alert }) => alert);
}

/** What to answer now: a kept list can hold alerts that have ended since. */
export function currentAlerts(alerts: Alert[], nowS: number): Alert[] {
  return alerts.filter((a) => !a.until || a.until > nowS).slice(0, MAX_ALERTS);
}
