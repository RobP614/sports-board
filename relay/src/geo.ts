/** Coordinates: validated, then rounded to 2 decimals (about 1 km) for cache hits and privacy. */

const NUM_RE = /^-?\d{1,3}(\.\d+)?$/;

/** "40.7128" -> "40.71"; null unless a plain decimal within +-max. "-0.00" becomes "0.00". */
export function roundCoord(raw: string | null, max: number): string | null {
  if (raw === null || !NUM_RE.test(raw) || Math.abs(Number(raw)) > max) return null;
  const r = (Math.round(Number(raw) * 100) / 100).toFixed(2);
  return r === "-0.00" ? "0.00" : r;
}

export type LatLon = { lat: string; lon: string };

export function parseLatLon(sp: URLSearchParams): LatLon | null {
  const lat = roundCoord(sp.get("lat"), 90);
  const lon = roundCoord(sp.get("lon"), 180);
  return lat === null || lon === null ? null : { lat, lon };
}
