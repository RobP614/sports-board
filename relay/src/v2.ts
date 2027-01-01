/**
 * GET /v2/board?teams=<ids> (SPEC §7.7): one block per picked team, in the order asked. The ids are the team catalog's
 * (catalog/teams.json). Stateless: the list is all the relay learns about a board.
 */
import { emptyHockey, MAX_POLL_S, MIN_POLL_S, type GameIds, type HockeyBlock } from "./board";
import { getBlock } from "./blocks";
import { fetchInputs } from "./espn";
import { fetchNhlEspn } from "./espn_nhl";
import { keepUntil6Hawaii } from "./final";
import { teamById, type CatalogTeam } from "./gen/catalog";
import { TIME_TBD, buildBillsGame, emptyResponse, type BillsGame } from "./map";
import { fetchNhl, type HockeyGame, type NhlTeam, type RequestCache } from "./nhl";
import type { BillsResponse, BreakKind } from "./types";

export const MAX_TEAMS = 6;
/** `poll` for an empty team list. */
const IDLE_POLL_S = 900;
/** A final whose next game is this close asks for NEXT_SOON_POLL_S: the board may already have cleared the final. */
const NEXT_SOON_S = 3 * 3600;
const NEXT_SOON_POLL_S = 60;
/** As /board (SPEC §7.3). */
const FRESH_TTL_S = { nfl: 1, nhl: 8, ahl: 20 };
/** A block that has never been built asks the board back soon. */
const EMPTY_POLL_S = 60;

export interface V2Next {
  gid: string;
  start: number;
  home: boolean;
  abbr: string;
  bg: string;
  /** NFL only: "AT PATRIOTS" / "VS JETS". */
  opp?: string;
  /** NFL only. */
  tv?: string;
  /** NFL only, and only while the time is not set ("SUN 1/10", "TBD"): a board shows a time that is not a clock time as sent. */
  day?: string;
  time?: string;
  /** NFL only, playoff games only ("DIVISIONAL"). */
  round?: string;
}

interface V2Common {
  /** The current game's upstream id ("nhl:", "espn:", "ht:"), "" when none or unknown. */
  gid: string;
  /** Its start, epoch seconds; 0 when none or unknown. */
  start: number;
  next: V2Next | null;
}

export type V2Hockey = Omit<HockeyBlock, "next"> & V2Common;

export type V2Nfl = Omit<BillsResponse, "v" | "ts" | "buf" | "poss" | "brk" | "next"> &
  V2Common & {
    us: BillsResponse["buf"];
    poss: "US" | "OPP" | null;
    brk?: Exclude<BreakKind, "to_buf"> | "to_us";
  };

export type V2Team = ({ id: string; league: "nhl" | "ahl" } & V2Hockey) | ({ id: string; league: "nfl" } & V2Nfl);

export interface V2Board {
  v: 2;
  ts: number;
  poll: number;
  stale?: true;
  teams: V2Team[];
}

/** The Amerks sources (index.ts owns their ladder); `ids` is filled with what the source knows. */
export type RocBuilder = (nowS: number, ids: GameIds) => Promise<HockeyBlock>;

/** The NFL and AHL sources serve one team each; a catalog entry without a source is not served. */
export const hasSource = (t: CatalogTeam): boolean => t.league === "nhl" || t.id === "nfl.buf" || t.id === "ahl.roc";

/** Comma-separated ids: lower-cased, unknown and repeated ones dropped, order kept, the first MAX_TEAMS. */
export function pickTeams(raw: string | null): CatalogTeam[] {
  const out: CatalogTeam[] = [];
  for (const part of (raw ?? "").split(",")) {
    const team = teamById(part.trim().toLowerCase());
    if (!team || !hasSource(team) || out.includes(team)) continue;
    out.push(team);
    if (out.length === MAX_TEAMS) break;
  }
  return out;
}

export const hockeyTeam = (id: string, league: "nhl" | "ahl", block: HockeyBlock, ids: GameIds): V2Team => {
  const { next, ...rest } = block;
  return {
    id,
    league,
    gid: ids.gid,
    start: ids.start,
    ...rest,
    // Day and time text are left out: the board makes its own, in its own time zone.
    next: next
      ? { gid: ids.nextGid, start: Number.isFinite(next.start) ? next.start : 0, home: next.home, abbr: next.abbr, bg: next.bg }
      : null,
  };
};

export const nflTeam = (id: string, game: BillsGame): V2Team => {
  const { v: _v, ts: _ts, buf, poss, brk, next, ...rest } = game.bills;
  return {
    id,
    league: "nfl",
    gid: game.gid,
    start: game.start,
    ...rest,
    us: buf,
    poss: poss === "BUF" ? "US" : poss,
    ...(brk ? { brk: brk === "to_buf" ? ("to_us" as const) : brk } : {}),
    next: next
      ? {
          gid: game.nextGid,
          start: next.kickoff,
          home: game.nextHome,
          abbr: next.abbr,
          bg: next.bg,
          opp: next.opp,
          tv: next.tv,
          ...(next.time === TIME_TBD ? { day: next.day, time: next.time } : {}),
          ...(next.round ? { round: next.round } : {}),
        }
      : null,
  };
};

/** NHL API, else the ESPN scoreboard (SPEC §7.4); if both fail, getBlock serves this team's last good block. */
async function buildNhl(team: NhlTeam, nowS: number, req: RequestCache): Promise<HockeyGame> {
  try {
    return await fetchNhl(team, nowS, keepUntil6Hawaii, req);
  } catch (err) {
    console.warn(`${team.nhl}: NHL failed, trying ESPN:`, err instanceof Error ? err.message : err);
    return fetchNhlEspn(team, nowS, keepUntil6Hawaii, req);
  }
}

function teamBlock(team: CatalogTeam, nowMs: number, req: RequestCache, roc: RocBuilder): Promise<V2Team> {
  const { id } = team;
  const key = `v2-${id}`; // never a /board key: the blocks differ
  const nowS = Math.floor(nowMs / 1000);
  const noIds: GameIds = { gid: "", start: 0, nextGid: "" };
  switch (team.league) {
    case "nfl":
      return getBlock<V2Team>(
        key,
        FRESH_TTL_S.nfl,
        async () => nflTeam(id, buildBillsGame(await fetchInputs(), nowMs)),
        () => nflTeam(id, { ...noIds, nextHome: false, bills: { ...emptyResponse(nowMs), poll: EMPTY_POLL_S } }),
      );
    case "nhl":
      return getBlock<V2Team>(
        key,
        FRESH_TTL_S.nhl,
        async () => {
          const game = await buildNhl(team, nowS, req);
          return hockeyTeam(id, "nhl", game.block, game);
        },
        () => hockeyTeam(id, "nhl", { ...emptyHockey("nhl"), poll: EMPTY_POLL_S }, noIds),
      );
    case "ahl":
      // Finals keep /board's 06:00 ET rule: the Amerks feed is only for boards in Eastern time (the owner's household,
      // SPEC §4 and the design, 4.6), so there is no later time zone to wait for.
      return getBlock<V2Team>(
        key,
        FRESH_TTL_S.ahl,
        async () => {
          const ids = { ...noIds };
          const block = await roc(nowS, ids);
          return hockeyTeam(id, "ahl", block, ids);
        },
        () => hockeyTeam(id, "ahl", { ...emptyHockey("ht"), poll: EMPTY_POLL_S }, noIds),
      );
  }
}

/** A block as this reply sends it: the one rule that depends on the time now, not on when the block was built. */
function atNow(t: V2Team, nowS: number): V2Team {
  const soon = t.state === "post" && !!t.next && t.next.start > 0 && t.next.start - nowS <= NEXT_SOON_S;
  return soon ? { ...t, poll: Math.min(t.poll, NEXT_SOON_POLL_S) } : t;
}

export function composeV2(blocks: V2Team[], nowMs: number): V2Board {
  const ts = Math.floor(nowMs / 1000);
  const teams = blocks.map((t) => atNow(t, ts));
  const polls = teams.map((t) => t.poll).filter((p) => Number.isFinite(p));
  const min = polls.length ? Math.min(...polls) : IDLE_POLL_S;
  const poll = Math.min(MAX_POLL_S, Math.max(MIN_POLL_S, Math.round(min)));
  const stale = teams.length > 0 && teams.every((t) => t.stale);
  return { v: 2, ts, poll, ...(stale ? { stale: true as const } : {}), teams };
}

/** The reply for one request. Never throws: each team has its own deadline and last good copy. */
export async function buildV2(teamsParam: string | null, nowMs: number, roc: RocBuilder): Promise<V2Board> {
  const req: RequestCache = new Map(); // this request only
  const blocks = await Promise.all(pickTeams(teamsParam).map((t) => teamBlock(t, nowMs, req, roc)));
  return composeV2(blocks, nowMs);
}
