/**
 * A team's hockey block from ESPN's unofficial NHL scoreboard: the fallback when the NHL API fails (SPEC §7.2, §7.4).
 * mapNhlEspn is pure; fetchNhlEspn does the I/O. Scoreboard only: no scorer names (who:""), no power play (pp:null).
 * mapSabresEspn / fetchSabresEspn are the Buffalo, /board forms.
 */
import { UPSTREAM_HEADERS } from "./http";
import { emptyHockey, type HockeyBlock } from "./board";
import { etDay, etTime } from "./et";
import { HOCKEY_END_FALLBACK_S, clampEnd, keepUntil6Et, postPoll, winEventId, type KeepFinal } from "./final";
import { SABRES, pollOf, shared, type HockeyGame, type NhlTeam, type RequestCache } from "./nhl";
import { oppBg } from "./teams";
import type { Json } from "./types";

export const ESPN_NHL = { scoreboard: "https://site.api.espn.com/apis/site/v2/sports/hockey/nhl/scoreboard" };

/** ESPN abbreviations that differ from the NHL API's; the block (and the color table) use the NHL ones. */
const TO_NHL: Record<string, string> = { SJ: "SJS", TB: "TBL", NJ: "NJD", LA: "LAK", UTAH: "UTA" };

const str = (x: unknown): string => (typeof x === "string" ? x : "");
const int = (x: unknown): number => (typeof x === "number" && Number.isFinite(x) ? Math.trunc(x) : 0);

function abbrOf(c: Json): string {
  const a = str(c?.team?.abbreviation).toUpperCase();
  return Object.hasOwn(TO_NHL, a) ? TO_NHL[a] : a;
}

/** ESPN scores are strings ("6"); occasionally objects with a value. */
function scoreOf(c: Json): number {
  const raw = c?.score && typeof c.score === "object" ? c.score.value : c?.score;
  const n = typeof raw === "number" ? raw : typeof raw === "string" && raw.trim() !== "" ? Number(raw) : NaN;
  return Number.isFinite(n) && n >= 0 ? Math.trunc(n) : 0;
}

function compOf(e: Json): Json | null {
  const c = Array.isArray(e?.competitions) ? e.competitions[0] : null;
  return c && typeof c === "object" ? c : null;
}

/** By the NHL code, or by the team's own ESPN code (ESPN has used both "UTA" and "UTAH"). */
const isTeam = (c: Json, team: NhlTeam): boolean => abbrOf(c) === team.nhl || str(c?.team?.abbreviation).toUpperCase() === team.espn;

interface Sides {
  us: Json;
  opp: Json;
  home: boolean;
}

function sidesOf(comp: Json | null, team: NhlTeam): Sides | null {
  const list: Json[] = Array.isArray(comp?.competitors) ? comp.competitors.filter((c: Json) => c && typeof c === "object") : [];
  const us = list.find((c) => isTeam(c, team));
  const opp = list.find((c) => c !== us);
  return us && opp ? { us, opp, home: str(us.homeAway) === "home" } : null;
}

const statusOf = (e: Json): Json => compOf(e)?.status ?? e?.status ?? null;

/** Start as epoch seconds; NaN if missing. */
function startS(e: Json): number {
  const ms = Date.parse(str(e?.date) || str(compOf(e)?.date));
  return Number.isFinite(ms) ? Math.floor(ms / 1000) : NaN;
}

function stateOf(status: Json): "pre" | "in" | "post" | null {
  const name = str(status?.type?.name);
  if (/POSTPONED|CANCEL|SUSPENDED/.test(name)) return null; // not a game to show
  const st = str(status?.type?.state);
  if (st === "pre" || st === "in" || st === "post") return st;
  if (name === "STATUS_FINAL") return "post";
  if (name === "STATUS_SCHEDULED") return "pre";
  if (name === "STATUS_IN_PROGRESS" || name === "STATUS_END_PERIOD") return "in";
  return null;
}

const playoffs = (e: Json): boolean => e?.season?.type === 3;

/** 1ST 2ND 3RD; regular season 4 = OT, 5 = SO; playoffs 4 = OT, 5 = 2OT… */
function perOf(e: Json, status: Json): string {
  const n = int(status?.period);
  if (n <= 0) return "";
  if (n <= 3) return ["", "1ST", "2ND", "3RD"][n];
  if (!playoffs(e)) return n === 4 ? "OT" : "SO";
  const k = n - 3;
  return k <= 1 ? "OT" : `${k}OT`;
}

function finOf(e: Json, status: Json): HockeyBlock["fin"] {
  const text = `${str(status?.type?.detail)} ${str(status?.type?.shortDetail)}`;
  if (/\bSO\b|shootout/i.test(text)) return "SO";
  if (/\d?OT\b|overtime/i.test(text)) return "OT";
  const per = perOf(e, status);
  return per === "SO" ? "SO" : per.endsWith("OT") ? "OT" : "";
}

/** "08:42" -> "8:42". */
const clockOf = (raw: unknown): string => str(raw).replace(/^0(?=\d)/, "");

function recordOf(us: Json): string {
  const recs: Json[] = Array.isArray(us?.records) ? us.records : [];
  const r = recs.find((x) => x?.type === "total" || x?.type === "ytd") ?? recs[0];
  const sum = str(r?.summary);
  return /^\d+-\d+(-\d+)?$/.test(sum) ? sum : "";
}

interface Ev {
  e: Json;
  sides: Sides;
  state: "pre" | "in" | "post";
  start: number;
}

/** Current: the team's live game, else a final still kept (`keep`), else a scheduled one. Next: its next scheduled game. */
function pickEvents(scoreboard: Json, team: NhlTeam, nowS: number, keep: KeepFinal): { current: Ev | null; next: Ev | null } {
  const evs: Ev[] = [];
  for (const e of Array.isArray(scoreboard?.events) ? scoreboard.events : []) {
    if (!e || typeof e !== "object") continue;
    const sides = sidesOf(compOf(e), team);
    const state = stateOf(statusOf(e));
    if (sides && state) evs.push({ e, sides, state, start: startS(e) });
  }
  const pres = evs.filter((x) => x.state === "pre" && Number.isFinite(x.start)).sort((a, b) => a.start - b.start);
  const finals = evs
    .filter((x) => x.state === "post" && Number.isFinite(x.start) && keep(x.start, nowS))
    .sort((a, b) => b.start - a.start);
  const current = evs.find((x) => x.state === "in") ?? finals[0] ?? pres[0] ?? null;
  if (current?.state === "pre") return { current, next: current };
  return { current, next: pres.find((x) => x.start > nowS) ?? null };
}

function nextOf(x: Ev | null): HockeyBlock["next"] {
  if (!x) return null;
  const abbr = abbrOf(x.sides.opp);
  return { start: x.start, day: etDay(x.start), time: etTime(x.start), home: x.sides.home, abbr, bg: oppBg("nhl", abbr) };
}

const idOf = (e: Json): string => (typeof e?.id === "string" ? e.id : typeof e?.id === "number" ? String(e.id) : "");
const gidOf = (x: Ev | null): string => (x && idOf(x.e) ? `espn:${idOf(x.e)}` : "");

export function mapSabresEspn(scoreboard: Json, nowS: number): HockeyBlock {
  return mapNhlEspn(SABRES, scoreboard, nowS, keepUntil6Et).block;
}

export function mapNhlEspn(team: NhlTeam, scoreboard: Json, nowS: number, keep: KeepFinal): HockeyGame {
  const { current, next } = pickEvents(scoreboard, team, nowS, keep);
  return { block: blockOf(current, next, nowS), gid: gidOf(current), start: current?.start || 0, nextGid: gidOf(next) };
}

function blockOf(current: Ev | null, next: Ev | null, nowS: number): HockeyBlock {
  const block = emptyHockey("espn");
  block.next = nextOf(next);
  if (!current) return block; // none

  const { e, sides, state } = current;
  const status = statusOf(e);
  const id = idOf(e);
  block.state = state;
  block.detail = true;
  block.home = sides.home;
  block.us.rec = recordOf(sides.us);
  const oppAbbr = abbrOf(sides.opp);
  block.opp = { abbr: oppAbbr, score: 0, bg: oppBg("nhl", oppAbbr) };
  block.poll = pollOf(state, current.start, nowS);
  if (state === "pre") return block;

  block.us.score = scoreOf(sides.us);
  block.opp.score = scoreOf(sides.opp);

  if (state === "in") {
    block.per = perOf(e, status);
    block.clock = clockOf(status?.displayClock);
    block.brk = str(status?.type?.name) === "STATUS_END_PERIOD" || /intermission/i.test(str(status?.type?.detail));
    // SPEC §7.2: no goal ids from the scoreboard, so one per score of ours; the board does not animate on a src change.
    if (block.us.score > 0 && id) block.event = { id: `${id}-g${block.us.score}`, type: "GOAL", who: "" };
    return block;
  }

  // post: endTs = start + 2 h 40 min (the scoreboard has no end time); a win's WIN id by time since the end (SPEC §7.2).
  block.fin = finOf(e, status);
  const endS = clampEnd(current.start + HOCKEY_END_FALLBACK_S, nowS);
  if (endS !== undefined) block.endTs = endS;
  if (block.us.score > block.opp.score && id) {
    const wid = winEventId(id, endS, nowS);
    if (wid) block.event = { id: wid, type: "WIN", who: "" };
  }
  block.poll = postPoll(block.event, endS, block.poll);
  return block;
}

/* ---------- I/O ---------- */

const TIMEOUT_MS = 2500; // the block's 3 s deadline still bounds the whole NHL -> ESPN chain
const SCOREBOARD_TTL_S = 10;

async function getScoreboard(): Promise<Json> {
  const ctrl = new AbortController();
  const timer = setTimeout(() => ctrl.abort(), TIMEOUT_MS);
  let scoreboard: Json;
  try {
    const res = await fetch(ESPN_NHL.scoreboard, {
      signal: ctrl.signal,
      headers: UPSTREAM_HEADERS,
      cf: { cacheTtlByStatus: { "200-299": SCOREBOARD_TTL_S, "300-599": -1 }, cacheEverything: true },
    });
    if (!res.ok) throw new Error(`ESPN NHL ${res.status}`);
    scoreboard = await res.json();
  } finally {
    clearTimeout(timer);
  }
  if (!Array.isArray(scoreboard?.events)) throw new Error("ESPN NHL scoreboard: unexpected shape");
  return scoreboard;
}

export async function fetchSabresEspn(nowS: number): Promise<HockeyBlock> {
  return (await fetchNhlEspn(SABRES, nowS, keepUntil6Et)).block;
}

export async function fetchNhlEspn(team: NhlTeam, nowS: number, keep: KeepFinal, req?: RequestCache): Promise<HockeyGame> {
  const game = mapNhlEspn(team, await shared(req, ESPN_NHL.scoreboard, getScoreboard), nowS, keep);
  // The scoreboard only covers one day, so "none" here would lose the next game; defer to the last-good copy (SPEC §7.4).
  const name = team.nhl === SABRES.nhl ? "Sabres" : team.nhl;
  if (game.block.state === "none") throw new Error(`ESPN NHL scoreboard: no ${name} game`);
  return game;
}
