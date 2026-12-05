/** Team color tables (primary/secondary brand hex, uppercase, no '#'). No logos, colors only. */
import { DEFAULT_OPP_COLORS, opponentColors } from "./colors";

type TeamColors = { color: string; alt: string };

/** Keyed by the NHL API `abbrev`. */
export const NHL_TEAMS: Record<string, TeamColors> = {
  ANA: { color: "F47A38", alt: "B9975B" },
  BOS: { color: "FFB81C", alt: "000000" },
  BUF: { color: "002654", alt: "FCB514" },
  CAR: { color: "CC0000", alt: "000000" },
  CBJ: { color: "002654", alt: "CE1126" },
  CGY: { color: "D2001C", alt: "FAAF19" },
  CHI: { color: "CF0A2C", alt: "000000" },
  COL: { color: "6F263D", alt: "236192" },
  DAL: { color: "006847", alt: "8F8F8C" },
  DET: { color: "CE1126", alt: "FFFFFF" },
  EDM: { color: "FF4C00", alt: "041E42" },
  FLA: { color: "C8102E", alt: "041E42" },
  LAK: { color: "A2AAAD", alt: "111111" },
  MIN: { color: "154734", alt: "A6192E" },
  MTL: { color: "AF1E2D", alt: "192168" },
  NJD: { color: "CE1126", alt: "000000" },
  NSH: { color: "FFB81C", alt: "041E42" },
  NYI: { color: "00539B", alt: "F47D30" },
  NYR: { color: "0038A8", alt: "CE1126" },
  OTT: { color: "C52032", alt: "C2912C" },
  PHI: { color: "F74902", alt: "000000" },
  PIT: { color: "FCB514", alt: "000000" },
  SEA: { color: "99D9D9", alt: "001628" },
  SJS: { color: "006D75", alt: "000000" },
  STL: { color: "002F87", alt: "FCB514" },
  TBL: { color: "002868", alt: "FFFFFF" },
  TOR: { color: "00205B", alt: "FFFFFF" },
  UTA: { color: "71AFE5", alt: "090909" },
  VAN: { color: "00205B", alt: "00843D" },
  VGK: { color: "B4975A", alt: "333F42" },
  WPG: { color: "041E42", alt: "004C97" },
  WSH: { color: "C8102E", alt: "041E42" },
};

/** Keyed by the AHL abbreviation; filled from the HockeyTech capture in Phase 2. */
export const AHL_TEAMS: Record<string, TeamColors> = {};

/** LED-tuned opponent header background (hex, no '#'); gray for unknown teams. */
export function oppBg(league: "nhl" | "ahl", abbr: string): string {
  const table = league === "nhl" ? NHL_TEAMS : AHL_TEAMS;
  const t = Object.prototype.hasOwnProperty.call(table, abbr) ? table[abbr] : undefined;
  return t ? opponentColors(t.color, t.alt).bg : DEFAULT_OPP_COLORS.bg;
}
