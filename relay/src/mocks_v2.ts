/**
 * GET /v2/board?mock=1&teams=<ids>&cases=<cases> (dev only; see ALLOW_MOCK): one case per team, in the same order. The
 * cases are /board's: the Bills cases for nfl.buf, the Sabres cases for any NHL team, the Amerks cases for ahl.roc, each
 * mapped and composed by the code of the live blocks.
 */
import { emptyHockey, type GameIds } from "./board";
import { keepUntil6Hawaii } from "./final";
import { teamById, type CatalogTeam } from "./gen/catalog";
import { buildBillsGame, emptyResponse } from "./map";
import { MOCKS } from "./mocks";
import { BILLS_NONE, LIVE_NOW, NHL_CASES, ROC_CASES, VALID, pick, type NhlCase } from "./mocks_board";
import { SABRES, mapNhl, type HockeyGame, type NhlTeam } from "./nhl";
import { MAX_TEAMS, composeV2, hasSource, hockeyTeam, nflTeam, type V2Team } from "./v2";

/** Case names by league. */
const V2_VALID = { nfl: VALID.bills, nhl: VALID.sabres, ahl: VALID.roc };

const EMPTY_POLL_S = 60;
const noIds = (): GameIds => ({ gid: "", start: 0, nextGid: "" });

interface MockTeam {
  block: V2Team;
  /** The case's own clock, epoch seconds; 0 for "none". */
  nowS: number;
}

/**
 * The fixtures are Buffalo's games. Buffalo and the opponent of the fixture's game see that game (so two picked teams in
 * one game can be shown: `nhl.buf` and `nhl.sea` both "live"); any other team stands in for Buffalo in a game of its own.
 */
function nhlGame(team: NhlTeam, c: NhlCase): HockeyGame {
  const map = (t: NhlTeam): HockeyGame => mapNhl(t, structuredClone(c.schedule), c.landing, c.standings, c.nowS, keepUntil6Hawaii);
  const buf = map(SABRES);
  if (team.nhl === SABRES.nhl) return buf;
  if (team.nhl === buf.block.opp.abbr) return map(team);
  const own = (gid: string): string => (gid ? `${gid}-${team.nhl}` : "");
  return { ...buf, gid: own(buf.gid), nextGid: own(buf.nextGid) };
}

/** null = no such case for this team's league. */
function mockTeam(team: CatalogTeam, name: string): MockTeam | null {
  const { id } = team;
  if (team.league === "nfl") {
    if (name === BILLS_NONE) {
      const bills = { ...emptyResponse(LIVE_NOW * 1000), poll: EMPTY_POLL_S };
      return { block: nflTeam(id, { ...noIds(), nextHome: false, bills }), nowS: 0 };
    }
    const c = pick(MOCKS, name);
    if (!c) return null;
    const nowMs = Date.parse(c.now);
    return { block: nflTeam(id, buildBillsGame(c, nowMs)), nowS: Math.floor(nowMs / 1000) };
  }
  if (team.league === "nhl") {
    const make = pick(NHL_CASES, name);
    if (!make) return null;
    const c = make();
    if (!c) return { block: hockeyTeam(id, "nhl", emptyHockey("nhl"), noIds()), nowS: 0 };
    const game = nhlGame(team, c);
    return { block: hockeyTeam(id, "nhl", game.block, game), nowS: c.nowS };
  }
  const c = pick(ROC_CASES, name);
  if (!c) return null;
  const ids = noIds();
  const block = c.block(ids);
  return { block: hockeyTeam(id, "ahl", block, ids), nowS: c.nowS };
}

const list = (raw: string | null): string[] => (raw ? raw.split(",").map((x) => x.trim().toLowerCase()) : []);
const bad = (error: string) => ({ status: 400, body: { error, valid: V2_VALID } });

/** Never throws for bad input: returns status 400 with the valid names. A team without a case gets "none". */
export function composeMockV2(params: URLSearchParams): { status: number; body: unknown } {
  const ids = list(params.get("teams"));
  const cases = list(params.get("cases"));
  if (ids.length > MAX_TEAMS || cases.length > ids.length || new Set(ids).size !== ids.length) return bad("bad team list");
  const teams: MockTeam[] = [];
  for (const [i, id] of ids.entries()) {
    const team = teamById(id);
    if (!team || !hasSource(team)) return bad("unknown team");
    const mock = mockTeam(team, cases[i] || "none");
    if (!mock) return bad("unknown mock case");
    teams.push(mock);
  }
  // Time base: the Bills case's own clock when given (as /board), else the first case's, else the live-game instant.
  const nfl = teams.find((t) => t.block.league === "nfl" && t.nowS);
  const nowS = (nfl ?? teams.find((t) => t.nowS))?.nowS ?? LIVE_NOW;
  return { status: 200, body: composeV2(teams.map((t) => t.block), nowS * 1000) };
}
