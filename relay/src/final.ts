/**
 * Post-game rule (SPEC §7.2, §8.5; Rob 2026-12-06): a loss or tie holds the screen 20 min after the game ends, a win
 * 45 min with the WIN celebration at the end and again at about +15 and +30 min. The board times the hold from the
 * block's `endTs`; the relay makes the replays as time-bucketed event ids, so it stays stateless. Pure, no I/O.
 */
import { etDateKey, etHour } from "./et";

/** Is a finished hockey game that started at `gameStartS` still the current one at `nowS`? */
export type KeepFinal = (gameStartS: number, nowS: number) => boolean;

/** /board: the game of today (ET), or of yesterday until 06:00 ET. */
export const keepUntil6Et: KeepFinal = (gameStartS, nowS) => {
  const day = etDateKey(gameStartS);
  return day === etDateKey(nowS) || (etHour(nowS) < 6 && day === etDateKey(nowS - 86400));
};

/**
 * /v2 (NHL): until 06:00 in Hawaii (16:00 UTC, no daylight saving) the day after the game's ET date, so a board in any
 * US time zone still has the final at 06:00 its own time and clears it itself. A game that has not started is never a
 * final, whatever the schedule says.
 */
export const keepUntil6Hawaii: KeepFinal = (gameStartS, nowS) => {
  const [y, m, d] = etDateKey(gameStartS).split("-").map(Number);
  return gameStartS <= nowS && nowS < Date.UTC(y, m - 1, d + 1, 16) / 1000;
};

/** The board holds a lost or tied final this long after `endTs` (firmware FINAL_HOLD_LOSS_S). */
export const FINAL_HOLD_LOSS_S = 20 * 60;
/** The board holds a won final this long after `endTs` (firmware FINAL_HOLD_WIN_S); no WIN event after it. */
export const FINAL_HOLD_WIN_S = 45 * 60;
/** A won final's WIN event id changes every this long after `endTs`: `-final`, `-final-r1`, `-final-r2`. */
export const WIN_REPLAY_EVERY_S = 15 * 60;
/** Inside the win window a block asks for this poll at most, so each replay is seen within about a minute. */
export const WIN_WINDOW_POLL_S = 60;
/** Bills end-time fallback when ESPN gives no play wallclock: kickoff + 3 h 15 min. */
export const BILLS_END_FALLBACK_S = 3 * 3600 + 15 * 60;
/** Hockey end-time fallback when the source gives no end time: start + 2 h 40 min. */
export const HOCKEY_END_FALLBACK_S = 2 * 3600 + 40 * 60;

/** `endS` as whole epoch seconds, never later than now (no future `endTs` in the payload); undefined if not finite. */
export function clampEnd(endS: number | null | undefined, nowS: number): number | undefined {
  if (typeof endS !== "number" || !Number.isFinite(endS)) return undefined;
  return Math.floor(Math.min(endS, nowS));
}

/**
 * WIN event id for a won final ended at `endS`: `{gameId}-final` from the end, `{gameId}-final-r1` from +15 min,
 * `{gameId}-final-r2` from +30 min, null from +45 min (the board dedups by id, so each plays once; a plain `-final` after
 * the window would replay on every board that played r2). No end known: `{gameId}-final`, as before.
 */
export function winEventId(gameId: string, endS: number | undefined, nowS: number): string | null {
  if (!gameId) return null;
  if (endS === undefined) return `${gameId}-final`;
  const age = Math.max(0, nowS - endS);
  if (age >= FINAL_HOLD_WIN_S) return null;
  const k = Math.floor(age / WIN_REPLAY_EVERY_S);
  return k === 0 ? `${gameId}-final` : `${gameId}-final-r${k}`;
}

/**
 * Post poll: at most WIN_WINDOW_POLL_S while a WIN event is in its window (so the replays arrive on time), else `base`.
 * Without an end time there are no replays, so the poll stays `base`.
 */
export function postPoll(event: unknown, endS: number | undefined, base: number): number {
  return event && endS !== undefined ? Math.min(base, WIN_WINDOW_POLL_S) : base;
}
