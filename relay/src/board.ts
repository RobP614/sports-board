/** GET /board body: SPEC §7.1. Pure composition; no I/O. */
import type { BillsResponse } from "./types";

export type TeamKey = "bills" | "sabres" | "roc";
export type HockeySrc = "nhl" | "espn" | "ht" | "web";

export interface PerSum {
  per: "1ST" | "2ND" | "3RD" | "OT";
  goals: { us: number; opp: number } | null;
  sog: { us: number; opp: number } | null;
}

export interface HockeyBlock {
  state: "none" | "pre" | "in" | "post";
  detail: boolean;
  home: boolean;
  us: { score: number; rec: string };
  opp: { abbr: string; score: number; bg: string };
  per: string;
  clock: string;
  brk: boolean;
  pp: { side: "us" | "opp"; clock: string } | null;
  so: { us: number; opp: number } | null;
  /** Shots on goal, ours first; null or absent when unknown (never a made-up 0-0). Additive: older boards ignore it. */
  sog?: { us: number; opp: number } | null;
  /**
   * Optional, present only while `brk` is true: the period that just ended (the intermission period summary, SPEC §7.1).
   * `goals` / `sog` are that period's own counts, ours first; either is null when upstream does not say (never a made-up
   * 0-0). The whole field is null when neither is known, and for the ESPN / amerks.com fallbacks.
   */
  perSum?: PerSum | null;
  /**
   * Optional, Amerks live away games only (SPEC §7.2): HockeyTech's running power-play counts from the gc-clock,
   * ours first: opportunities (`us`, `opp`) and power-play goals (`usGoals`, `oppGoals`). The board infers a power play
   * from their changes. null when any value is missing or not an integer, and for every other block or state.
   */
  ppc?: { us: number; opp: number; usGoals: number; oppGoals: number } | null;
  event: { id: string; type: "GOAL" | "WIN"; who: string } | null;
  fin: "" | "OT" | "SO";
  /** post only, optional: epoch seconds the game ended, never in the future (SPEC §7.1; the board's final hold). */
  endTs?: number;
  next: { start: number; day: string; time: string; home: boolean; abbr: string; bg: string } | null;
  poll: number;
  src: HockeySrc;
  stale?: boolean;
}

/** Upstream ids of the game a block describes and of its `next`, for /v2; "" / 0 when none or unknown. */
export interface GameIds {
  gid: string;
  start: number;
  nextGid: string;
}

export interface BoardResponse {
  v: 1;
  ts: number;
  poll: number;
  order: TeamKey[];
  stale?: true;
  bills: BillsResponse;
  sabres: HockeyBlock;
  roc: HockeyBlock;
}

export const MIN_POLL_S = 3;
export const MAX_POLL_S = 21600;

export function emptyHockey(src: HockeySrc): HockeyBlock {
  return {
    state: "none",
    detail: false,
    home: false,
    us: { score: 0, rec: "" },
    opp: { abbr: "", score: 0, bg: "" },
    per: "",
    clock: "",
    brk: false,
    pp: null,
    so: null,
    sog: null,
    perSum: null,
    ppc: null,
    event: null,
    fin: "",
    next: null,
    poll: MAX_POLL_S,
    src,
  };
}

export function composeBoard(blocks: { bills: BillsResponse; sabres: HockeyBlock; roc: HockeyBlock }, nowMs: number): BoardResponse {
  const { bills, sabres, roc } = blocks;
  const polls = [bills.poll, sabres.poll, roc.poll].filter((p) => Number.isFinite(p));
  const min = polls.length ? Math.min(...polls) : MAX_POLL_S;
  const board: BoardResponse = {
    v: 1,
    ts: Math.floor(nowMs / 1000),
    poll: Math.min(MAX_POLL_S, Math.max(MIN_POLL_S, Math.round(min))),
    order: ["roc", "bills", "sabres"],
    bills,
    sabres,
    roc,
  };
  if (bills.stale && sabres.stale && roc.stale) board.stale = true;
  return board;
}
