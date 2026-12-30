/**
 * A team's hockey block from the NHL public API (api-web.nhle.com) — SPEC §7. mapNhl is pure; fetchNhl does the I/O.
 * mapSabres / fetchSabres are the Buffalo, /board forms.
 */
import { UPSTREAM_HEADERS } from "./http";
import { emptyHockey, type HockeyBlock, type PerSum } from "./board";
import { etDateKey, etDay, etTime } from "./et";
import { HOCKEY_END_FALLBACK_S, clampEnd, keepUntil6Et, postPoll, winEventId, type KeepFinal } from "./final";
import { b8Name } from "./names";
import { oppBg } from "./teams";
import type { Json } from "./types";

/** The codes a team goes by upstream (catalog entry): the NHL API's and ESPN's. */
export interface NhlTeam {
  nhl: string;
  espn: string;
}
export const SABRES: NhlTeam = { nhl: "BUF", espn: "BUF" };

/** A block with the upstream ids of the game it describes and of its `next`; "" / 0 when none or unknown. */
export interface HockeyGame {
  block: HockeyBlock;
  gid: string;
  start: number;
  nextGid: string;
}

/**
 * Upstream reads of ONE request, by URL, so that two teams in one game fetch one landing and all teams share one
 * standings and one scoreboard. Never keep one across requests: a Worker request may not await another's fetch.
 */
export type RequestCache = Map<string, Promise<Json>>;

export function shared(req: RequestCache | undefined, url: string, load: () => Promise<Json>): Promise<Json> {
  if (!req) return load();
  let p = req.get(url);
  if (!p) req.set(url, (p = load()));
  return p;
}

const scheduleOf = (code: string): string => `https://api-web.nhle.com/v1/club-schedule-season/${code}/now`;

export const NHL = {
  scheduleOf,
  schedule: scheduleOf(SABRES.nhl),
  landing: (id: number) => `https://api-web.nhle.com/v1/gamecenter/${id}/landing`,
  standings: "https://api-web.nhle.com/v1/standings/now",
};

const CURRENT_STATES = new Set(["PRE", "LIVE", "CRIT"]);
// OVER: the minutes between the horn and FINAL (2026-12-22: missed, so the board showed the next game, not the win).
const DONE_STATES = new Set(["OVER", "FINAL", "OFF"]);
const NEXT_STATES = new Set(["FUT", "PRE"]);
const PRE_SOON_S = 3 * 3600;
/** A not-started-state game stays current this long past its scheduled start (its state may lag, or puck drop is late). */
const STARTED_WINDOW_S = 6 * 3600;

const str = (x: unknown): string => (typeof x === "string" ? x : "");
const int = (x: unknown): number => (typeof x === "number" && Number.isFinite(x) ? Math.trunc(x) : 0);
const abbrOf = (team: Json): string => str(team?.abbrev) || str(team?.abbrev?.default);

/** startTimeUTC as epoch seconds; NaN if missing or unparseable. */
function startS(g: Json): number {
  const ms = Date.parse(str(g?.startTimeUTC));
  return Number.isFinite(ms) ? Math.floor(ms / 1000) : NaN;
}

function gamesOf(schedule: Json): Json[] {
  return Array.isArray(schedule?.games) ? schedule.games.filter((g: Json) => g && typeof g === "object") : [];
}

/** FUT/PRE (and not postponed) although its scheduled start has passed, within STARTED_WINDOW_S. */
function startedButNotLive(g: Json, nowS: number): boolean {
  const st = startS(g);
  return NEXT_STATES.has(str(g?.gameState)) && str(g?.gameScheduleState) === "OK" && st <= nowS && nowS - st <= STARTED_WINDOW_S;
}

export function pickGames(schedule: Json, nowS: number): { current: Json | null; next: Json | null } {
  return pickKept(schedule, nowS, keepUntil6Et);
}

/** pickGames with the caller's rule for how long a final stays current. */
function pickKept(schedule: Json, nowS: number, keep: KeepFinal): { current: Json | null; next: Json | null } {
  const games = gamesOf(schedule);

  // Live first, then a started game whose state still says not started (never skip it for the following game).
  let current: Json | null =
    games.find((g) => CURRENT_STATES.has(str(g.gameState))) ?? games.find((g) => startedButNotLive(g, nowS)) ?? null;
  if (!current) {
    let best: Json | null = null;
    for (const g of games) {
      const st = startS(g);
      if (!DONE_STATES.has(str(g.gameState)) || !Number.isFinite(st)) continue;
      if (!keep(st, nowS)) continue;
      if (!best || st > startS(best)) best = g;
    }
    current = best;
  }

  // `next` feeds the game-day card (SPEC §7.1). A current game that has not started (FUT/PRE, even past its scheduled
  // start: a delayed puck drop) is itself `next`. Otherwise the first not-postponed game that starts after now.
  if (current && NEXT_STATES.has(str(current.gameState))) return { current, next: current };
  let next: Json | null = null;
  for (const g of games) {
    const st = startS(g);
    if (!NEXT_STATES.has(str(g.gameState)) || str(g.gameScheduleState) !== "OK" || !(st > nowS)) continue;
    if (current && g.id === current.id) continue;
    if (!next || st < startS(next)) next = g;
  }
  return { current, next };
}

function stateOf(gameState: string): HockeyBlock["state"] {
  if (gameState === "LIVE" || gameState === "CRIT") return "in";
  if (DONE_STATES.has(gameState)) return "post";
  return "pre"; // FUT, PRE, or an unknown state on a scheduled game
}

/** 1ST 2ND 3RD, OT 2OT 3OT…, SO; "" if unknown. */
function perOf(pd: Json): string {
  const n = int(pd?.number);
  const type = str(pd?.periodType);
  if (type === "SO") return "SO";
  const reg = int(pd?.maxRegulationPeriods) || 3;
  if (type === "OT" || n > reg) {
    const k = n - reg;
    return k <= 1 ? "OT" : `${k}OT`;
  }
  return ["", "1ST", "2ND", "3RD"][n] ?? "";
}

function finOf(type: string): HockeyBlock["fin"] {
  return type === "OT" || type === "SO" ? type : "";
}

/** "08:42" -> "8:42"; "00:45" -> "0:45". */
const clockOf = (raw: unknown): string => str(raw).replace(/^0(?=\d)/, "");

/**
 * Power play from the landing's `situation`. situationCode digits are [awayGoalie, awaySkaters, homeSkaters, homeGoalie]:
 * a power play needs both goalies in and unequal skater counts (so 4-on-4 and a pulled goalie are null); the side with
 * more skaters has it. `home` is whether we are the home team.
 */
export function ppFromSituation(situation: Json, home: boolean): HockeyBlock["pp"] {
  const m = /^(\d)(\d)(\d)(\d)$/.exec(str(situation?.situationCode));
  if (!m) return null;
  const [awayGoalie, awaySkaters, homeSkaters, homeGoalie] = m.slice(1).map(Number);
  if (awayGoalie !== 1 || homeGoalie !== 1 || awaySkaters === homeSkaters) return null;
  const homeAhead = homeSkaters > awaySkaters;
  return { side: homeAhead === home ? "us" : "opp", clock: clockOf(situation?.timeRemaining) };
}

/** Shots on goal of both sides from the landing's team blocks; null unless both are numbers. */
function sogOf(usSide: Json, oppSide: Json): HockeyBlock["sog"] {
  const ok = (x: unknown): x is number => typeof x === "number" && Number.isFinite(x) && x >= 0;
  return ok(usSide?.sog) && ok(oppSide?.sog) ? { us: Math.trunc(usSide.sog), opp: Math.trunc(oppSide.sog) } : null;
}

/**
 * The intermission period summary: the period that just ended is periodDescriptor (NHL keeps the ended period's number
 * through the break; confirmed on the real 2026-12-06 capture, fixtures/nhl/live). Goals are counted by team from that period's summary.scoring entry;
 * the landing has no per-period shots (only the game totals), so sog is null rather than a new upstream call.
 */
function perSumOf(live: Json, per: string, usAbbr: string): PerSum | null {
  if (per !== "1ST" && per !== "2ND" && per !== "3RD" && per !== "OT") return null;
  const n = int(live?.periodDescriptor?.number);
  const periods: Json[] = Array.isArray(live?.summary?.scoring) ? live.summary.scoring : [];
  const entry = periods.find((p) => int(p?.periodDescriptor?.number) === n && str(p?.periodDescriptor?.periodType) !== "SO");
  if (!entry || !Array.isArray(entry.goals)) return null;
  let us = 0;
  let opp = 0;
  for (const g of entry.goals) {
    if (str(g?.teamAbbrev?.default) === usAbbr) us++;
    else opp++;
  }
  return { per, goals: { us, opp }, sog: null };
}

function recordOf(standings: Json | null, usAbbr: string): string {
  const rows: Json[] = Array.isArray(standings?.standings) ? standings.standings : [];
  const row = rows.find((r) => str(r?.teamAbbrev?.default) === usAbbr);
  if (!row) return "";
  const wlo = [row.wins, row.losses, row.otLosses];
  if (!wlo.every((x) => typeof x === "number" && Number.isInteger(x) && x >= 0)) return "";
  return wlo.join("-");
}

/** Latest goal of ours outside the shootout: period order, then list order (eventIds are not monotonic; the list is chronological). */
function latestGoal(gameId: number, landing: Json, usAbbr: string): HockeyBlock["event"] {
  const periods: Json[] = Array.isArray(landing?.summary?.scoring) ? landing.summary.scoring : [];
  const ordered = periods
    .map((p, i) => ({ p, i }))
    .sort((a, b) => int(a.p?.periodDescriptor?.number) - int(b.p?.periodDescriptor?.number) || a.i - b.i);
  let last: Json | null = null;
  for (const { p } of ordered) {
    if (str(p?.periodDescriptor?.periodType) === "SO") continue;
    for (const g of Array.isArray(p?.goals) ? p.goals : []) {
      const idOk = typeof g?.eventId === "number" || (typeof g?.eventId === "string" && g.eventId !== "");
      if (idOk && str(g?.teamAbbrev?.default) === usAbbr) last = g;
    }
  }
  if (!last) return null;
  return { id: `${gameId}-${last.eventId}`, type: "GOAL", who: b8Name(str(last.name?.default) || str(last.lastName?.default)) };
}

/** Shootout goals per side from summary.shootout (events, else liveScore); null if absent. */
function shootoutOf(landing: Json, home: boolean, usAbbr: string): HockeyBlock["so"] {
  const so = landing?.summary?.shootout;
  if (!so || typeof so !== "object") return null;
  const events: Json[] = Array.isArray(so.events) ? so.events : [];
  if (events.length) {
    let us = 0;
    let opp = 0;
    for (const e of events) {
      if (str(e?.result) !== "goal") continue;
      if (str(e?.teamAbbrev?.default) === usAbbr) us++;
      else opp++;
    }
    return { us, opp };
  }
  const live = so.liveScore;
  if (live && typeof live === "object") {
    return home ? { us: int(live.home), opp: int(live.away) } : { us: int(live.away), opp: int(live.home) };
  }
  return null;
}

function nextOf(g: Json | null, usAbbr: string): HockeyBlock["next"] {
  if (!g) return null;
  const start = startS(g);
  const home = abbrOf(g.homeTeam) === usAbbr;
  const abbr = abbrOf(home ? g.awayTeam : g.homeTeam);
  return { start, day: etDay(start), time: etTime(start), home, abbr, bg: oppBg("nhl", abbr) };
}

/** SPEC §7.3 for the NHL. */
export function pollOf(state: HockeyBlock["state"], startAt: number, nowS: number): number {
  if (state === "in") return 10;
  if (state === "pre" && Number.isFinite(startAt) && startAt - nowS <= PRE_SOON_S) return 60;
  if (state === "none") return 21600;
  return 900;
}

const gidOf = (g: Json | null): string => (int(g?.id) ? `nhl:${int(g.id)}` : "");

export function mapSabres(schedule: Json, landing: Json | null, standings: Json | null, nowS: number): HockeyBlock {
  return mapNhl(SABRES, schedule, landing, standings, nowS, keepUntil6Et).block;
}

export function mapNhl(
  team: NhlTeam,
  schedule: Json,
  landing: Json | null,
  standings: Json | null,
  nowS: number,
  keep: KeepFinal,
): HockeyGame {
  const { current, next } = pickKept(schedule, nowS, keep);
  // The game the block describes: the current one, else (pre) the next one.
  const game: Json | null = current ?? next;
  return {
    block: blockOf(team.nhl, current, next, landing, standings, nowS),
    gid: gidOf(game),
    start: startS(game) || 0,
    nextGid: gidOf(next),
  };
}

function blockOf(
  usAbbr: string,
  current: Json | null,
  next: Json | null,
  landing: Json | null,
  standings: Json | null,
  nowS: number,
): HockeyBlock {
  const block = emptyHockey("nhl");
  block.us.rec = recordOf(standings, usAbbr);
  block.next = nextOf(next, usAbbr);

  const game: Json | null = current ?? next;
  if (!game) return block; // none
  // The landing only counts when it is for the current game.
  const live: Json | null = current && landing && typeof landing === "object" && landing.id === current.id ? landing : null;

  block.state = stateOf(str(live?.gameState) || str(game.gameState));
  block.detail = true;
  const homeSide = live?.homeTeam ?? game.homeTeam;
  const awaySide = live?.awayTeam ?? game.awayTeam;
  block.home = abbrOf(homeSide) === usAbbr;
  const usSide = block.home ? homeSide : awaySide;
  const oppSide = block.home ? awaySide : homeSide;
  const oppAbbr = abbrOf(oppSide);
  block.opp = { abbr: oppAbbr, score: 0, bg: oppBg("nhl", oppAbbr) };
  block.poll = pollOf(block.state, startS(game), nowS);
  if (block.state === "pre") return block;

  block.us.score = int(usSide?.score);
  block.opp.score = int(oppSide?.score);

  if (block.state === "in") {
    block.per = perOf(live?.periodDescriptor ?? game.periodDescriptor);
    block.clock = clockOf(live?.clock?.timeRemaining);
    block.brk = live?.clock?.inIntermission === true;
    block.so = block.per === "SO" && live ? shootoutOf(live, block.home, usAbbr) : null;
    // SOG from this game's landing, also between periods (Rob 2026-12-06: shots on the intermission screen). PP not
    // between periods: the situation would be stale.
    if (live) {
      block.sog = sogOf(usSide, oppSide);
      if (!block.brk) block.pp = block.per === "SO" ? null : ppFromSituation(live.situation, block.home);
    }
    if (live && block.brk) block.perSum = perSumOf(live, block.per, usAbbr);
    block.event = live ? latestGoal(int(game.id), live, usAbbr) : null;
    return block;
  }

  // post: a win is the event (its id by time since the end, SPEC §7.2); a loss has none. The NHL API has no end time
  // (landing, schedule, score and play-by-play carry no wallclock), so endTs is the start + 2 h 40 min fallback.
  block.fin = finOf(str(live?.periodDescriptor?.periodType) || str(game.gameOutcome?.lastPeriodType));
  block.so = block.fin === "SO" && live ? shootoutOf(live, block.home, usAbbr) : null;
  // Final shots from the same landing (FINAL / OFF), for the post-game hold's GAME table (Rob 2026-12-06).
  if (live) block.sog = sogOf(usSide, oppSide);
  const endS = clampEnd(startS(game) + HOCKEY_END_FALLBACK_S, nowS);
  if (endS !== undefined) block.endTs = endS;
  if (block.us.score > block.opp.score) {
    const id = winEventId(String(int(game.id)), endS, nowS);
    if (id) block.event = { id, type: "WIN", who: "" };
  }
  block.poll = postPoll(block.event, endS, block.poll);
  return block;
}

/* ---------- I/O ---------- */

const TIMEOUT_MS = 1500; // leaves the ESPN fallback time inside the block's 3 s deadline
const TTL = { landingLive: 8, landingDone: 60, standings: 3600, schedule: 3600, scheduleGameDay: 600 };
/** Fetch the next game's landing from this long before its start, so puck drop is seen before the schedule catches up. */
const LANDING_LEAD_S = 3600;

/** Per team (at most one entry per catalog team): ET dates with a game, from its last good schedule; none until seen. */
const gameDays = new Map<string, Set<string>>();

/**
 * Isolate memory for the schedule and standings, kept for the cf.cacheTtl their fetch uses (the schedule's judged at lookup:
 * 10 min on a game day, else 1 h), so a build inside it neither fetches nor parses them again. Only successes are stored.
 * Never the landing (live: goal events depend on it). The cached schedule is shared: a build works on a shallow copy.
 */
const scheduleMemos = new Map<string, { json: Json; atS: number }>();
let standingsMemo: { json: Json; atS: number } | null = null;

/** Test hook: forget the memory copies and the game days (cold isolate). */
export function _resetNhlMemo(): void {
  scheduleMemos.clear();
  standingsMemo = null;
  gameDays.clear();
}

const memoFresh = (m: { atS: number } | null, nowS: number, ttlS: number): boolean => !!m && nowS >= m.atS && nowS - m.atS < ttlS;

async function getSchedule(code: string, nowS: number, req?: RequestCache): Promise<Json> {
  const days = gameDays.get(code);
  const gameDay = !days || days.has(etDateKey(nowS)); // unknown -> shorter TTL
  const ttl = gameDay ? TTL.scheduleGameDay : TTL.schedule;
  let memo = scheduleMemos.get(code) ?? null;
  if (!memoFresh(memo, nowS, ttl)) {
    const url = NHL.scheduleOf(code);
    const json = await shared(req, url, () => getJson(url, ttl));
    if (!Array.isArray(json?.games)) throw new Error("NHL schedule: unexpected shape");
    gameDays.set(
      code,
      new Set(
        gamesOf(json)
          .map(startS)
          .filter((st) => Number.isFinite(st))
          .map(etDateKey),
      ),
    );
    memo = { json, atS: nowS };
    scheduleMemos.set(code, memo);
  }
  const cached = memo!.json;
  return { ...cached, games: cached.games.slice() };
}

async function getStandings(nowS: number, req?: RequestCache): Promise<Json> {
  if (!memoFresh(standingsMemo, nowS, TTL.standings)) {
    standingsMemo = { json: await shared(req, NHL.standings, () => getJson(NHL.standings, TTL.standings)), atS: nowS };
  }
  return standingsMemo!.json;
}

async function getJson(url: string, cacheTtl: number): Promise<Json> {
  const ctrl = new AbortController();
  const timer = setTimeout(() => ctrl.abort(), TIMEOUT_MS);
  try {
    const res = await fetch(url, {
      signal: ctrl.signal,
      redirect: "follow", // several NHL endpoints 307 to a dated URL
      headers: UPSTREAM_HEADERS,
      cf: { cacheTtlByStatus: { "200-299": cacheTtl, "300-599": -1 }, cacheEverything: true },
    });
    if (!res.ok) throw new Error(`NHL ${res.status} for ${url}`);
    return await res.json();
  } finally {
    clearTimeout(timer);
  }
}

/**
 * Schedule (required), standings (best-effort) and the landing of the current game. The schedule is cached for minutes, so
 * the landing is also fetched for a game about to start, and its gameState is written back into the schedule entry before
 * mapping: puck drop and the final are seen within the landing TTL, not the schedule TTL.
 */
export async function fetchSabres(nowS: number): Promise<HockeyBlock> {
  return (await fetchNhl(SABRES, nowS, keepUntil6Et)).block;
}

export async function fetchNhl(team: NhlTeam, nowS: number, keep: KeepFinal, req?: RequestCache): Promise<HockeyGame> {
  const [schedule, standings] = await Promise.all([getSchedule(team.nhl, nowS, req), getStandings(nowS, req).catch(() => null)]);

  const { current, next } = pickKept(schedule, nowS, keep);
  // No current game: the next game from 1 h before its start, in case puck drop beats the cached schedule.
  const target: Json | null =
    current ?? (next && startS(next) - nowS <= LANDING_LEAD_S ? next : null);
  let landing: Json | null = null;
  if (target && typeof target.id === "number") {
    // Live, or started per the clock: the landing is the only source of score and clock.
    const live = CURRENT_STATES.has(str(target.gameState)) || startedButNotLive(target, nowS);
    const url = NHL.landing(target.id);
    const p = shared(req, url, () => getJson(url, DONE_STATES.has(str(target.gameState)) ? TTL.landingDone : TTL.landingLive));
    // Required then: fail so last-good is served. Otherwise best-effort.
    landing = live ? await p : await p.catch(() => null);
    const ls = str(landing?.gameState);
    // Written into this build's copy of the entry: the cached schedule stays as fetched.
    if (landing?.id === target.id && ls) schedule.games[schedule.games.indexOf(target)] = { ...target, gameState: ls };
  }
  return mapNhl(team, schedule, landing, standings, nowS, keep);
}
