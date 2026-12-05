/** Eastern-time formatting helpers (all inputs are epoch seconds unless noted). */

const TZ = "America/New_York";

let fullFmt: Intl.DateTimeFormat | undefined;
let numFmt: Intl.DateTimeFormat | undefined;

function parts(ms: number): Record<string, string> {
  fullFmt ??= new Intl.DateTimeFormat("en-US", {
    timeZone: TZ,
    weekday: "short",
    month: "numeric",
    day: "numeric",
    hour: "numeric",
    minute: "2-digit",
    hour12: true,
  });
  const p: Record<string, string> = {};
  for (const part of fullFmt.formatToParts(new Date(ms))) p[part.type] = part.value;
  return p;
}

/** Day and time strings for an epoch-milliseconds instant (used by the Bills mapper). */
export function formatKickoff(ms: number): { day: string; time: string } {
  const p = parts(ms);
  return {
    day: `${(p.weekday ?? "").toUpperCase()} ${p.month}/${p.day}`,
    time: `${p.hour}:${p.minute} ${(p.dayPeriod ?? "").toUpperCase()}`,
  };
}

/** "SUN 12/6" */
export function etDay(tsS: number): string {
  return formatKickoff(tsS * 1000).day;
}

/** "8:00 PM" */
export function etTime(tsS: number): string {
  return formatKickoff(tsS * 1000).time;
}

function numeric(tsS: number): Record<string, string> {
  numFmt ??= new Intl.DateTimeFormat("en-CA", {
    timeZone: TZ,
    year: "numeric",
    month: "2-digit",
    day: "2-digit",
    hour: "2-digit",
    hourCycle: "h23",
  });
  const p: Record<string, string> = {};
  for (const part of numFmt.formatToParts(new Date(tsS * 1000))) p[part.type] = part.value;
  return p;
}

/** Hour of day 0-23 in Eastern time. */
export function etHour(tsS: number): number {
  return Number(numeric(tsS).hour) % 24;
}

/** "2026-12-06" (Eastern calendar date). */
export function etDateKey(tsS: number): string {
  const p = numeric(tsS);
  return `${p.year}-${p.month}-${p.day}`;
}
