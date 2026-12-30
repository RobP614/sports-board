/** Amerks block from HockeyTech (AHL) — parsers are pure; I/O lives below. */
import { emptyHockey, type GameIds, type HockeyBlock, type PerSum } from "./board";
import { UPSTREAM_HEADERS } from "./http";
import { etDateKey, etDay, etHour, etTime } from "./et";
import { HOCKEY_END_FALLBACK_S, clampEnd, postPoll, winEventId } from "./final";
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

/**
 * Shots on goal from GC.Clock.shots_on_goal ({home:{"1":n,...}, visiting:{...}}): each side summed over its periods.
 * null unless both sides have at least one period and every value is a number (never a 0-0 made from missing data).
 */
export function sogFromClock(clock: Json | null, home: boolean): HockeyBlock["sog"] {
  const sum = (side: unknown): number | null => {
    if (!side || typeof side !== "object") return null;
    const vals = Object.values(side as Record<string, unknown>);
    if (!vals.length) return null;
    let total = 0;
    for (const v of vals) {
      const n = typeof v === "number" ? v : typeof v === "string" && /^\d+$/.test(v.trim()) ? Number(v) : NaN;
      if (!Number.isFinite(n) || n < 0) return null;
      total += Math.trunc(n);
    }
    return total;
  };
  const h = sum(clock?.shots_on_goal?.home);
  const v = sum(clock?.shots_on_goal?.visiting);
  if (h === null || v === null) return null;
  return home ? { us: h, opp: v } : { us: v, opp: h };
}

/**
 * The intermission period summary from the gc-clock: the period that just ended is `clock.period`. Goals from
 * GC.Clock.scoring and shots from GC.Clock.shots_on_goal ({home:{"1":n,...}, visiting:{...}}), both by that period's key.
 * Each piece is null unless both sides have a numeric value for the key; null overall when neither is known.
 */
export function perSumFromClock(clock: Json | null, per: string, home: boolean): PerSum | null {
  if (per !== "1ST" && per !== "2ND" && per !== "3RD" && per !== "OT") return null;
  const key = str(clock?.period).trim();
  if (!/^\d+$/.test(key)) return null;
  const val = (x: unknown): number | null => {
    const n = typeof x === "number" ? x : typeof x === "string" && /^\d+$/.test(x.trim()) ? Number(x) : NaN;
    return Number.isFinite(n) && n >= 0 ? Math.trunc(n) : null;
  };
  const pair = (table: Json | null | undefined): { us: number; opp: number } | null => {
    const h = val(table?.home?.[key]);
    const v = val(table?.visiting?.[key]);
    if (h === null || v === null) return null;
    return home ? { us: h, opp: v } : { us: v, opp: h };
  };
  const g = pair(clock?.scoring);
  const sog = pair(clock?.shots_on_goal);
  return g || sog ? { per, goals: g, sog } : null;
}

/**
 * Running power-play counts from GC.Clock.power_play ({total:{home,visiting}, goals:{home,visiting}}, strings), ours
 * first. null unless all four are non-negative integers ("" or a missing value gives null, never a made-up 0).
 */
export function ppcFromClock(clock: Json | null, home: boolean): HockeyBlock["ppc"] {
  const pp = clock?.power_play;
  const val = (x: unknown): number | null => {
    if (typeof x === "number") return Number.isInteger(x) && x >= 0 ? x : null;
    return typeof x === "string" && /^\d+$/.test(x.trim()) ? Number(x.trim()) : null;
  };
  const th = val(pp?.total?.home);
  const tv = val(pp?.total?.visiting);
  const gh = val(pp?.goals?.home);
  const gv = val(pp?.goals?.visiting);
  if (th === null || tv === null || gh === null || gv === null) return null;
  return home ? { us: th, opp: tv, usGoals: gh, oppGoals: gv } : { us: tv, opp: th, usGoals: gv, oppGoals: gh };
}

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

/** An explicit hasShootout, or at least one shootout attempt listed (empty attempt arrays do not count). */
function hasShootout(summary: Json | null): boolean {
  const d = summary?.shootoutDetails;
  const some = (xs: unknown): boolean => Array.isArray(xs) && xs.length > 0;
  return summary?.hasShootout === true || (!!d && typeof d === "object" && (some(d.homeTeamShots) || some(d.visitingTeamShots)));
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

/** Our goals (with an id) in the summary's periods[].goals[], each with its period entry. */
function ourGoals(summary: Json | null): { g: Json; per: Json }[] {
  const periods: Json[] = Array.isArray(summary?.periods) ? summary.periods : [];
  const out: { g: Json; per: Json }[] = [];
  for (const per of periods) {
    for (const g of Array.isArray(per?.goals) ? per.goals : []) {
      const ours = g?.team?.id === US_NUM || str(g?.team?.id) === US_ID || str(g?.team?.abbreviation) === "ROC";
      if (ours && str(g?.game_goal_id)) out.push({ g, per });
    }
  }
  return out;
}

/** Our latest goal by (period, elapsed time) in the summary's periods[].goals[] (shootout attempts are not listed there). */
function latestGoal(gameId: string, summary: Json | null): HockeyBlock["event"] {
  let best: { p: number; t: number; g: Json } | null = null;
  for (const { g, per } of ourGoals(summary)) {
    const p = goals(g?.period?.id ?? per?.info?.id);
    const t = elapsedS(g?.time);
    if (!best || p > best.p || (p === best.p && t >= best.t)) best = { p, t, g };
  }
  if (!best) return null;
  return { id: `${gameId}-${str(best.g.game_goal_id)}`, type: "GOAL", who: b8Name(str(best.g?.scoredBy?.lastName)) };
}

function finOf(c: Json | null, row: HtRow): HockeyBlock["fin"] {
  const p = str(c?.progress);
  if (/^\s*final/i.test(p)) return /\bSO\b/i.test(p) ? "SO" : /\bOT\b/i.test(p) ? "OT" : "";
  return row.fin;
}

/** A statview end time is believed only this long after the start at most (a longer "game" is a parse slip). */
const MAX_GAME_S = 6 * 3600;

/**
 * When a final ended, from the statview summary (fetched for away games only): `details.endTime` "9:40 pm EST" on the
 * local date of `details.GameDateISO8601` (the next day when it reads earlier than that scheduled start), else
 * `details.startTime` plus `details.duration` "2:32". Only for a summary that says final (one fetched mid-game has no end
 * yet), and only up to MAX_GAME_S after the scheduled start. NaN if none.
 */
export function htEndS(summary: Json | null): number {
  const d = summary?.details;
  if (!d || typeof d !== "object" || !(str(d.final) === "1" || /^final/i.test(str(d.status)))) return NaN;
  const iso = str(d.GameDateISO8601);
  const mt = /^(\d{4})-(\d{2})-(\d{2})T/.exec(iso);
  const sched = isoS(iso);
  if (!mt || !Number.isFinite(sched)) return NaN;
  const [y, m, day] = [Number(mt[1]), Number(mt[2]) - 1, Number(mt[3])];
  const sane = (t: number): boolean => t > sched && t - sched <= MAX_GAME_S;
  const at = (raw: unknown): number | null => {
    const t = timeOf(str(raw), y, m, day);
    return t === null ? null : t <= sched - 3600 ? t + 86400 : t; // past midnight (an hour of slack for an early puck drop)
  };
  const end = at(d.endTime);
  if (end !== null && sane(end)) return end;
  const dur = /^(\d{1,2}):(\d{2})$/.exec(str(d.duration).trim());
  const begin = at(d.startTime);
  if (dur && begin !== null) {
    const t = begin + Number(dur[1]) * 3600 + Number(dur[2]) * 60;
    if (sane(t)) return t;
  }
  return NaN;
}

/** SPEC §7.3 for the Amerks. */
export function rocPoll(state: HockeyBlock["state"], home: boolean, startS: number, nowS: number): number {
  if (state === "in") return home ? (Number.isFinite(startS) && nowS >= startS + HOME_LATE_S ? 120 : 300) : 20;
  if (state === "pre" && Number.isFinite(startS) && startS - nowS <= PRE_SOON_S) return 60;
  if (state === "none") return 21600;
  return 900;
}

/** `ids`, if given, is filled with the described and next game's ids and the start (for /v2; the block is unchanged). */
export function mapRoc(inp: RocInputs, nowS: number, ids?: GameIds): HockeyBlock {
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
  if (ids) Object.assign(ids, { gid: `ht:${game.gameId}`, start, nextGid: nextRow ? `ht:${nextRow.gameId}` : "" });
  if (nextRow) {
    const nc = clockFor(inp.nextClock, nextRow.gameId) ?? (nextRow === game ? clock : null);
    const iso = isoS(nc?.game_date_iso_8601);
    const st = Number.isFinite(iso) ? iso : nextRow.guessStartS;
    block.next = { start: st, day: etDay(st), time: etTime(st), home: nextRow.home, abbr: nextRow.oppCode, bg: oppBg("ahl", nextRow.oppCode) };
  }

  block.state = state;
  block.home = game.home;
  block.detail = !game.home;
  const upCode = str((game.home ? clock?.visiting_team : clock?.home_team)?.team_code);
  const oppCode = game.oppCode || (/^[A-Z]{2,4}$/.test(upCode) ? upCode : ""); // an unknown opponent: a plain code or nothing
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
    if (block.brk) block.perSum = perSumFromClock(clock, block.per, false);
    block.sog = sogFromClock(clock, false); // pp stays null: no live Amerks power play in the feed
    block.ppc = ppcFromClock(clock, false); // running PP counts; the board infers a power play from their changes
    block.event = latestGoal(game.gameId, summary);
    return block;
  }

  // post. endTs (SPEC §7.1): the statview end time (away finals), else the clock's exact start + 2 h 40 min; none when
  // the start is only the schedule's 19:00 placeholder (no clock). Home games: hold only, no WIN event (§8.6).
  block.fin = finOf(clock, game);
  const ended = htEndS(summary);
  const endS = clampEnd(Number.isFinite(ended) ? ended : clockStart + HOCKEY_END_FALLBACK_S, nowS);
  if (endS !== undefined) block.endTs = endS;
  if (game.home) return block;
  block.so = block.fin === "SO" ? shootoutOf(summary, false) : null;
  block.sog = sogFromClock(clock, false); // final shots for the post-game hold's GAME table (Rob 2026-12-06)
  if (block.us.score > block.opp.score) {
    const id = winEventId(game.gameId, endS, nowS);
    if (id) block.event = { id, type: "WIN", who: "" };
  }
  block.poll = postPoll(block.event, endS, block.poll);
  return block;
}

/* ---------- I/O ---------- */

const HT_BASE = "https://lscluster.hockeytech.com/feed/index.php";
const HT_COMMON = "client_code=ahl&site_id=3&league_id=4&lang=en";
/** The only four HockeyTech calls (plan R1; SPEC §4: one team, low poll rate). Game ids come from the schedule. */
const HT_QUERY = {
  schedule: "feed=statviewfeed&view=schedule&team=323&season=94&month=-1&location=homeaway&conference_id=-1&division_id=-1",
  standings: "feed=modulekit&view=statviewtype&type=standings&stat=conference&season_id=94&fmt=json",
  clock: (id: string) => `feed=gc&tab=clock&game_id=${encodeURIComponent(id)}&fmt=json`,
  summary: (id: string) => `feed=statviewfeed&view=gameSummary&game_id=${encodeURIComponent(id)}`,
};
const HT_HEADERS = { "User-Agent": UPSTREAM_HEADERS["User-Agent"] };
const HT_TIMEOUT_MS = 1500;
/** Whole fetchRoc build, from its start, by default: inside the caller's 3 s block deadline. */
export const HT_BUDGET_MS = 2500;
/** The best-effort summary is not started with less than this left (the event waits for the next build). */
const SUMMARY_MIN_MS = 500;
/** A failed best-effort call is not retried for this long (SPEC §7.3 budget: a broken endpoint is not hit every 20 s). */
const FAIL_BACKOFF_S = 600;
/** A failed required call (schedule, described game's clock) is not retried for this long... */
const REQUIRED_BACKOFF_S = 600;
/** An away game's required clock (pre within 3 h, or live): a blip backs off 20 s, doubling per consecutive failure, capped. */
const AWAY_CLOCK_BACKOFF = { firstS: 20, maxS: 300 };
/** ...and a failing or backed-off away clock answers its cached body up to this old, so one blip does not switch source. */
const AWAY_CLOCK_REUSE_S = 60;
/** ...or this long when it looks like an invalid or rotated key ("Invalid key." is HTTP 200 and not JSON; or 401/403). */
const KEY_BACKOFF_S = 1800;
/** A failed summary is retried soon: it carries the goal event. */
const SUMMARY_BACKOFF_S = 60;
/** A live summary that lists more or fewer goals of ours than the clock counts is refetched after this long. */
const SUMMARY_LAG_TTL_S = 60;
/**
 * One that agrees, after this long: a goal may have been taken back and another one scored while other isolates were asked,
 * and the count alone does not show it. About 30 calls a game, next to about 500 for the clock.
 */
const SUMMARY_LIVE_TTL_S = 300;
const HOUR_S = 3600;
const LONG_TTL_S = 6 * HOUR_S; // schedule, standings, summaries of finals, finished / far-off clocks
/** While a game of today (or of last night, before 06:00) is this far past its start and not final, the final is due. */
const FINAL_DUE_S = 9000;
const SCHEDULE_FINAL_DUE_TTL_S = 900;
/** A failing schedule answers the last cached one up to this old. */
const SCHEDULE_REUSE_S = 24 * HOUR_S;
/** R-P1: the next game's clock is fetched only when it starts within this long. */
const NEXT_CLOCK_LEAD_S = 24 * HOUR_S;
const CLOCK_TTL_S = { liveAway: 20, liveHome: 300, preSoon: 60 };

/**
 * Upstream memory cache, per isolate. Map keys are key-free ids ("schedule", "clock:1029477", "summary:1029424:4"); the
 * API key never enters a key, a value or a message. Only validated bodies are stored. Entries keep their fetch time, and
 * freshness is judged at lookup against the cached body (a pre-game clock's 6 h drops to 60 s once the start is near).
 * There is no in-flight sharing: a fetch that never settled would hold every later build hostage (two boards, so
 * concurrent builds are rare and a duplicate call is cheap).
 */
const htCache = new Map<string, { json: Json; atMs: number }>();
/** id -> when a call last failed and for how long it is not retried. */
const htFailed = new Map<string, { atS: number; forS: number }>();
/** id -> consecutive failures of a required call (cleared on its success); drives the doubling away-clock backoff. */
const htStreak = new Map<string, number>();

/** Test hook. */
export function _resetHtCache(): void {
  htCache.clear();
  htFailed.clear();
  htStreak.clear();
}

/** Ran out of the build's time budget: not the endpoint's fault, so the call is not backed off. */
class HtBudgetError extends Error {}

/**
 * One HockeyTech call, timed out at min(1500 ms, what is left of the build budget). Errors name the call only (e.g.
 * "ht clock 1029477: http 403"): never the URL (it carries the key) and never the body (gc/modulekit bodies echo the key
 * in Parameters.key). No `cause` is attached for the same reason. Each real request logs "ht call <name>" (key-free) so
 * the deploy check can count calls.
 */
async function htGet(name: string, query: string, key: string, deadlineMs: number): Promise<Json> {
  const timeoutMs = Math.min(HT_TIMEOUT_MS, deadlineMs - Date.now());
  const timeoutErr = () => (timeoutMs < HT_TIMEOUT_MS ? new HtBudgetError(`ht ${name}: timeout`) : new Error(`ht ${name}: timeout`));
  if (timeoutMs <= 0) throw timeoutErr();
  const ctrl = new AbortController();
  const timer = setTimeout(() => ctrl.abort(), timeoutMs);
  // Rejects on abort, so a fetch or body read that ignores the signal still ends at the timeout.
  const aborted = new Promise<never>((_, reject) => ctrl.signal.addEventListener("abort", () => reject(new Error("aborted")), { once: true }));
  aborted.catch(() => undefined); // an abort after the race settled (e.g. during body cancel) is not an unhandled rejection
  let text: string;
  try {
    let res: Response;
    try {
      console.log("ht call", name);
      res = await Promise.race([fetch(`${HT_BASE}?${query}&${HT_COMMON}&key=${encodeURIComponent(key)}`, { signal: ctrl.signal, headers: HT_HEADERS }), aborted]);
    } catch {
      throw ctrl.signal.aborted ? timeoutErr() : new Error(`ht ${name}: fetch failed`);
    }
    if (!res.ok) {
      await res.body?.cancel().catch(() => undefined);
      throw new Error(`ht ${name}: http ${res.status}`);
    }
    try {
      text = await Promise.race([res.text(), aborted]);
    } catch {
      throw ctrl.signal.aborted ? timeoutErr() : new Error(`ht ${name}: read failed`);
    }
  } finally {
    clearTimeout(timer);
  }
  // statviewfeed answers JSONP "( ... )"; an invalid key answers HTTP 200 "Invalid key." (not JSON -> rejected here).
  let body = text.trim();
  if (body.startsWith("(")) body = body.slice(1).replace(/\)\s*;?\s*$/, "");
  try {
    return JSON.parse(body);
  } catch {
    throw new Error(`ht ${name}: not JSON`);
  }
}

/** Cached body for `id` while `ttlS(body)` says it is fresh, else undefined. */
function htFresh(id: string, nowS: number, ttlS: (json: Json) => number): Json | undefined {
  const nowMs = nowS * 1000;
  const hit = htCache.get(id);
  return hit && nowMs >= hit.atMs && nowMs < hit.atMs + ttlS(hit.json) * 1000 ? hit.json : undefined;
}

/** True while `id` is backed off after a failure. */
function htBackingOff(id: string, nowS: number): boolean {
  const f = htFailed.get(id);
  return f !== undefined && nowS >= f.atS && nowS - f.atS < f.forS;
}

/** Fetch, validate (load throws to reject) and store; a success clears the id's backoff and prunes old entries. */
async function htLoad(id: string, nowS: number, load: () => Promise<Json>): Promise<Json> {
  const json = await load();
  const nowMs = nowS * 1000;
  for (const [k, e] of htCache) if (nowMs - e.atMs >= (k === "schedule" ? SCHEDULE_REUSE_S : LONG_TTL_S) * 1000) htCache.delete(k);
  for (const [k, f] of htFailed) if (nowS - f.atS >= f.forS) htFailed.delete(k);
  htCache.set(id, { json, atMs: nowMs });
  htFailed.delete(id);
  htStreak.delete(id);
  return json;
}

/**
 * Best-effort call: never throws. After a failure the call is skipped for `backoffS` (budget cut-offs excepted); while
 * skipped or failed it answers the last cached body, if any, else null.
 */
async function htBest(id: string, nowS: number, ttlS: (json: Json) => number, load: () => Promise<Json>, backoffS = FAIL_BACKOFF_S): Promise<Json | null> {
  const fresh = htFresh(id, nowS, ttlS);
  if (fresh !== undefined) return fresh;
  if (htBackingOff(id, nowS)) return htCache.get(id)?.json ?? null;
  try {
    return await htLoad(id, nowS, load);
  } catch (e) {
    if (!(e instanceof HtBudgetError)) htFailed.set(id, { atS: nowS, forS: backoffS });
    return htCache.get(id)?.json ?? null;
  }
}

const looksLikeBadKey = (e: unknown): boolean => e instanceof Error && /: (?:not JSON|http 40[13])$/.test(e.message);

/**
 * Required call: throws so the caller can fall back. After a failure (budget cut-offs excepted) no request is made for
 * 10 min, 30 min when the failure looks like a bad key; meanwhile it throws "ht <name>: backing off". With `soft` (an away
 * game's clock), other failures back off 20 s doubling to 300 s instead of 10 min. With `reuseS`, a failing or backed-off
 * call answers the last cached body up to that old instead of throwing.
 */
async function htRequired(
  id: string,
  name: string,
  nowS: number,
  ttlS: (json: Json) => number,
  load: () => Promise<Json>,
  reuseS = 0,
  soft = false,
): Promise<Json> {
  const fresh = htFresh(id, nowS, ttlS);
  if (fresh !== undefined) return fresh;
  const reuse = (): Json | undefined => {
    const hit = htCache.get(id);
    return hit && reuseS > 0 && nowS * 1000 >= hit.atMs && nowS * 1000 - hit.atMs < reuseS * 1000 ? hit.json : undefined;
  };
  if (htBackingOff(id, nowS)) {
    const old = reuse();
    if (old !== undefined) return old;
    throw new Error(`ht ${name}: backing off`);
  }
  try {
    return await htLoad(id, nowS, load);
  } catch (e) {
    if (!(e instanceof HtBudgetError)) {
      const n = (htStreak.get(id) ?? 0) + 1;
      htStreak.set(id, n);
      const forS = looksLikeBadKey(e)
        ? KEY_BACKOFF_S
        : soft
          ? Math.min(AWAY_CLOCK_BACKOFF.firstS * 2 ** (n - 1), AWAY_CLOCK_BACKOFF.maxS)
          : REQUIRED_BACKOFF_S;
      htFailed.set(id, { atS: nowS, forS });
    }
    const old = reuse();
    if (old !== undefined) return old;
    throw e;
  }
}

/** Schedule TTL: 15 min while a final is due (a game of today or last night, 2.5 h past its start, not final), else 6 h. */
function scheduleTtlS(json: Json, nowS: number, parse: (json: Json) => HtRow[]): number {
  let rows: HtRow[];
  try {
    rows = parse(json);
  } catch {
    return 0;
  }
  const today = etDateKey(nowS);
  const yesterday = etHour(nowS) < POST_UNTIL_HOUR ? etDateKey(nowS - 86400) : null;
  const due = rows.some((r) => !r.final && (r.dateKey === today || r.dateKey === yesterday) && nowS > r.guessStartS + FINAL_DUE_S);
  return due ? SCHEDULE_FINAL_DUE_TTL_S : LONG_TTL_S;
}

/** Clock TTL from the cached clock's own state, else from the schedule row (when the clock carries no state). */
function clockTtlS(json: Json, row: HtRow, nowS: number): number {
  const c = clockFor(json, row.gameId);
  const known = !!c && ["final", "status", "started"].some((k) => str(c[k]) !== "");
  const state = known ? stateOf(c, row) : row.final ? "post" : nowS >= row.guessStartS ? "in" : "pre";
  if (state === "post") return LONG_TTL_S;
  if (state === "in") return row.home ? CLOCK_TTL_S.liveHome : CLOCK_TTL_S.liveAway;
  const iso = isoS(c?.game_date_iso_8601);
  const start = Number.isFinite(iso) ? iso : row.guessStartS;
  if (start - nowS > PRE_SOON_S) return LONG_TTL_S;
  return row.home ? CLOCK_TTL_S.liveHome : CLOCK_TTL_S.preSoon; // a home game shows no live detail: its 5 min window
}

function getClock(row: HtRow, nowS: number, key: string, deadlineMs: number, required: boolean): Promise<Json | null> {
  const name = `clock ${row.gameId}`;
  const load = async () => {
    const j = await htGet(name, HT_QUERY.clock(row.gameId), key, deadlineMs);
    if (!clockFor(j, row.gameId)) throw new Error(`ht ${name}: unexpected shape`);
    return j;
  };
  const ttl = (j: Json) => clockTtlS(j, row, nowS);
  const id = `clock:${row.gameId}`;
  if (!required) return htBest(id, nowS, ttl, load);
  // Required = not final and within 3 h of the start, i.e. pre-soon or live: an away game gets the soft backoff and reuse.
  return row.home ? htRequired(id, name, nowS, ttl, load) : htRequired(id, name, nowS, ttl, load, AWAY_CLOCK_REUSE_S, true);
}

/** Our goal count fell (a goal was taken back): this game's summaries for a higher count list a goal that does not count. */
function dropSummariesAbove(gameId: string, ours: number): void {
  const prefix = `summary:${gameId}:`;
  for (const k of htCache.keys()) if (k.startsWith(prefix) && Number(k.slice(prefix.length)) > ours) htCache.delete(k);
}

/** The most recently fetched cached body whose id starts with `prefix`, else null. */
function newestCached(prefix: string): Json | null {
  let best: { json: Json; atMs: number } | null = null;
  for (const [k, e] of htCache) if (k.startsWith(prefix) && (!best || e.atMs >= best.atMs)) best = e;
  return best?.json ?? null;
}

/**
 * Amerks block from HockeyTech. Throws (no key, HTTP error, non-JSON such as "Invalid key.", timeout, bad shape, or
 * "backing off") so the caller can fall back. Required: the schedule, and the described game's clock from 3 h before its
 * start until the schedule says final. A failed required call is backed off (10 min; 30 min for a bad-key signature) and
 * a failing schedule answers the last cached one (up to 24 h old). Everything else is best-effort. The whole build is
 * bounded by `budgetMs` (default HT_BUDGET_MS; /board passes less so its amerks.com fallback still fits).
 */
export async function fetchRoc(nowS: number, key: string | undefined, budgetMs: number = HT_BUDGET_MS, ids?: GameIds): Promise<HockeyBlock> {
  if (!key) throw new Error("ht: no key");
  const deadlineMs = Date.now() + budgetMs;
  // parseSchedule once per body per build: the TTL check, the pre-cache validation and the mapping share it.
  const parsed: { json?: Json; rows?: HtRow[] } = {};
  const parse = (j: Json): HtRow[] => {
    if (parsed.rows && parsed.json === j) return parsed.rows;
    const rows = parseSchedule(j, nowS);
    parsed.json = j;
    parsed.rows = rows;
    return rows;
  };
  const scheduleTtl = (j: Json) => scheduleTtlS(j, nowS, parse);
  // Backing off with nothing to reuse: fail before any request (standings included).
  const cachedSchedule = htCache.get("schedule");
  if (htBackingOff("schedule", nowS) && htFresh("schedule", nowS, scheduleTtl) === undefined && !(cachedSchedule && nowS * 1000 - cachedSchedule.atMs < SCHEDULE_REUSE_S * 1000)) {
    throw new Error("ht schedule: backing off");
  }
  const [schedule, standings] = await Promise.all([
    htRequired(
      "schedule",
      "schedule",
      nowS,
      scheduleTtl,
      async () => {
        const j = await htGet("schedule", HT_QUERY.schedule, key, deadlineMs);
        parse(j); // validate before caching (throws on a bad shape)
        return j;
      },
      SCHEDULE_REUSE_S,
    ),
    htBest("standings", nowS, () => LONG_TTL_S, async () => {
      const j = await htGet("standings", HT_QUERY.standings, key, deadlineMs);
      if (!Array.isArray(j?.SiteKit?.Statviewtype)) throw new Error("ht standings: unexpected shape");
      return j;
    }),
  ]);
  const rows = parse(schedule).filter((r) => /^\d+$/.test(r.gameId));
  const { current, next } = pickHtGames(rows, nowS);
  const soon = (r: HtRow) => r.guessStartS - nowS <= NEXT_CLOCK_LEAD_S;
  // The described game: today's / last night's game, or the next game when it starts within 24 h (R-P1).
  const game = current ?? (next && soon(next) ? next : null);
  const following = current && next && next !== current && soon(next) ? next : null;
  const required = !!game && !game.final && nowS >= game.guessStartS - PRE_SOON_S;

  const [clock, nextClock] = await Promise.all([
    game ? getClock(game, nowS, key, deadlineMs, required) : null,
    following ? getClock(following, nowS, key, deadlineMs, false) : null,
  ]);

  // Away games only (home games carry no live detail): when we have scored, or for the final. Keyed by our goal count.
  let summary: Json | null = null;
  if (game && !game.home) {
    const c = clockFor(clock, game.gameId);
    const state = c ? stateOf(c, game) : game.final ? "post" : "pre";
    const ours = c ? goals(c.visiting_goal_count) : game.usGoals;
    if (state === "in") dropSummariesAbove(game.gameId, ours);
    if (ours > 0 || state === "post") {
      const name = `summary ${game.gameId}`;
      const ttl = (j: Json) => (state === "post" ? LONG_TTL_S : ourGoals(j).length === ours ? SUMMARY_LIVE_TTL_S : SUMMARY_LAG_TTL_S);
      summary = await htBest(
        `summary:${game.gameId}:${ours}`,
        nowS,
        ttl,
        async () => {
          if (deadlineMs - Date.now() < SUMMARY_MIN_MS) throw new HtBudgetError(`ht ${name}: no time left`);
          const j = await htGet(name, HT_QUERY.summary(game.gameId), key, deadlineMs);
          if (!j || typeof j !== "object" || Array.isArray(j) || (!j.details && !j.periods)) throw new Error(`ht ${name}: unexpected shape`);
          return j;
        },
        SUMMARY_BACKOFF_S,
      );
      // Skipped, failed or backing off: the newest summary of this game (a lower goal count) keeps the event we have.
      summary ??= newestCached(`summary:${game.gameId}:`);
    }
  }
  return mapRoc({ rows, clock, nextClock, summary, standings }, nowS, ids);
}
