/** Amerks block from HockeyTech (AHL) — parsers are pure; I/O lives below. */
import { emptyHockey, type HockeyBlock } from "./board";
import { etDateKey, etDay, etHour, etTime } from "./et";
import { b8Name } from "./names";
import { AHL_IDS, oppBg } from "./teams";
import type { Json } from "./types";

const US_ID = "323";
/** A finished game stays current until this hour (ET) the next morning (SPEC: post until 06:00). */
const POST_UNTIL_HOUR = 6;
const DEFAULT_HOUR = 19;
const PRE_SOON_S = 3 * 3600;
/** Amerks home game: poll faster from this long after the start, when the final is due (SPEC §7.3: 2 h 15 min). */
const HOME_LATE_S = 8100;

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

/* ---------- mapper ---------- */

export interface RocInputs {
  rows: HtRow[];
  clock: Json | null; // gc-clock of the described game
  nextClock: Json | null; // gc-clock of the next game, for its exact start
  summary: Json | null; // statview gameSummary of the described game
  standings: Json | null;
}

const US_NUM = Number(US_ID);

/** `.GC.Clock` of a gc-clock response when it is for `gameId` (Parameters.game_id, when present, must match). */
function clockFor(json: Json | null, gameId: string): Json | null {
  const c = json?.GC?.Clock;
  if (!c || typeof c !== "object") return null;
  const id = json?.GC?.Parameters?.game_id;
  if (id !== undefined && String(id) !== gameId) return null;
  return c;
}

function summaryFor(json: Json | null, gameId: string): Json | null {
  if (!json || typeof json !== "object") return null;
  const id = json?.details?.id;
  return id !== undefined && String(id) !== gameId ? null : json;
}

/** ISO start with offset -> epoch seconds; NaN if absent. */
function isoS(raw: unknown): number {
  const ms = Date.parse(str(raw));
  return Number.isFinite(ms) ? Math.floor(ms / 1000) : NaN;
}

function stateOf(c: Json | null, row: HtRow): HockeyBlock["state"] {
  if (!c) return row.final ? "post" : "pre";
  const final = str(c.final) === "1";
  if (final || str(c.status) === "4") return "post";
  if (str(c.status) === "2" || str(c.started) === "1") return "in";
  return "pre";
}

function recordOf(standings: Json | null): string {
  const list: Json[] = Array.isArray(standings?.SiteKit?.Statviewtype) ? standings.SiteKit.Statviewtype : [];
  const row = list.find((r) => str(r?.team_code) === "ROC" || str(r?.team_id) === US_ID);
  if (!row) return "";
  const parts = [row.wins, row.losses, row.ot_losses, row.shootout_losses].map(str);
  return parts.every((x) => /^\d+$/.test(x)) ? parts.join("-") : "";
}

const isShootoutText = (x: unknown): boolean => /shoot|^\s*SO\s*$/i.test(str(x));

function hasShootout(summary: Json | null): boolean {
  const d = summary?.shootoutDetails;
  return summary?.hasShootout === true || (!!d && typeof d === "object" && (Array.isArray(d.homeTeamShots) || Array.isArray(d.visitingTeamShots)));
}

function perOf(c: Json, summary: Json | null): string {
  if (isShootoutText(c.period_name) || isShootoutText(c.progress) || hasShootout(summary)) return "SO";
  return ({ "1": "1ST", "2": "2ND", "3": "3RD", "4": "OT", "5": "2OT", "6": "3OT" } as Record<string, string>)[str(c.period)] ?? "";
}

/** "hh:mm:ss" or "mm:ss" -> "m:ss"; "" if unparseable. */
function clockOf(raw: unknown): string {
  const mt = /^(?:\d+:)?(\d{1,2}):(\d{2})$/.exec(str(raw).trim());
  return mt ? `${Number(mt[1])}:${mt[2]}` : "";
}

/** Made shootout attempts per side, from the statview summary's shootout details (never the team SO totals). */
function shootoutOf(summary: Json | null, home: boolean): HockeyBlock["so"] {
  const d = summary?.shootoutDetails;
  if (!d || typeof d !== "object") return null;
  const made = (xs: unknown): number => (Array.isArray(xs) ? xs.filter((x) => x?.isGoal === true).length : 0);
  const h = made(d.homeTeamShots);
  const v = made(d.visitingTeamShots);
  return home ? { us: h, opp: v } : { us: v, opp: h };
}

const elapsedS = (t: unknown): number => {
  const mt = /^(\d+):(\d{2})$/.exec(str(t).trim());
  return mt ? Number(mt[1]) * 60 + Number(mt[2]) : -1;
};

/** Our latest goal by (period, elapsed time) in the summary's periods[].goals[] (shootout attempts are not listed there). */
function latestGoal(gameId: string, summary: Json | null): HockeyBlock["event"] {
  const periods: Json[] = Array.isArray(summary?.periods) ? summary.periods : [];
  let best: { p: number; t: number; g: Json } | null = null;
  for (const per of periods) {
    for (const g of Array.isArray(per?.goals) ? per.goals : []) {
      const ours = g?.team?.id === US_NUM || str(g?.team?.id) === US_ID || str(g?.team?.abbreviation) === "ROC";
      if (!ours || !str(g?.game_goal_id)) continue;
      const p = goals(g?.period?.id ?? per?.info?.id);
      const t = elapsedS(g?.time);
      if (!best || p > best.p || (p === best.p && t >= best.t)) best = { p, t, g };
    }
  }
  if (!best) return null;
  return { id: `${gameId}-${str(best.g.game_goal_id)}`, type: "GOAL", who: b8Name(str(best.g?.scoredBy?.lastName)) };
}

function finOf(c: Json | null, row: HtRow): HockeyBlock["fin"] {
  const p = str(c?.progress);
  if (/^\s*final/i.test(p)) return /\bSO\b/i.test(p) ? "SO" : /\bOT\b/i.test(p) ? "OT" : "";
  return row.fin;
}

/** SPEC §7.3 for the Amerks. */
export function rocPoll(state: HockeyBlock["state"], home: boolean, startS: number, nowS: number): number {
  if (state === "in") return home ? (Number.isFinite(startS) && nowS >= startS + HOME_LATE_S ? 120 : 300) : 20;
  if (state === "pre" && Number.isFinite(startS) && startS - nowS <= PRE_SOON_S) return 60;
  if (state === "none") return 21600;
  return 900;
}

export function mapRoc(inp: RocInputs, nowS: number): HockeyBlock {
  const block = emptyHockey("ht");
  block.us.rec = recordOf(inp.standings);
  const { current, next } = pickHtGames(inp.rows, nowS);
  const game = current ?? next;
  if (!game) return block; // none

  const clock = clockFor(inp.clock, game.gameId);
  const state = stateOf(clock, game);
  const clockStart = isoS(clock?.game_date_iso_8601);
  const start = Number.isFinite(clockStart) ? clockStart : game.guessStartS;

  // next card: a game not yet started is itself the next game (SPEC §7.1, §8.1 TODAY); otherwise the following one.
  const nextRow = state === "pre" ? game : next;
  if (nextRow) {
    const nc = clockFor(inp.nextClock, nextRow.gameId) ?? (nextRow === game ? clock : null);
    const iso = isoS(nc?.game_date_iso_8601);
    const st = Number.isFinite(iso) ? iso : nextRow.guessStartS;
    block.next = { start: st, day: etDay(st), time: etTime(st), home: nextRow.home, abbr: nextRow.oppCode, bg: oppBg("ahl", nextRow.oppCode) };
  }

  block.state = state;
  block.home = game.home;
  block.detail = !game.home;
  const oppCode = game.oppCode || str((game.home ? clock?.visiting_team : clock?.home_team)?.team_code);
  block.opp = { abbr: oppCode, score: 0, bg: oppBg("ahl", oppCode) };
  block.poll = rocPoll(state, game.home, start, nowS);
  if (state === "pre") return block;

  if (clock) {
    const hg = goals(clock.home_goal_count);
    const vg = goals(clock.visiting_goal_count);
    block.us.score = game.home ? hg : vg;
    block.opp.score = game.home ? vg : hg;
  } else {
    block.us.score = game.usGoals;
    block.opp.score = game.oppGoals;
  }

  const summary = game.home ? null : summaryFor(inp.summary, game.gameId); // home games carry no live detail
  if (state === "in") {
    if (game.home || !clock) return block;
    block.per = perOf(clock, summary);
    const pn = goals(clock.period);
    const zero = /^[0:]+$/.test(str(clock.game_clock).trim());
    block.brk = block.per !== "SO" && pn >= 1 && pn <= 3 && zero; // R3: no intermission field; a stopped regulation clock
    block.clock = block.brk || block.per === "SO" ? "" : clockOf(clock.game_clock);
    block.so = block.per === "SO" ? shootoutOf(summary, false) : null;
    block.event = latestGoal(game.gameId, summary);
    return block;
  }

  // post
  block.fin = finOf(clock, game);
  if (game.home) return block;
  block.so = block.fin === "SO" ? shootoutOf(summary, false) : null;
  if (block.us.score > block.opp.score) block.event = { id: `${game.gameId}-final`, type: "WIN", who: "" };
  return block;
}
