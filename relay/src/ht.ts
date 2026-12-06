/** Amerks block from HockeyTech (AHL) — parsers are pure; I/O lives below. */
import { etDateKey, etHour } from "./et";
import { AHL_IDS } from "./teams";
import type { Json } from "./types";

const US_ID = "323";
/** A finished game stays current until this hour (ET) the next morning (SPEC: post until 06:00). */
const POST_UNTIL_HOUR = 6;
const DEFAULT_HOUR = 19;

/* ---------- parsers ---------- */

export interface HtRow {
  gameId: string;
  dateKey: string; // YYYY-MM-DD, ET
  guessStartS: number;
  home: boolean;
  oppCode: string;
  final: boolean;
  fin: "" | "OT" | "SO";
  usGoals: number;
  oppGoals: number;
}

const str = (x: unknown): string => (typeof x === "string" ? x : "");
const goals = (x: unknown): number => {
  const n = typeof x === "number" ? Math.trunc(x) : Number.parseInt(str(x), 10);
  return Number.isFinite(n) ? n : 0;
};

const MONTHS = ["jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"];
const DAYS = ["sun", "mon", "tue", "wed", "thu", "fri", "sat"];
const TZ_OFFSET: Record<string, number> = { EST: -5, EDT: -4, CST: -6, CDT: -5, MST: -7, MDT: -6, PST: -8, PDT: -7 };

const pad = (n: number): string => String(n).padStart(2, "0");

/** "Fri, Oct 2" -> {y,m(0-11),d}: the year in {Y-1,Y,Y+1} whose weekday matches, nearest nowS. Null if unparseable. */
function dateOf(raw: string, nowS: number): { y: number; m: number; d: number } | null {
  const mt = /^\s*([A-Za-z]{3})[A-Za-z]*,?\s+([A-Za-z]{3})[A-Za-z]*\s+(\d{1,2})\s*$/.exec(raw);
  if (!mt) return null;
  const wd = DAYS.indexOf(mt[1].toLowerCase());
  const m = MONTHS.indexOf(mt[2].toLowerCase());
  const d = Number(mt[3]);
  if (wd < 0 || m < 0 || d < 1 || d > 31) return null;
  const Y = Number(etDateKey(nowS).slice(0, 4));
  let best: number | null = null;
  let bestDist = Infinity;
  for (const y of [Y - 1, Y, Y + 1]) {
    const noon = Date.UTC(y, m, d, 12);
    const probe = new Date(noon);
    if (probe.getUTCMonth() !== m || probe.getUTCDay() !== wd) continue;
    const dist = Math.abs(noon / 1000 - nowS);
    if (dist < bestDist) {
      best = y;
      bestDist = dist;
    }
  }
  return best === null ? null : { y: best, m, d };
}

/** 19:00 Eastern (EST or EDT as in force) on a calendar date. */
function evening(y: number, m: number, d: number): number {
  for (const off of [-5, -4]) {
    const t = Date.UTC(y, m, d, DEFAULT_HOUR - off) / 1000;
    if (etHour(t) === DEFAULT_HOUR && etDateKey(t) === `${y}-${pad(m + 1)}-${pad(d)}`) return t;
  }
  return Date.UTC(y, m, d, DEFAULT_HOUR + 5) / 1000;
}

/** "7:05 pm EST" on a date -> epoch seconds; null if the string does not parse. */
function timeOf(raw: string, y: number, m: number, d: number): number | null {
  const mt = /(\d{1,2}):(\d{2})\s*([ap])m\s+([A-Za-z]{3})/i.exec(raw);
  if (!mt) return null;
  const off = TZ_OFFSET[mt[4].toUpperCase()];
  let h = Number(mt[1]);
  const min = Number(mt[2]);
  if (off === undefined || h < 1 || h > 12 || min > 59) return null;
  h = (h % 12) + (mt[3].toLowerCase() === "p" ? 12 : 0);
  return Date.UTC(y, m, d, h - off, min) / 1000;
}

export function parseSchedule(json: Json, nowS: number): HtRow[] {
  const data = json?.[0]?.sections?.[0]?.data;
  if (!Array.isArray(data)) throw new Error("HockeyTech schedule: unexpected shape");
  const out: HtRow[] = [];
  for (const item of data) {
    const row = item?.row;
    const prop = item?.prop;
    const gameId = str(row?.game_id);
    const dt = dateOf(str(row?.date_with_day), nowS);
    if (!gameId || !dt) continue;
    const homeId = str(prop?.home_team_city?.teamLink);
    const visId = str(prop?.visiting_team_city?.teamLink);
    const home = homeId === US_ID;
    const hg = row?.home_goal_count;
    const vg = row?.visiting_goal_count;
    const status = str(row?.game_status);
    const isFinal = /^final/i.test(status);
    const fin = !isFinal ? "" : /\bSO\b/i.test(status) ? "SO" : /\bOT\b/i.test(status) ? "OT" : "";
    const usGoals = goals(home ? hg : vg);
    const oppGoals = goals(home ? vg : hg);
    const guessStartS = isFinal ? evening(dt.y, dt.m, dt.d) : (timeOf(status, dt.y, dt.m, dt.d) ?? evening(dt.y, dt.m, dt.d));
    out.push({
      gameId,
      dateKey: `${dt.y}-${pad(dt.m + 1)}-${pad(dt.d)}`,
      guessStartS,
      home,
      oppCode: AHL_IDS[home ? visId : homeId] ?? "",
      final: isFinal,
      fin,
      usGoals,
      oppGoals,
    });
  }
  if (!out.length) throw new Error("HockeyTech schedule: no rows");
  return out;
}

export function pickHtGames(rows: HtRow[], nowS: number): { current: HtRow | null; next: HtRow | null } {
  const today = etDateKey(nowS);
  const yesterday = etHour(nowS) < POST_UNTIL_HOUR ? etDateKey(nowS - 86400) : null;
  const todays = rows.filter((r) => r.dateKey === today);
  let current: HtRow | null = null;
  if (yesterday) {
    const ys = rows.filter((r) => r.dateKey === yesterday && r.final);
    current = ys[ys.length - 1] ?? null; // post window wins over today's upcoming game
  }
  current ??= todays.find((r) => !r.final) ?? todays[todays.length - 1] ?? null;
  const from = current ? rows.indexOf(current) + 1 : 0;
  const next = rows.slice(from).find((r) => !r.final && r.dateKey >= today && r !== current) ?? null;
  return { current, next };
}
