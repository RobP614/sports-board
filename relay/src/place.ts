/** Open-Meteo geocoding reply -> the town for a US ZIP code. */
import { SourceError, isObj } from "./http";

export interface Place {
  name: string;
  lat: number;
  lon: number;
}

export const NAME_MAX = 40;

const STATES: Record<string, string> = Object.fromEntries(
  (
    "Alabama:AL,Alaska:AK,Arizona:AZ,Arkansas:AR,California:CA,Colorado:CO,Connecticut:CT,Delaware:DE,Florida:FL," +
    "Georgia:GA,Hawaii:HI,Idaho:ID,Illinois:IL,Indiana:IN,Iowa:IA,Kansas:KS,Kentucky:KY,Louisiana:LA,Maine:ME," +
    "Maryland:MD,Massachusetts:MA,Michigan:MI,Minnesota:MN,Mississippi:MS,Missouri:MO,Montana:MT,Nebraska:NE," +
    "Nevada:NV,New Hampshire:NH,New Jersey:NJ,New Mexico:NM,New York:NY,North Carolina:NC,North Dakota:ND,Ohio:OH," +
    "Oklahoma:OK,Oregon:OR,Pennsylvania:PA,Rhode Island:RI,South Carolina:SC,South Dakota:SD,Tennessee:TN,Texas:TX," +
    "Utah:UT,Vermont:VT,Virginia:VA,Washington:WA,West Virginia:WV,Wisconsin:WI,Wyoming:WY,District of Columbia:DC," +
    "Puerto Rico:PR,Guam:GU,Virgin Islands:VI,U.S. Virgin Islands:VI,American Samoa:AS,Northern Mariana Islands:MP"
  )
    .split(",")
    .map((pair) => pair.split(":")),
);

/** Letters NFD does not take apart. The Hawaiian okina and anything else unknown is dropped. */
const FOLD: Record<string, string> = { "’": "'", "‘": "'", "–": "-", "ø": "o", "Ø": "O", "ł": "l", "Ł": "L", "ß": "ss", "æ": "ae", "Æ": "AE" };

/** Printable ASCII only. */
export function asciiName(s: string): string {
  return s
    .normalize("NFD")
    .replace(/[^\x20-\x7e]/g, (ch) => FOLD[ch] ?? "")
    .replace(/\s+/g, " ")
    .trim();
}

function coord(x: unknown, max: number): number {
  if (typeof x !== "number" || !(Math.abs(x) <= max)) throw new SourceError("unexpected shape");
  return Math.round(x * 100) / 100 + 0; // + 0 turns -0 into 0
}

/** null = no town has this ZIP. Throws SourceError on a reply that is not a geocoding answer. */
export function mapPlace(raw: unknown, zip: string): Place | null {
  // An empty answer has no `results` key at all, only the timing field.
  if (!isObj(raw) || (raw.results === undefined && typeof raw.generationtime_ms !== "number")) throw new SourceError("unexpected shape");
  const results = raw.results ?? [];
  if (!Array.isArray(results) || !results.every(isObj)) throw new SourceError("unexpected shape");

  const us = results.filter((r) => r.country_code === "US" && (!Array.isArray(r.postcodes) || r.postcodes.includes(zip)));
  // A town that lists the ZIP, before a park or landmark with it, before a result with no list.
  const rank = (r: Record<string, unknown>) =>
    (Array.isArray(r.postcodes) ? 2 : 0) + (String(r.feature_code).startsWith("PPL") ? 1 : 0);
  const best = us.sort((a, b) => rank(b) - rank(a))[0];
  if (!best) return null;

  let town = typeof best.name === "string" ? asciiName(best.name) : "";
  if (!town) throw new SourceError("unexpected shape");
  const state = typeof best.admin1 === "string" ? STATES[best.admin1] : undefined;
  if (state === "DC") town = town.replace(/ D\.C\.$/, ""); // the source says "Washington D.C."
  const tail = state ? `, ${state}` : "";
  return { name: town.slice(0, NAME_MAX - tail.length).trimEnd() + tail, lat: coord(best.latitude, 90), lon: coord(best.longitude, 180) };
}
