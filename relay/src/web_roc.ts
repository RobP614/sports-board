/**
 * Amerks block from the amerks.com /games page (SPEC §4 fallback): the nav "Game Center" widget's last game and upcoming
 * games. Gives next/last game and the final only: detail:false, no record, no live score. The parse is strict: any
 * surprise throws, so the caller serves last-good instead of a guess.
 */
import { emptyHockey, type GameIds, type HockeyBlock } from "./board";
import { etDateKey, etDay, etHour, etTime } from "./et";
import { rocPoll } from "./ht";
import { UPSTREAM_HEADERS } from "./http";
import { AHL_NAMES, oppBg } from "./teams";

export const AMERKS_URL = "https://www.amerks.com/games";

export interface WebGame {
  startS: number;
  home: boolean;
  oppCode: string;
  final: boolean;
  usGoals: number;
  oppGoals: number;
}

const US_NAME = "rochester americans";
/** The last game shows no time; it is placed at 19:00 ET on its date (only its date matters: the post window). */
const LAST_GAME_HOUR = 19;
const POST_UNTIL_HOUR = 6;
const IN_WINDOW_S = 3 * 3600;
/** detail:false carries no live score, so polling faster than this buys nothing. */
const WEB_MIN_POLL_S = 60;
const webPoll = (state: HockeyBlock["state"], home: boolean, startS: number, nowS: number): number =>
  Math.max(rocPoll(state, home, startS, nowS), WEB_MIN_POLL_S);

const MONTHS = ["jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"];
const DAYS = ["sun", "mon", "tue", "wed", "thu", "fri", "sat"];
const pad = (n: number): string => String(n).padStart(2, "0");

const fail = (what: string): never => {
  throw new Error(`amerks.com: ${what}`);
};

/** Tag-free, entity-decoded, whitespace-collapsed text. */
function text(html: string): string {
  return html
    .replace(/<[^>]*>/g, " ")
    .replace(/&nbsp;/g, " ")
    .replace(/&#0?39;|&apos;/g, "'")
    .replace(/&quot;/g, '"')
    .replace(/&amp;/g, "&")
    .replace(/\s+/g, " ")
    .trim();
}
const norm = (s: string): string => text(s).toLowerCase();

const NAME_CODES = new Map(Object.entries(AHL_NAMES).map(([name, code]) => [norm(name), code]));

function codeOf(name: string): string {
  const code = NAME_CODES.get(norm(name));
  return code ?? fail(`unknown opponent "${text(name).slice(0, 40)}"`);
}

/** The single <img alt> in a team block. */
function altOf(html: string): string {
  const alts = [...html.matchAll(/<img\b[^>]*\balt="([^"]*)"/g)];
  if (alts.length !== 1) fail(`expected one team image, found ${alts.length}`);
  return alts[0][1];
}

/** "Home" / "Away" label in a team thumb. */
function sideOf(html: string): boolean {
  const mt = /<div class="thumb[^"]*">\s*<div class="abbr">([^<]*)<\/div>/.exec(html);
  const label = mt ? norm(mt[1]) : "";
  if (label === "home") return true;
  if (label === "away") return false;
  return fail("missing Home/Away label");
}

/** UTC epoch seconds of an Eastern wall-clock time (EST or EDT as in force). */
function etAt(y: number, m: number, d: number, h: number, min: number): number {
  const day = new Date(Date.UTC(y, m, d));
  const key = `${day.getUTCFullYear()}-${pad(day.getUTCMonth() + 1)}-${pad(day.getUTCDate())}`;
  for (const off of [-5, -4]) {
    const t = Date.UTC(day.getUTCFullYear(), day.getUTCMonth(), day.getUTCDate(), h - off, min) / 1000;
    if (etHour(t) === h && etDateKey(t) === key) return t;
  }
  return fail("no Eastern time for date");
}

/** "Sat, Dec 05" -> {y, m(0-11), d}: the year in {Y-1, Y, Y+1} whose weekday matches, nearest nowS. Throws otherwise. */
function dateOf(raw: string, nowS: number): { y: number; m: number; d: number } {
  const mt = /^([A-Za-z]{3}),\s+([A-Za-z]{3})\s+(\d{1,2})$/.exec(text(raw));
  if (!mt) return fail(`bad date "${text(raw).slice(0, 20)}"`);
  const wd = DAYS.indexOf(mt[1].toLowerCase());
  const m = MONTHS.indexOf(mt[2].toLowerCase());
  const d = Number(mt[3]);
  if (wd < 0 || m < 0 || d < 1 || d > 31) fail(`bad date "${text(raw)}"`);
  const Y = Number(etDateKey(nowS).slice(0, 4));
  let best: { y: number; dist: number } | null = null;
  for (const y of [Y - 1, Y, Y + 1]) {
    const noon = new Date(Date.UTC(y, m, d, 12));
    if (noon.getUTCMonth() !== m || noon.getUTCDay() !== wd) continue;
    const dist = Math.abs(noon.getTime() / 1000 - nowS);
    if (!best || dist < best.dist) best = { y, dist };
  }
  return best ? { y: best.y, m, d } : fail(`weekday does not match "${text(raw)}"`);
}

/** "5:05PM" -> [17, 5]. */
function hourOf(raw: string): [number, number] {
  const mt = /^(\d{1,2}):(\d{2})\s*([AP])M$/i.exec(text(raw));
  if (!mt) return fail(`bad time "${text(raw).slice(0, 20)}"`);
  const h = Number(mt[1]);
  const min = Number(mt[2]);
  if (h < 1 || h > 12 || min > 59) fail(`bad time "${text(raw)}"`);
  return [(h % 12) + (mt[3].toUpperCase() === "P" ? 12 : 0), min];
}

/** A team block's final score: [mark ("F" when final; "" or a period otherwise), goals]. */
function finalScoreOf(html: string): [string, number] {
  const mt = /<div class="score final_score[^"]*">\s*(?:<div class="abbr">([^<]*)<\/div>)?\s*(\d+)\s*<\/div>/.exec(html);
  if (!mt) return fail("last game: missing final score");
  return [text(mt[1] ?? ""), Number(mt[2])];
}

function parseLast(html: string, nowS: number): WebGame {
  const hi = html.indexOf('<div class="hometeam');
  const ai = html.indexOf('<div class="awayteam');
  const di = html.indexOf('<div class="date">');
  if (hi < 0 || ai < 0 || di < 0 || di < Math.max(hi, ai)) fail("last game: unexpected layout");
  const first = Math.min(hi, ai);
  const second = Math.max(hi, ai);
  const teams = [html.slice(first, second), html.slice(second, di)];
  const ours = teams.filter((t) => norm(altOf(t)) === US_NAME);
  if (ours.length !== 1) fail("last game: no single Amerks side");
  const us = ours[0];
  const opp = teams[teams[0] === us ? 1 : 0];
  const [usMark, usGoals] = finalScoreOf(us);
  const [, oppGoals] = finalScoreOf(opp);
  const dateEnd = html.indexOf("</div>", di);
  if (dateEnd < 0) fail("last game: unexpected layout");
  const dt = dateOf(html.slice(di + '<div class="date">'.length, dateEnd), nowS);
  return {
    startS: etAt(dt.y, dt.m, dt.d, LAST_GAME_HOUR, 0),
    home: sideOf(us),
    oppCode: codeOf(altOf(opp)),
    final: /^F/i.test(usMark),
    usGoals,
    oppGoals,
  };
}

function parseUpcoming(entry: string, nowS: number): WebGame {
  const teams = entry.match(/<div class="(?:hometeam|awayteam)\b/g) ?? [];
  if (teams.length !== 1) fail("upcoming game: expected one team block");
  const name = altOf(entry);
  if (norm(name) === US_NAME) fail("upcoming game: opponent is the Amerks");
  const tm = /<span class="time">([^<]*)<span class="hour">([^<]*)<\/span>/.exec(entry);
  if (!tm) fail("upcoming game: missing date/time");
  const dt = dateOf(tm![1], nowS);
  const [h, min] = hourOf(tm![2]);
  return { startS: etAt(dt.y, dt.m, dt.d, h, min), home: sideOf(entry), oppCode: codeOf(name), final: false, usGoals: 0, oppGoals: 0 };
}

/** Last game and upcoming games from the /games page (or the committed excerpt). Throws on any surprise. */
export function parseAmerksGames(html: string, nowS: number): { last: WebGame | null; upcoming: WebGame[] } {
  const anchor = /id=["']gameswidget_nav["']/.exec(html);
  if (!anchor) fail("games widget not found");
  const end = html.indexOf("</li>", anchor!.index);
  if (end < 0) fail("games widget not closed");
  const w = html.slice(anchor!.index, end);

  const listAt = w.search(/<div class="upcoming_games\s/);
  if (listAt < 0 || !w.includes("upcoming_games_header")) fail("upcoming games list not found");

  let last: WebGame | null = null;
  if (w.includes("latest_games_header")) {
    const lastAt = w.indexOf('<div class="entry latest_game');
    if (lastAt < 0 || lastAt > listAt) fail("last game not found");
    last = parseLast(w.slice(lastAt, listAt), nowS);
  }

  const list = w.slice(listAt);
  const entries = list.split('<div class="entry">').slice(1);
  const images = (list.match(/<img\b/g) ?? []).length;
  if (images !== entries.length) fail(`upcoming games: ${images} images for ${entries.length} entries`);
  const upcoming = entries.map((e) => parseUpcoming(e, nowS));

  if (!last && !upcoming.length) fail("no games listed");
  for (let i = 1; i < upcoming.length; i++) if (upcoming[i].startS <= upcoming[i - 1].startS) fail("upcoming games out of order");
  if (last && upcoming.length && etDateKey(last.startS) > etDateKey(upcoming[0].startS)) fail("last game after the next game (order)");
  return { last, upcoming };
}

/** 06:00 ET the day after the game's (ET) date. */
function postEndS(startS: number): number {
  const [y, m, d] = etDateKey(startS).split("-").map(Number);
  return etAt(y, m - 1, d + 1, POST_UNTIL_HOUR, 0);
}

function nextOf(g: WebGame | undefined): HockeyBlock["next"] {
  return g ? { start: g.startS, day: etDay(g.startS), time: etTime(g.startS), home: g.home, abbr: g.oppCode, bg: oppBg("ahl", g.oppCode) } : null;
}

/**
 * SPEC §7.1/§7.4 from the page: last game final and before 06:00 ET the next day -> post (scores, no event); else the
 * first listed game not 3 h past its start -> pre, or in (ATGAME, detail:false) from its start for 3 h. A listed game more
 * than 3 h past its start (the page not yet updated) is skipped. Poll is rocPoll's, but never under 60 s.
 * `ids`, if given (/v2): the page has no game ids, and the last game has no real start time (only its date).
 */
export function mapRocWeb(p: { last: WebGame | null; upcoming: WebGame[] }, nowS: number, ids?: GameIds): HockeyBlock {
  const block = emptyHockey("web");
  const live = p.upcoming.filter((g) => nowS < g.startS + IN_WINDOW_S);
  const notStarted = live.filter((g) => g.startS > nowS);

  if (p.last && p.last.final && nowS < postEndS(p.last.startS)) {
    const g = p.last;
    block.state = "post";
    block.home = g.home;
    block.us.score = g.usGoals;
    block.opp = { abbr: g.oppCode, score: g.oppGoals, bg: oppBg("ahl", g.oppCode) };
    block.next = nextOf(notStarted[0]);
    block.poll = webPoll("post", g.home, g.startS, nowS);
    return block;
  }

  const g = live[0];
  if (!g) return block; // none
  if (ids) Object.assign(ids, { gid: "", start: g.startS, nextGid: "" });
  const state = nowS >= g.startS ? "in" : "pre";
  block.state = state;
  block.home = g.home;
  block.opp = { abbr: g.oppCode, score: 0, bg: oppBg("ahl", g.oppCode) };
  block.next = nextOf(state === "pre" ? g : live[1]); // a game not yet started is itself the next game
  block.poll = webPoll(state, g.home, g.startS, nowS);
  return block;
}

/* ---------- I/O ---------- */

/** HockeyTech's 1600 ms budget in /board plus this stays inside the 3 s block deadline. */
const WEB_TIMEOUT_MS = 1300;
const TTL_S = 3600;
const TTL_FINAL_DUE_S = 600;
const HOUR_S = 3600;

/**
 * Parsed page, per isolate. Only successful parses are stored. No in-flight sharing: a fetch that never settled would
 * hold every later build hostage (two boards, so concurrent builds are rare and a duplicate fetch is cheap).
 */
let webCache: { parsed: ReturnType<typeof parseAmerksGames>; atS: number } | null = null;
/** nowS of the last failed fetch or parse: no request for WEB_BACKOFF_S after it (both sources down: not every build). */
let webFailedAtS: number | null = null;
const WEB_BACKOFF_S = 60;

/** Test hook. */
export function _resetWebCache(): void {
  webCache = null;
  webFailedAtS = null;
}

/** SPEC §7.3: 60 min; 10 min from 2 h to 4 h after a listed scheduled start (the final is due). */
function ttlS(parsed: ReturnType<typeof parseAmerksGames>, nowS: number): number {
  const due = parsed.upcoming.some((g) => nowS >= g.startS + 2 * HOUR_S && nowS < g.startS + 4 * HOUR_S);
  return due ? TTL_FINAL_DUE_S : TTL_S;
}

async function load(nowS: number): Promise<ReturnType<typeof parseAmerksGames>> {
  const ctrl = new AbortController();
  const timer = setTimeout(() => ctrl.abort(), WEB_TIMEOUT_MS);
  // Rejects on abort, so a fetch or body read that ignores the signal still ends at the timeout.
  const aborted = new Promise<never>((_, reject) => ctrl.signal.addEventListener("abort", () => reject(new Error("aborted")), { once: true }));
  aborted.catch(() => undefined); // an abort after the race settled (e.g. during body cancel) is not an unhandled rejection
  let html: string;
  try {
    let res: Response;
    try {
      console.log("web call"); // key-free call count for the deploy check
      res = await Promise.race([
        fetch(AMERKS_URL, {
          signal: ctrl.signal,
          redirect: "follow",
          headers: { "User-Agent": UPSTREAM_HEADERS["User-Agent"], Accept: "text/html" },
        }),
        aborted,
      ]);
    } catch {
      throw new Error(ctrl.signal.aborted ? "amerks.com: timeout" : "amerks.com: fetch failed");
    }
    if (!res.ok) {
      await res.body?.cancel().catch(() => undefined);
      throw new Error(`amerks.com: http ${res.status}`);
    }
    try {
      html = await Promise.race([res.text(), aborted]);
    } catch {
      throw new Error(ctrl.signal.aborted ? "amerks.com: timeout" : "amerks.com: read failed");
    }
  } finally {
    clearTimeout(timer);
  }
  return parseAmerksGames(html, nowS);
}

/** Amerks block from amerks.com. Throws on any failure (fetch, HTTP, parse; then "backing off" for 60 s) so the caller serves last-good. */
export async function fetchRocWeb(nowS: number, ids?: GameIds): Promise<HockeyBlock> {
  let parsed: ReturnType<typeof parseAmerksGames>;
  if (webCache && nowS >= webCache.atS && nowS < webCache.atS + ttlS(webCache.parsed, nowS)) {
    parsed = webCache.parsed;
  } else {
    if (webFailedAtS !== null && nowS >= webFailedAtS && nowS - webFailedAtS < WEB_BACKOFF_S) throw new Error("amerks.com: backing off");
    try {
      parsed = await load(nowS);
    } catch (e) {
      webFailedAtS = nowS;
      throw e;
    }
    webCache = { parsed, atS: nowS };
    webFailedAtS = null;
  }
  return mapRocWeb(parsed, nowS, ids);
}
