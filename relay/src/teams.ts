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

/** Keyed by the AHL (HockeyTech) team code. Shared-affiliate clubs reuse NHL colours. */
export const AHL_TEAMS: Record<string, TeamColors> = {
  ABB: { color: "00205B", alt: "00843D" }, // Canucks colours
  BAK: { color: "F47A38", alt: "041E42" }, // Oilers colours (orange/blue)
  BEL: { color: "C52032", alt: "000000" }, // Senators colours
  CGY: { color: "D2001C", alt: "FAAF19" }, // Flames colours
  CHI: { color: "00573F", alt: "FFB81C" }, // UNSURE: Wolves green/gold, approximate
  CLE: { color: "041E42", alt: "C8102E" }, // UNSURE: Monsters navy/red, approximate
  CLT: { color: "CC0000", alt: "000000" }, // UNSURE: Checkers red/black, approximate
  COL: { color: "236192", alt: "6F263D" }, // Avalanche colours
  CV: { color: "00A3E0", alt: "E31937" }, // UNSURE: Firebirds blue/red, approximate
  GR: { color: "CE1126", alt: "FFFFFF" }, // Red Wings colours
  HAM: { color: "00205B", alt: "FFB81C" }, // UNSURE: new Hammers franchise, guessed navy/gold
  HER: { color: "4B2E19", alt: "FFFFFF" }, // UNSURE: Bears brown/white, approximate
  HFD: { color: "0038A8", alt: "CE1126" }, // Rangers colours
  HSK: { color: "B4975A", alt: "333F42" }, // Golden Knights colours
  IA: { color: "154734", alt: "A6192E" }, // Wild colours
  LAV: { color: "0038A8", alt: "CE1126" }, // UNSURE: Rocket blue/red, approximate
  LV: { color: "F74902", alt: "000000" }, // Flyers colours
  MB: { color: "041E42", alt: "6CACE4" }, // UNSURE: Moose navy/light blue, approximate
  MIL: { color: "041E42", alt: "FFB81C" }, // Predators colours
  ONT: { color: "A2AAAD", alt: "111111" }, // UNSURE: Kings colours, approximate
  PRO: { color: "FFB81C", alt: "000000" }, // Bruins colours
  RFD: { color: "CF0A2C", alt: "000000" }, // Blackhawks colours
  ROC: { color: "002D72", alt: "FFB81C" }, // UNSURE: Amerks blue/gold, approximate
  SD: { color: "F47A38", alt: "041E42" }, // UNSURE: Gulls orange/navy, approximate
  SJ: { color: "006D75", alt: "000000" }, // Sharks colours
  SPR: { color: "C8102E", alt: "041E42" }, // UNSURE: Thunderbirds red/navy (Panthers colours), approximate
  SYR: { color: "002868", alt: "C8102E" }, // UNSURE: Crunch blue/red, approximate
  TEX: { color: "006847", alt: "8F8F8C" }, // Stars colours
  TOR: { color: "00205B", alt: "FFFFFF" }, // Maple Leafs colours
  TUC: { color: "8C2633", alt: "E2D6B5" }, // UNSURE: Roadrunners red/sand, approximate
  UTC: { color: "00205B", alt: "C8102E" }, // UNSURE: Comets blue/red, approximate
  WBS: { color: "000000", alt: "FCB514" }, // Penguins colours
};

/** HockeyTech team id -> AHL code. */
export const AHL_IDS: Record<string, string> = {
  "307": "HFD",
  "309": "PRO",
  "313": "LV",
  "316": "WBS",
  "319": "HER",
  "321": "MB",
  "323": "ROC",
  "324": "SYR",
  "327": "MIL",
  "328": "GR",
  "330": "CHI",
  "335": "TOR",
  "372": "RFD",
  "373": "CLE",
  "380": "TEX",
  "384": "CLT",
  "389": "IA",
  "390": "UTC",
  "402": "BAK",
  "403": "ONT",
  "404": "SD",
  "405": "SJ",
  "411": "SPR",
  "412": "TUC",
  "413": "BEL",
  "415": "LAV",
  "419": "COL",
  "437": "HSK",
  "440": "ABB",
  "444": "CGY",
  "445": "CV",
  "457": "HAM",
};

/** Full team name (as amerks.com writes it, e.g. in img alt) -> AHL code. From HockeyTech teams.json (city + nickname), 2026-12-05. */
export const AHL_NAMES: Record<string, string> = {
  "Abbotsford Canucks": "ABB",
  "Bakersfield Condors": "BAK",
  "Belleville Senators": "BEL",
  "Calgary Wranglers": "CGY",
  "Charlotte Checkers": "CLT",
  "Chicago Wolves": "CHI",
  "Cleveland Monsters": "CLE",
  "Coachella Valley Firebirds": "CV",
  "Colorado Eagles": "COL",
  "Grand Rapids Griffins": "GR",
  "Hamilton Hammers": "HAM",
  "Hartford Wolf Pack": "HFD",
  "Henderson Silver Knights": "HSK",
  "Hershey Bears": "HER",
  "Iowa Wild": "IA",
  "Laval Rocket": "LAV",
  "Lehigh Valley Phantoms": "LV",
  "Manitoba Moose": "MB",
  "Milwaukee Admirals": "MIL",
  "Ontario Reign": "ONT",
  "Providence Bruins": "PRO",
  "Rochester Americans": "ROC",
  "Rockford IceHogs": "RFD",
  "San Diego Gulls": "SD",
  "San Jose Barracuda": "SJ",
  "Springfield Thunderbirds": "SPR",
  "Syracuse Crunch": "SYR",
  "Texas Stars": "TEX",
  "Toronto Marlies": "TOR",
  "Tucson Roadrunners": "TUC",
  "Utica Comets": "UTC",
  "Wilkes-Barre/Scranton Penguins": "WBS",
};

/** LED-tuned opponent header background (hex, no '#'); gray for unknown teams. */
export function oppBg(league: "nhl" | "ahl", abbr: string): string {
  const table = league === "nhl" ? NHL_TEAMS : AHL_TEAMS;
  const t = Object.prototype.hasOwnProperty.call(table, abbr) ? table[abbr] : undefined;
  return t ? opponentColors(t.color, t.alt).bg : DEFAULT_OPP_COLORS.bg;
}
