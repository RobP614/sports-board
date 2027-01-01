/**
 * Pure mapping: ESPN payloads -> BillsResponse (SPEC §4). No I/O; never throws on missing fields.
 * ESPN field shapes: see test/fixtures/FIELD_NOTES.md.
 */
import { DEFAULT_OPP_COLORS, opponentColors } from "./colors";
import { formatKickoff } from "./et";
import { BILLS_END_FALLBACK_S, clampEnd, postPoll, winEventId } from "./final";
import type { BillsInputs, BillsResponse, BreakKind, EventType, GameState, Json, Round, TakeawayKind } from "./types";

/** An event is only announced while its play is at most this old (seconds). */
export const EVENT_WINDOW_S = 240;
/**
 * PAT / 2PT window, from the TD play's wallclock: ESPN appends the try to the TD play's text about 3 minutes (or more) after
 * the TD is logged, past EVENT_WINDOW_S.
 */
export const PAT_WINDOW_S = 600;

const BUF_ABBR = "BUF";
const BUF_ID = "2";
const HOUR_MS = 3_600_000;
/** Tolerated wallclock skew (play timestamp slightly in the future), seconds. */
const FUTURE_SKEW_S = 60;
/** Plays without a wallclock only qualify if among this many most-recent plays. */
const NO_WALLCLOCK_TAIL = 6;

/** none: hourly, so the next playoff opponent and a time set late (TIME_TBD) show up soon after ESPN has them. */
const POLL = { in: 3, preSoon: 60, pre: 900, post: 900, none: 3600 } as const;

/** `next.time` of a game whose time is not set: ESPN sends midnight Eastern with `timeValid: false`. Boards show it as sent. */
export const TIME_TBD = "TBD";

const TAKEAWAY_RE = /interception|fumble recovery \(opponent\)|opp fumble recovery|fumble return/i;

// ---------------------------------------------------------------------------------------------
// Small guarded readers

function arr(v: unknown): Json[] {
  return Array.isArray(v) ? v : v && typeof v === "object" ? [v] : [];
}

function str(v: unknown, def = ""): string {
  if (typeof v === "string") return v;
  if (typeof v === "number" && Number.isFinite(v)) return String(v);
  return def;
}

/** Number from number | numeric string | {value} | {displayValue} (scoreboard vs team/schedule). */
function num(v: unknown, def = 0): number {
  if (typeof v === "number") return Number.isFinite(v) ? v : def;
  if (typeof v === "string") {
    const n = Number(v);
    return v.trim() !== "" && Number.isFinite(n) ? n : def;
  }
  if (v && typeof v === "object") {
    const o = v as Json;
    return num(o.value ?? o.displayValue, def);
  }
  return def;
}

function parseMs(v: unknown): number | null {
  if (typeof v !== "string" || !v) return null;
  const ms = Date.parse(v);
  return Number.isFinite(ms) ? ms : null;
}

// ---------------------------------------------------------------------------------------------
// Event / competitor helpers

function isBufCompetitor(c: Json): boolean {
  return c?.team?.abbreviation === BUF_ABBR || str(c?.id) === BUF_ID || str(c?.team?.id) === BUF_ID;
}

function competitionOf(ev: Json): Json {
  return arr(ev?.competitions)[0] ?? {};
}

function competitorsOf(ev: Json): Json[] {
  return arr(competitionOf(ev).competitors);
}

function statusOf(ev: Json): Json {
  return competitionOf(ev).status ?? ev?.status ?? {};
}

function stateOf(status: Json): "pre" | "in" | "post" {
  const s = str(status?.type?.state);
  if (s === "pre" || s === "in" || s === "post") return s;
  const name = str(status?.type?.name).toUpperCase();
  if (/FINAL|POSTPONED|CANCELED|CANCELLED|FORFEIT/.test(name) || status?.type?.completed === true) return "post";
  if (/PROGRESS|HALFTIME|END_PERIOD|OVERTIME|DELAY|SUSPEND/.test(name)) return "in";
  return "pre";
}

/** pre | in | post for an event from any ESPN endpoint (used to decide what else to fetch). */
export function gameStateOf(ev: Json): "pre" | "in" | "post" {
  return stateOf(statusOf(ev));
}

function isHalftime(status: Json): boolean {
  return (
    str(status?.type?.name).toUpperCase() === "STATUS_HALFTIME" || /half/i.test(str(status?.type?.shortDetail))
  );
}

function recordOf(competitor: Json): string {
  const recs = arr(competitor?.records);
  const total = recs.find((r) => r?.type === "total" || r?.name === "overall");
  const s = str(total?.summary) || str(recs[0]?.summary);
  if (s) return s;
  // summary-endpoint shape: `record: [{type, summary}]`
  const rec2 = arr(competitor?.record);
  return str(rec2.find((r) => r?.type === "total")?.summary) || str(rec2[0]?.summary);
}

function teamRecord(team: Json): string {
  const items = arr(team?.team?.record?.items);
  return str(items.find((r) => r?.type === "total")?.summary) || str(items[0]?.summary);
}

function oppName(team: Json): string {
  return (
    str(team?.name) ||
    str(team?.nickname) ||
    str(team?.shortDisplayName) ||
    str(team?.displayName) ||
    str(team?.location) ||
    str(team?.abbreviation)
  ).toUpperCase();
}

interface BufEventPick {
  event: Json;
  buf: Json | undefined;
  opp: Json | undefined;
}

/** BUF event in a scoreboard: prefer `in`, then the one nearest to now. */
export function findBufEvent(scoreboard: Json, nowMs: number): BufEventPick | null {
  const matches = arr(scoreboard?.events).filter((e) => competitorsOf(e).some(isBufCompetitor));
  if (!matches.length) return null;
  const dist = (e: Json) => Math.abs((parseMs(competitionOf(e).date ?? e?.date) ?? nowMs) - nowMs);
  matches.sort((a, b) => {
    const ai = stateOf(statusOf(a)) === "in" ? 0 : 1;
    const bi = stateOf(statusOf(b)) === "in" ? 0 : 1;
    return ai - bi || dist(a) - dist(b);
  });
  const event = matches[0];
  const comps = competitorsOf(event);
  return { event, buf: comps.find(isBufCompetitor), opp: comps.find((c) => !isBufCompetitor(c)) };
}

// ---------------------------------------------------------------------------------------------
// Next game

export interface GameInfo {
  id: string;
  kickoffMs: number;
  /** The date is known, the time is not: kickoffMs is ESPN's midnight placeholder. */
  timeTbd: boolean;
  home: boolean;
  oppAbbr: string;
  oppName: string;
  /** Opponent bar color hex (LED-tuned, SPEC §6); gray when ESPN did not send team colors. */
  oppBg: string;
  tv: string;
  state: "pre" | "in" | "post";
  /** Playoff round, "" when none. */
  round: Round | "";
}

const POSTSEASON = 3;
/** Postseason `week.number`: the fallback when no headline names the round (4 is the Pro Bowl). Week 3 is the AFC's title game for us. */
const ROUND_BY_WEEK: Record<number, Round> = { 1: "WILD CARD", 2: "DIVISIONAL", 3: "AFC TITLE", 5: "SUPER BOWL" };

/**
 * The playoff round of an event, "" when none (SPEC 7.1.1). ESPN names it in one of `notes[].headline` (regular-season
 * games carry other notes there); the season type is `season.type` on the scoreboard and `seasonType.type` on
 * team.nextEvent and /schedule, and a known one that is not the postseason means no round.
 */
export function roundOf(ev: Json): Round | "" {
  const type = num(ev?.seasonType?.type, num(ev?.season?.type, NaN));
  if (Number.isFinite(type) && type !== POSTSEASON) return "";
  const notes = competitionOf(ev).notes;
  for (const note of Array.isArray(notes) ? notes : []) {
    const headline = typeof note?.headline === "string" ? note.headline : "";
    if (/super bowl/i.test(headline)) return "SUPER BOWL"; // never the numeral
    if (/wild ?card/i.test(headline)) return "WILD CARD";
    if (/divisional/i.test(headline)) return "DIVISIONAL";
    const title = /(AFC|NFC)\s+championship/i.exec(headline);
    if (title) return title[1].toUpperCase() === "NFC" ? "NFC TITLE" : "AFC TITLE";
  }
  return type === POSTSEASON ? (ROUND_BY_WEEK[num(ev?.week?.number)] ?? "") : "";
}

/** Max length so "ON <TV>" fits the 64 px board (B8: "ON " + 7 chars). */
const TV_MAX = 7;

function shortTv(name: string): string {
  const u = name.trim().toUpperCase().split("/")[0].trim();
  if (!u) return "";
  if (u.includes("PRIME")) return "PRIME";
  if (u.includes("NFL NETWORK") || u === "NFLN") return "NFLN";
  return u.slice(0, TV_MAX);
}

const STREAMING_NAME = /PRIME|NETFLIX|PEACOCK|YOUTUBE|APPLE|PARAMOUNT\+|ESPN\+|\+$/i;

interface TvCandidate {
  name: string;
  tv: boolean; // a TV network (vs streaming)
  national: boolean;
}

/** Collect every broadcast entry on an event, classifying TV vs streaming and national vs local. */
function tvCandidates(ev: Json): TvCandidate[] {
  const comp = competitionOf(ev);
  const out: TvCandidate[] = [];
  const add = (name: string, type: string, market: string) => {
    if (!name) return;
    const t = type.trim().toLowerCase();
    // Entries without a type (scoreboard `broadcasts[].names`) are classified by name.
    const tv = t ? t === "tv" : !STREAMING_NAME.test(name);
    out.push({ name, tv, national: market.trim().toLowerCase() === "national" });
  };
  for (const b of arr(comp.broadcasts)) {
    const name = str(arr(b?.names)[0]) || str(b?.media?.shortName) || str(b?.shortName) || str(b?.name);
    add(name, str(b?.type?.shortName), str(b?.market?.type) || str(b?.market));
  }
  for (const g of arr(comp.geoBroadcasts ?? ev?.geoBroadcasts)) {
    add(str(g?.media?.shortName), str(g?.type?.shortName), str(g?.market?.type) || str(g?.market));
  }
  return out;
}

/** Prefer national TV, then any TV, then the first streaming entry; shortened, uppercase, <= 7 chars. */
function tvOf(ev: Json): string {
  const c = tvCandidates(ev);
  const pick =
    c.find((x) => x.tv && x.national) ?? c.find((x) => x.tv) ?? c[0];
  if (pick) return shortTv(pick.name);
  const comp = competitionOf(ev);
  return shortTv(str(ev?.broadcast) || str(comp.broadcast));
}

export function parseGame(ev: Json): GameInfo | null {
  const comp = competitionOf(ev);
  const kickoffMs = parseMs(comp.date ?? ev?.date);
  if (kickoffMs === null) return null;
  const comps = competitorsOf(ev);
  const buf = comps.find(isBufCompetitor);
  const opp = comps.find((c) => !isBufCompetitor(c));
  if (!opp) return null;
  const home = buf ? buf.homeAway === "home" : opp.homeAway === "away";
  return {
    id: str(ev?.id) || str(comp.id),
    kickoffMs,
    timeTbd: ev?.timeValid === false || comp.timeValid === false, // schedule: both; scoreboard: the competition only
    home,
    oppAbbr: str(opp?.team?.abbreviation).toUpperCase(),
    oppName: oppName(opp?.team),
    oppBg: opponentColors(opp?.team?.color, opp?.team?.alternateColor).bg,
    tv: tvOf(ev),
    state: stateOf(statusOf(ev)),
    round: roundOf(ev),
  };
}

/**
 * Next scheduled (pre) Bills game from the team capture (`team.nextEvent[]`) or, failing that, the
 * schedule capture. `excludeId` is the current game (never its own "next").
 */
export function findNextGame(team: Json, schedule: Json, excludeId: string | null): GameInfo | null {
  const usable = (g: GameInfo | null): g is GameInfo => !!g && g.state === "pre" && g.id !== excludeId;
  for (const ev of arr(team?.team?.nextEvent)) {
    const g = parseGame(ev);
    if (usable(g)) return g;
  }
  const games = arr(schedule?.events)
    .map(parseGame)
    .filter(usable)
    .sort((a, b) => a.kickoffMs - b.kickoffMs);
  return games[0] ?? null;
}

function nextOut(g: GameInfo | null): BillsResponse["next"] {
  if (!g) return null;
  const { day, time } = formatKickoff(g.kickoffMs);
  return {
    day,
    time: g.timeTbd ? TIME_TBD : time,
    opp: `${g.home ? "VS" : "AT"} ${g.oppName}`,
    abbr: g.oppAbbr,
    bg: g.oppBg,
    tv: g.tv,
    kickoff: Math.floor(g.kickoffMs / 1000),
    ...(g.round ? { round: g.round } : {}),
  };
}

// ---------------------------------------------------------------------------------------------
// Events

interface EventOut {
  id: string;
  type: EventType;
  /** Only for TAKEAWAY. */
  kind?: TakeawayKind;
}

/** INT for interception play types, FUMBLE for everything else TAKEAWAY_RE accepts (fumble recoveries/returns). */
function takeawayKind(typeText: string): TakeawayKind {
  return /interception/i.test(typeText) ? "INT" : "FUMBLE";
}

function classifyScore(typeText: string, scoringTypeName: string): "TD" | "FG" | "SAFETY" | null {
  if (/touchdown/i.test(typeText) || scoringTypeName === "touchdown") return "TD";
  if (/field goal good/i.test(typeText) || scoringTypeName === "field-goal") return "FG";
  if (/safety/i.test(typeText) || scoringTypeName === "safety") return "SAFETY";
  return null;
}

/** Numeric id suffix after the game id, scaled like ESPN's sequenceNumber (id suffix x 100). */
function seqFromId(id: string, gameId: string): number {
  const tail = gameId && id.startsWith(gameId) ? id.slice(gameId.length) : id.replace(/\D/g, "").slice(-6);
  const n = Number(tail);
  return Number.isFinite(n) ? n * 100 : 0;
}

interface PlayRef {
  id: string;
  seq: number;
  wallMs: number | null;
  typeText: string;
  text: string;
  pointAfterAttempt: Json;
  startTeam: string;
  endTeam: string;
}

function flattenPlays(summary: Json, gameId: string): PlayRef[] {
  const drives = [...arr(summary?.drives?.previous), ...arr(summary?.drives?.current)];
  const plays: PlayRef[] = [];
  for (const d of drives) {
    for (const p of arr(d?.plays)) {
      const id = str(p?.id);
      if (!id) continue;
      plays.push({
        id,
        seq: num(p?.sequenceNumber, NaN) || seqFromId(id, gameId),
        wallMs: parseMs(p?.wallclock),
        typeText: str(p?.type?.text),
        text: str(p?.text),
        pointAfterAttempt: p?.pointAfterAttempt,
        startTeam: str(p?.start?.team?.id),
        endTeam: str(p?.end?.team?.id),
      });
    }
  }
  return plays;
}

/**
 * The try after a touchdown. ESPN has no separate PAT play: it appends the try to the TD play's text ("... TOUCHDOWN.
 * T.Bass extra point is GOOD, Center-..., Holder-..."; two-point: "TWO-POINT CONVERSION ATTEMPT. ... ATTEMPT SUCCEEDS.")
 * about 3-4 min after the TD; the scoring play's summary text says "(Tyler Bass Kick)" / "... Two-Point Conversion)".
 * Text first: only what follows the last TOUCHDOWN is read (a blocked punt returned for a score is not a blocked kick);
 * failed, blocked, aborted -> null. When the text says nothing about the try, the structured `pointAfterAttempt` is the
 * fallback: {id 61 "Extra Point Good", value 1} / {id 15 "Two Point Pass", value 2}; value 0 = failed, {id 0 "Not
 * Available"} until then.
 */
export function patOf(text: string, pointAfterAttempt?: Json): "PAT" | "2PT" | null {
  const i = text.toUpperCase().lastIndexOf("TOUCHDOWN");
  const tail = i >= 0 ? text.slice(i + "TOUCHDOWN".length) : text;
  if (/no good|fail|block|abort|nullified|no play/i.test(tail)) return null;
  if (/two-point conversion attempt/i.test(tail)) return /attempt succeeds/i.test(tail) ? "2PT" : null;
  if (/two-point (?:pass |run |rush )?conversion\)/i.test(tail)) return "2PT"; // scoringPlays wording
  if (/extra point is good/i.test(tail)) return "PAT";
  if (/\bkick\)/i.test(tail)) return "PAT"; // scoringPlays wording: "(Tyler Bass Kick)"
  if (/extra point|two-point|kick/i.test(tail)) return null; // the text names the try but not as good
  const value = num(pointAfterAttempt?.value, 0);
  const label = str(pointAfterAttempt?.text);
  if (value === 1 && /extra point good/i.test(label)) return "PAT";
  if (value === 2 && /two[- ]point/i.test(label)) return "2PT";
  return null;
}

function eventOut(c: EventOut): EventOut {
  return c.kind ? { id: c.id, type: c.type, kind: c.kind } : { id: c.id, type: c.type };
}

function summaryUsable(summary: Json): boolean {
  return Array.isArray(summary?.scoringPlays) || !!summary?.drives;
}

function eventFromSummary(summary: Json, gameId: string, bufId: string, nowMs: number): EventOut | null {
  const plays = flattenPlays(summary, gameId);
  const byId = new Map(plays.map((p) => [p.id, p]));

  interface Cand {
    id: string;
    type: EventType;
    kind?: TakeawayKind;
    seq: number;
    wallMs: number | null;
    windowS: number;
  }
  const cands = new Map<string, Cand>();

  for (const sp of arr(summary?.scoringPlays)) {
    const id = str(sp?.id);
    if (!id || str(sp?.team?.id) !== bufId) continue;
    const type = classifyScore(str(sp?.type?.text), str(sp?.scoringType?.name));
    if (!type) continue;
    const ref = byId.get(id);
    const seq = ref?.seq ?? seqFromId(id, gameId);
    const wallMs = ref?.wallMs ?? null;
    cands.set(id, { id, type, seq, wallMs, windowS: EVENT_WINDOW_S });
    if (type !== "TD") continue;
    // The try: newer than its own TD (it wins once ESPN adds it), older than any later play; window from the TD wallclock.
    const pat = ref ? patOf(ref.text, ref.pointAfterAttempt) : patOf(str(sp?.text), sp?.pointAfterAttempt);
    if (pat) {
      const pid = `${id}-${pat === "PAT" ? "pat" : "2pt"}`;
      cands.set(pid, { id: pid, type: pat, seq: seq + 0.5, wallMs, windowS: PAT_WINDOW_S });
    }
  }
  for (const p of plays) {
    // TD beats TAKEAWAY for pick-sixes: never overwrite a scoring candidate.
    if (cands.has(p.id)) continue;
    if (p.startTeam && p.startTeam !== bufId && p.endTeam === bufId && TAKEAWAY_RE.test(p.typeText)) {
      cands.set(p.id, { id: p.id, type: "TAKEAWAY", kind: takeawayKind(p.typeText), seq: p.seq, wallMs: p.wallMs, windowS: EVENT_WINDOW_S });
    }
  }

  let best: Cand | null = null;
  for (const c of cands.values()) if (!best || c.seq > best.seq) best = c;
  if (!best) return null;

  if (best.wallMs !== null) {
    const ageS = (nowMs - best.wallMs) / 1000;
    return ageS <= best.windowS && ageS >= -FUTURE_SKEW_S ? eventOut(best) : null;
  }
  // No wallclock: only if it is among the last few plays of the game.
  if (!plays.length) return null;
  const seqs = plays.map((p) => p.seq).sort((a, b) => a - b);
  const threshold = seqs[Math.max(0, seqs.length - NO_WALLCLOCK_TAIL)];
  return best.seq >= threshold ? eventOut(best) : null;
}

/**
 * When the game ended, epoch seconds (SPEC §7.1 `endTs`): the wallclock of the summary's "End of Game" play, else of the
 * latest play with a wallclock (by sequence), else the summary's `meta.lastPlayWallClock`, else kickoff + 3 h 15 min. A
 * wallclock before kickoff is ignored.
 * Never later than now; undefined with no summary play and no kickoff.
 */
export function billsEndS(summary: Json, gameId: string, kickoffMs: number | undefined, nowMs: number): number | undefined {
  const nowS = Math.floor(nowMs / 1000);
  const ok = (p: PlayRef) => p.wallMs !== null && (kickoffMs === undefined || p.wallMs >= kickoffMs);
  const plays = summaryUsable(summary) ? flattenPlays(summary, gameId).filter(ok) : [];
  const ends = plays.filter((p) => /^end of game$/i.test(p.typeText.trim()));
  const pickLatest = (xs: PlayRef[]) => xs.reduce<PlayRef | null>((b, p) => (!b || p.seq > b.seq ? p : b), null);
  const play = pickLatest(ends) ?? pickLatest(plays);
  if (play?.wallMs != null) return clampEnd(play.wallMs / 1000, nowS);
  const meta = parseMs(summary?.meta?.lastPlayWallClock);
  if (meta !== null && (kickoffMs === undefined || meta >= kickoffMs)) return clampEnd(meta / 1000, nowS);
  return kickoffMs === undefined ? undefined : clampEnd(kickoffMs / 1000 + BILLS_END_FALLBACK_S, nowS);
}

/** Fallback when the summary is unavailable: classify the scoreboard's situation.lastPlay. */
function eventFromLastPlay(situation: Json, bufId: string): EventOut | null {
  const lp = situation?.lastPlay;
  const id = str(lp?.id);
  if (!id) return null;
  const typeText = str(lp?.type?.text);
  const teamId = str(lp?.team?.id);
  if (teamId === bufId) {
    const t = classifyScore(typeText, "") ?? (num(lp?.scoreValue) === 6 ? "TD" : null);
    if (t) return { id, type: t };
  }
  const start = str(lp?.start?.team?.id);
  const end = str(lp?.end?.team?.id);
  if (start && start !== bufId && end === bufId && TAKEAWAY_RE.test(typeText)) return { id, type: "TAKEAWAY", kind: takeawayKind(typeText) };
  return null;
}

const RED_ZONE_OVER_RE = /field goal|extra point|two-point|kickoff|touchdown|interception|punt|safety|turnover/i;

/** Administrative plays: the clock stops but nothing happens on the field (ESPN logs one after nearly every score). */
const STOPPAGE_RE = /^(official timeout|timeout|two-minute warning|end period|end of half)$/i;

export function isStoppage(play: Json): boolean {
  return STOPPAGE_RE.test(str(play?.type?.text).trim());
}

/**
 * ESPN's plays, oldest first by sequence: the summary's drives plus the scoreboard's situation.lastPlay (same shape). The
 * summary runs about one play (~30 s) behind the scoreboard, and either can be the newer one, so neither is used alone.
 * Sequence = sequenceNumber, else the play id's suffix after the game id (x100, the same scale).
 */
function playsBySeq(situation: Json, summary: Json, gameId: string): Json[] {
  const plays: Array<{ p: Json; seq: number }> = [];
  const add = (p: Json) => {
    const id = str(p?.id);
    if (id) plays.push({ p, seq: num(p?.sequenceNumber, NaN) || seqFromId(id, gameId) });
  };
  if (summaryUsable(summary)) for (const d of [...arr(summary?.drives?.previous), ...arr(summary?.drives?.current)]) for (const p of arr(d?.plays)) add(p);
  const lp = situation?.lastPlay;
  if (lp && typeof lp === "object") {
    if (str(lp.id)) add(lp);
    else plays.push({ p: lp, seq: Infinity }); // no id to order it by: the scoreboard is the fresher source
  }
  // Stable: on equal sequence the scoreboard's lastPlay (added last) counts as the newer copy.
  return plays.sort((x, y) => x.seq - y.seq).map((x) => x.p);
}

/** ESPN's latest play: the higher sequence of the summary's last play and situation.lastPlay (null if neither). */
export function latestPlay(situation: Json, summary?: Json, gameId = ""): Json {
  const plays = playsBySeq(situation, summary, gameId);
  return plays.length ? plays[plays.length - 1] : null;
}

/**
 * The play the red-zone rules look at: the latest non-stoppage play by the same sequence rule (the post-TD "Official
 * Timeout" must not hide the touchdown). Only stoppages known: situation.lastPlay.
 */
export function redZonePlay(situation: Json, summary?: Json, gameId = ""): Json {
  const plays = playsBySeq(situation, summary, gameId);
  for (let i = plays.length - 1; i >= 0; i--) if (!isStoppage(plays[i])) return plays[i];
  return situation?.lastPlay;
}

/**
 * ESPN keeps situation.isRedZone true after a score or turnover until it logs the next snap. True = show the red zone OFF
 * although isRedZone is true: the play (redZonePlay: the latest non-stoppage play) scored or changed possession, there is
 * no spot (a real red-zone snap always has one, e.g. "NE 8"), or the spot is not inside the opponent's 20.
 */
export function redZoneOver(situation: Json, oppAbbr: string, summary?: Json, gameId = ""): boolean {
  const lp = redZonePlay(situation, summary, gameId);
  if (lp && typeof lp === "object") {
    if (lp.scoringPlay === true || num(lp.scoreValue) > 0) return true;
    const typeText = str(lp.type?.text);
    const startTeam = str(lp.start?.team?.id);
    const endTeam = str(lp.end?.team?.id);
    const teamsDiffer = startTeam !== "" && endTeam !== "" && startTeam !== endTeam;
    if (RED_ZONE_OVER_RE.test(typeText)) return true;
    // A fumble the offence recovers keeps the ball (still a red-zone snap); only call it over when the teams differ
    // (covered below) or when ESPN gives no teams to tell ("Fumble Recovery (Opponent)" is a turnover).
    if (/fumble/i.test(typeText) && (teamsDiffer || startTeam === "" || endTeam === "")) return true;
    if (teamsDiffer) return true;
  }
  const spot = str(situation?.possessionText).trim();
  if (situation?.isRedZone === true && !spot) return true; // 2026-12-06: isRedZone + no spot during the post-TD break
  const m = /^([A-Za-z]{2,4})\s+(\d{1,2})$/.exec(spot);
  if (m && oppAbbr) {
    if (m[1].toUpperCase() !== oppAbbr.toUpperCase()) return true; // BUF's own half
    if (Number(m[2]) > 20) return true; // opponent's side, but outside the 20
  }
  return false;
}

/**
 * Stoppage label from ESPN's latest play (latestPlay; stateless: it clears when the next real play is logged).
 * "Timeout": the play's team is the team WITH THE BALL, not the caller, so the caller comes from the text ("Timeout #1 by
 * NE at 09:05."): "by BUF" -> to_buf, any other abbreviation -> to_opp (ESPN uses its own, e.g. "HST" / "LA"); none -> no
 * label. "End Period": the status has already moved to the next quarter (END QUARTER 3 came with Q4 15:00), so the quarter
 * comes from the text "END QUARTER n", else the play's period: end1 / end3 / end4 (the 2nd ends in "End of Half").
 */
export function breakOf(play: Json): BreakKind | undefined {
  const t = str(play?.type?.text).trim().toLowerCase();
  if (t === "official timeout") return "tv";
  if (t === "two-minute warning") return "2min";
  if (t === "end period") {
    const q = num(/END QUARTER (\d)/i.exec(str(play?.text))?.[1], 0) || num(play?.period?.number, 0);
    return q === 1 ? "end1" : q === 3 ? "end3" : q === 4 ? "end4" : undefined;
  }
  if (t === "timeout") {
    const by = /\bby ([A-Z]{2,4})\b/.exec(str(play?.text))?.[1];
    if (by) return by === BUF_ABBR ? "to_buf" : "to_opp";
  }
  return undefined;
}

// ---------------------------------------------------------------------------------------------
// Build

/** Valid, neutral body used when there is no data at all (and as the base for state "none"). */
export function emptyResponse(nowMs: number): BillsResponse {
  return {
    v: 1,
    state: "none",
    buf: { score: 0, to: 0, rec: "" },
    opp: { abbr: "", name: "", score: 0, to: 0, ...DEFAULT_OPP_COLORS },
    home: false,
    q: "",
    clock: "",
    poss: null,
    dd: "",
    spot: "",
    redzone: false,
    event: null,
    next: null,
    poll: POLL.none,
    ts: Math.floor(nowMs / 1000),
  };
}

/** The /bills object plus what /v2 adds: the ESPN ids of the current and next game, its kickoff, the next game's side. */
export interface BillsGame {
  bills: BillsResponse;
  gid: string; // "espn:<id>", "" when there is no current game
  start: number; // epoch s, 0 when none or unknown
  nextGid: string;
  nextHome: boolean;
}

const gidOf = (id: string): string => (id ? `espn:${id}` : "");

export function buildBills(inputs: BillsInputs, nowMs: number): BillsResponse {
  return buildBillsGame(inputs, nowMs).bills;
}

export function buildBillsGame(inputs: BillsInputs, nowMs: number): BillsGame {
  const { scoreboard, team, schedule, summary } = inputs ?? ({} as BillsInputs);
  const out = emptyResponse(nowMs);
  const pick = findBufEvent(scoreboard, nowMs);

  if (!pick) {
    // Bye week / no game on this scoreboard: still show the next game and our record.
    const next = findNextGame(team, schedule, null);
    out.buf.rec = teamRecord(team);
    out.next = nextOut(next);
    if (next) {
      out.opp.abbr = next.oppAbbr;
      out.opp.name = next.oppName;
      out.home = next.home;
    }
    return { bills: out, gid: "", start: 0, nextGid: gidOf(next?.id ?? ""), nextHome: next?.home ?? false };
  }

  const { event, buf, opp } = pick;
  const comp = competitionOf(event);
  const status = statusOf(event);
  const state: GameState = stateOf(status);
  const bufId = str(buf?.id) || BUF_ID;
  const oppId = str(opp?.id);
  const gameId = str(event?.id) || str(comp.id);
  const situation: Json = comp.situation ?? null;
  const half = state === "in" && isHalftime(status);

  out.state = state;
  out.home = buf?.homeAway === "home";
  out.buf.score = num(buf?.score);
  out.buf.rec = recordOf(buf) || teamRecord(team);
  out.opp.abbr = str(opp?.team?.abbreviation).toUpperCase();
  out.opp.name = oppName(opp?.team);
  out.opp.score = num(opp?.score);
  Object.assign(out.opp, opponentColors(opp?.team?.color, opp?.team?.alternateColor));

  // Timeouts: from situation when live; otherwise 3 before/at the start of a game, 0 once over.
  const defaultTo = state === "post" ? 0 : 3;
  const toFor = (c: Json) => num(situation?.[c?.homeAway === "home" ? "homeTimeouts" : "awayTimeouts"], defaultTo);
  out.buf.to = toFor(buf);
  out.opp.to = toFor(opp);

  // Quarter / clock
  if (state === "post") out.q = "FINAL";
  else if (state === "in") {
    const period = num(status?.period, 1);
    out.q = half ? "HALF" : period >= 5 ? "OT" : `Q${Math.max(1, Math.floor(period))}`;
    out.clock = half ? "" : str(status?.displayClock);
  }

  // Situation (live only; absent otherwise)
  if (state === "in" && situation) {
    const poss = str(situation.possession?.id ?? situation.possession);
    out.poss = poss && poss === bufId ? "BUF" : poss && poss === oppId ? "OPP" : null;
    out.dd = str(situation.shortDownDistanceText).toUpperCase().slice(0, 10);
    out.spot = str(situation.possessionText).toUpperCase().slice(0, 6);
    out.redzone =
      situation.isRedZone === true &&
      out.poss === "BUF" &&
      !redZoneOver(situation, out.opp.abbr, summaryUsable(summary) ? summary : undefined, gameId);
  }
  if (state === "in" && !half) {
    const brk = breakOf(latestPlay(situation, summary, gameId));
    if (brk) out.brk = brk;
  }

  // Next game
  const current = parseGame(event);
  const nextGame = state === "pre" && current ? current : findNextGame(team, schedule, gameId);
  out.next = nextOut(nextGame);

  // Poll interval
  if (state === "in") out.poll = POLL.in;
  else if (state === "post") out.poll = POLL.post;
  else {
    const kick = current?.kickoffMs;
    out.poll = kick !== undefined && kick - nowMs <= 3 * HOUR_MS ? POLL.preSoon : POLL.pre;
  }

  // Event; post: the end time, and a win's WIN id by time since the end (SPEC §7.2 replays)
  if (state === "post") {
    // A postponed / canceled game is "post" too, but never played: no end time (the board would hold it).
    const unplayed = /POSTPONED|CANCEL|FORFEIT/i.test(str(status?.type?.name));
    const endS = unplayed ? undefined : billsEndS(summary, gameId, current?.kickoffMs, nowMs);
    if (endS !== undefined) out.endTs = endS;
    if (out.buf.score > out.opp.score) {
      const id = winEventId(gameId, endS, Math.floor(nowMs / 1000));
      if (id) out.event = { id, type: "WIN" };
    }
    out.poll = postPoll(out.event, endS, out.poll);
  } else if (state === "in") {
    out.event = summaryUsable(summary)
      ? eventFromSummary(summary, gameId, bufId, nowMs)
      : eventFromLastPlay(situation, bufId);
  }

  return {
    bills: out,
    gid: gidOf(gameId),
    start: current ? Math.floor(current.kickoffMs / 1000) : 0,
    nextGid: gidOf(nextGame?.id ?? ""),
    nextHome: nextGame?.home ?? false,
  };
}
