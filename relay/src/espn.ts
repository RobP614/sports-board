/** ESPN fetching (unofficial API). All I/O lives here and in index.ts; map.ts stays pure. */
import { findBufEvent, findNextGame, gameStateOf, parseGame } from "./map";
import type { BillsInputs, Json } from "./types";

const BASE = "https://site.api.espn.com/apis/site/v2/sports/football/nfl";
const TIMEOUT_MS = 5000;

export const ESPN_URLS = {
  scoreboard: `${BASE}/scoreboard`,
  team: `${BASE}/teams/buf`,
  schedule: `${BASE}/teams/buf/schedule`,
  summary: (eventId: string) => `${BASE}/summary?event=${encodeURIComponent(eventId)}`,
};

/** cf.cacheTtl (seconds) per endpoint. summaryPost: a finished game's summary (only its End of Game wallclock is read). */
const TTL = { scoreboard: 1, summary: 1, summaryPost: 300, team: 600, schedule: 3600 };
/** A finished game's summary is fetched (for `endTs`, SPEC §7.1) only this long after kickoff; later the fallback is used. */
const POST_SUMMARY_WINDOW_MS = 6 * 3600 * 1000;

async function getJson(url: string, cacheTtl: number): Promise<Json> {
  const ctrl = new AbortController();
  const timer = setTimeout(() => ctrl.abort(), TIMEOUT_MS);
  try {
    const res = await fetch(url, {
      signal: ctrl.signal,
      headers: { accept: "application/json" },
      cf: { cacheTtlByStatus: { "200-299": cacheTtl, "300-599": -1 }, cacheEverything: true },
    });
    if (!res.ok) throw new Error(`ESPN ${res.status} for ${url}`);
    return await res.json(); // body read stays under the same timeout
  } finally {
    clearTimeout(timer);
  }
}

/**
 * Isolate memory for the slow-changing team and schedule bodies, kept for the same cf.cacheTtl the fetch uses, so a
 * build inside it neither fetches nor parses them again. Only successes are stored. Never the scoreboard or summary
 * (live: events depend on them).
 */
const memo = new Map<string, { json: Json; atMs: number }>();

/** Test hook: forget the memory copies (cold isolate). */
export function _resetEspnMemo(): void {
  memo.clear();
}

async function getJsonMemo(url: string, cacheTtl: number): Promise<Json> {
  const atMs = Date.now();
  const hit = memo.get(url);
  if (hit && atMs >= hit.atMs && atMs - hit.atMs < cacheTtl * 1000) return hit.json;
  const json = await getJson(url, cacheTtl);
  memo.set(url, { json, atMs });
  return json;
}

const ignore = () => undefined;

/**
 * Fetch everything buildBills needs. Rejects only if the scoreboard fails (network, non-200, bad
 * JSON, timeout, unexpected shape); team / schedule / summary are best-effort.
 */
export async function fetchInputs(): Promise<BillsInputs> {
  const [scoreboard, team] = await Promise.all([
    getJson(ESPN_URLS.scoreboard, TTL.scoreboard),
    getJsonMemo(ESPN_URLS.team, TTL.team).catch(ignore),
  ]);
  if (!Array.isArray(scoreboard?.events)) throw new Error("ESPN scoreboard: unexpected shape");

  const pick = findBufEvent(scoreboard, Date.now());
  const state = pick ? gameStateOf(pick.event) : null;
  const gameId: string | null = pick ? String(pick.event?.id ?? "") || null : null;

  // Post: the summary carries the End of Game wallclock (endTs), wanted only while the final hold can still matter.
  const kickoffMs = pick ? parseGame(pick.event)?.kickoffMs : undefined;
  const postSummary = state === "post" && kickoffMs !== undefined && Date.now() - kickoffMs < POST_SUMMARY_WINDOW_MS;
  const summaryTtl = state === "in" ? TTL.summary : postSummary ? TTL.summaryPost : null;
  const [summary, schedule] = await Promise.all([
    summaryTtl !== null && gameId ? getJson(ESPN_URLS.summary(gameId), summaryTtl).catch(ignore) : undefined,
    // Schedule only if the team capture can't tell us the next game (and the next game isn't the current one).
    state !== "pre" && !findNextGame(team, undefined, gameId)
      ? getJsonMemo(ESPN_URLS.schedule, TTL.schedule).catch(ignore)
      : undefined,
  ]);

  return { scoreboard, team, schedule, summary };
}
