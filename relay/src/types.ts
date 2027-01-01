/** Relay contract for the Bills block of GET /board — SPEC §4. Do not add/rename fields (except optional `stale`, `event.kind`, `brk`, `endTs`, `next.round`). */

export type GameState = "pre" | "in" | "post" | "none";
/** PAT / 2PT: the try after a Bills TD (id `${tdPlayId}-pat` / `-2pt`; SPEC 7.1.1). */
export type EventType = "TD" | "PAT" | "2PT" | "FG" | "SAFETY" | "TAKEAWAY" | "WIN";
/** Optional detail on a TAKEAWAY event (additive contract field; boards tolerate it missing). */
export type TakeawayKind = "INT" | "FUMBLE";
/** Optional live stoppage from ESPN's latest play (SPEC 7.1.1): TV timeout, team timeout, two-minute warning, end of quarter. */
export type BreakKind = "tv" | "to_buf" | "to_opp" | "2min" | "end1" | "end3" | "end4";

/** NFL playoff round of the next game (additive `next.round`; SPEC 7.1.1). */
export type Round = "WILD CARD" | "DIVISIONAL" | "AFC TITLE" | "NFC TITLE" | "SUPER BOWL";

export interface BillsResponse {
  v: 1;
  state: GameState;
  buf: { score: number; to: number; rec: string };
  opp: { abbr: string; name: string; score: number; to: number; bg: string; fg: string };
  home: boolean;
  q: string; // Q1-Q4, OT, HALF, FINAL, "" (pre / none)
  clock: string;
  poss: "BUF" | "OPP" | null;
  dd: string;
  spot: string;
  redzone: boolean;
  /** Present only while the latest play is a stoppage (state "in", not halftime). */
  brk?: BreakKind;
  event: { id: string; type: EventType; kind?: TakeawayKind } | null;
  /** post only: epoch seconds the game ended (ESPN End of Game wallclock, fallbacks in SPEC §7.1), never in the future. */
  endTs?: number;
  /** abbr/bg: the NEXT opponent's abbreviation and bar color (optional for older readers; `opp` stays the current/last game's). */
  next: { day: string; time: string; opp: string; abbr: string; bg: string; tv: string; kickoff: number; round?: string } | null;
  poll: number;
  ts: number;
  stale?: boolean;
}

/**
 * ESPN payloads are unofficial and loosely shaped; they are treated as untyped JSON and every
 * read is guarded in map.ts.
 */
// eslint-disable-next-line @typescript-eslint/no-explicit-any
export type Json = any;

export interface BillsInputs {
  scoreboard: Json;
  team?: Json;
  schedule?: Json;
  summary?: Json;
}
