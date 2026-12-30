/**
 * GET /v2/place, /v2/local and /v2/alerts. ZIPs and coordinates come from the internet, so unlike blocks.ts the memory is bounded
 * (oldest out), in front of the Cache API (a no-op on workers.dev). Nothing here may log a ZIP, coordinates,
 * alert ids or event names.
 */
import { alertsUrl, currentAlerts, mapAlerts, type Alert } from "./alerts";
import { parseLatLon, type LatLon } from "./geo";
import { SourceError, fetchSourceJson, isObj } from "./http";
import { mapPlace, type Place } from "./place";
import { currentDays, mapWx, wxUrl, type Wx } from "./wx";

export const MEM_MAX_KEYS = 200;
const PLACE_TTL_S = 7 * 24 * 3600;
const UNKNOWN_ZIP_TTL_S = 3600;
const WX_FRESH_S = 600;
const WX_LAST_GOOD_S = 2 * 3600;
const POLL_S = 900;
const RETRY_POLL_S = 300; // after a source failure
const ALERTS_FRESH_S = 60;
const ALERTS_LAST_GOOD_S = 600;
const ALERTS_POLL_S = 120;

interface PlaceEntry {
  expiresMs: number;
  place: Place | null; // null: no town has this ZIP
}

const places = new Map<string, PlaceEntry>();
const weather = new Map<string, Wx>();
/** Mapped alerts only (NWS replies carry large polygons), uncut: the limit applies when answering. */
interface Alerts {
  at: number;
  alerts: Alert[];
}
const alerts = new Map<string, Alerts>();

export const placeKey = (zip: string): string => `https://relay.internal/v2-place-${zip}`;
export const wxKey = (lat: string, lon: string): string => `https://relay.internal/v2-wx-${lat},${lon}`;
export const alertsKey = (lat: string, lon: string): string => `https://relay.internal/v2-alerts-${lat},${lon}`;

/** Test hooks. */
export function _resetLocalMemory(): void {
  places.clear();
  weather.clear();
  alerts.clear();
}
export function _alertsMemorySize(): number {
  return alerts.size;
}
export function _memorySizes() {
  return { wx: weather.size, place: places.size };
}

function remember<V>(map: Map<string, V>, key: string, value: V): void {
  map.delete(key);
  map.set(key, value);
  if (map.size > MEM_MAX_KEYS) map.delete(map.keys().next().value as string);
}

async function readCache<T>(key: string): Promise<T | null> {
  try {
    const x = (await (await caches.default.match(key))?.json()) as unknown;
    return isObj(x) ? (x as T) : null;
  } catch {
    return null;
  }
}

function writeCache(ctx: ExecutionContext, key: string, value: unknown, ttlS: number): void {
  const res = new Response(JSON.stringify(value), { headers: { "content-type": "application/json", "cache-control": `max-age=${ttlS}` } });
  ctx.waitUntil(caches.default.put(key, res).catch(() => undefined));
}

function logFailure(what: string, err: unknown): void {
  console.warn(`${what}: source failed: ${err instanceof SourceError ? err.message : "error"}`);
}

function reply(body: unknown, status = 200, maxAgeS = 0): Response {
  return new Response(JSON.stringify(body), {
    status,
    headers: {
      "content-type": "application/json",
      "cache-control": maxAgeS ? `max-age=${maxAgeS}` : "no-store",
      "access-control-allow-origin": "*",
    },
  });
}

async function findPlace(zip: string, ctx: ExecutionContext): Promise<PlaceEntry> {
  const key = placeKey(zip);
  const now = Date.now();
  const mem = places.get(key);
  if (mem && mem.expiresMs > now) return mem;
  const cached = await readCache<PlaceEntry>(key);
  if (cached && cached.expiresMs > now) {
    remember(places, key, cached);
    return cached;
  }
  const url = `https://geocoding-api.open-meteo.com/v1/search?name=${zip}&count=10&countryCode=US&language=en&format=json`;
  const place = mapPlace(await fetchSourceJson(url), zip);
  const ttlS = place ? PLACE_TTL_S : UNKNOWN_ZIP_TTL_S;
  const entry = { expiresMs: Date.now() + ttlS * 1000, place };
  remember(places, key, entry);
  writeCache(ctx, key, entry, ttlS);
  return entry;
}

export async function handlePlace(url: URL, ctx: ExecutionContext): Promise<Response> {
  const zip = url.searchParams.get("zip") ?? "";
  if (!/^\d{5}$/.test(zip)) return reply({ error: "zip must be 5 digits." }, 400);
  try {
    const { place } = await findPlace(zip, ctx);
    if (!place) return reply({ error: "No town found for that ZIP code." }, 404);
    return reply({ v: 1, zip, ...place }, 200, 3600);
  } catch (err) {
    logFailure("place", err);
    return reply({ error: "Could not look up that ZIP code." }, 502);
  }
}

/** The newest usable copy of a source for a point, and whether the source just failed. */
async function findKept<T extends { at: number }>(
  what: string,
  map: Map<string, T>,
  key: string,
  freshS: number,
  lastGoodS: number,
  ctx: ExecutionContext,
  load: () => Promise<T>,
): Promise<{ value: T | null; failed: boolean }> {
  const age = (v: T) => Math.floor(Date.now() / 1000) - v.at;
  let kept = map.get(key) ?? null;
  if (kept && age(kept) < freshS) return { value: kept, failed: false };
  const cached = await readCache<T>(key);
  if (cached && (!kept || cached.at > kept.at)) {
    remember(map, key, cached);
    kept = cached;
    if (age(kept) < freshS) return { value: kept, failed: false };
  }
  try {
    const value = await load();
    remember(map, key, value);
    writeCache(ctx, key, value, lastGoodS);
    return { value, failed: false };
  } catch (err) {
    logFailure(what, err);
    return { value: kept && age(kept) <= lastGoodS ? kept : null, failed: true };
  }
}

/** Always 200 for good coordinates; `wx` is null when there is nothing recent enough. */
export async function handleLocal(url: URL, ctx: ExecutionContext): Promise<Response> {
  const q = parseLatLon(url.searchParams);
  if (!q) return reply({ error: "lat and lon must be decimal degrees." }, 400);
  const { value: wx, failed } = await findKept("wx", weather, wxKey(q.lat, q.lon), WX_FRESH_S, WX_LAST_GOOD_S, ctx, async () =>
    mapWx(await fetchSourceJson(wxUrl(q)), Math.floor(Date.now() / 1000)),
  );
  const ts = Math.floor(Date.now() / 1000);
  const daily = wx && currentDays(wx, ts);
  return reply(
    { v: 1, ts, poll: failed ? RETRY_POLL_S : POLL_S, wx: wx && daily ? { at: wx.at, cur: wx.cur, daily } : null },
    200,
    60,
  );
}

/** NWS has no alerts outside its coverage, and says so with a 400. */
const outOfBounds = (body: string) => (/out of bounds/i.test(body) ? { features: [] } : undefined);

/** Always 200 for good coordinates; `alerts` is null (and `at` 0) when nothing is known. */
export async function handleAlerts(url: URL, ctx: ExecutionContext): Promise<Response> {
  const q = parseLatLon(url.searchParams);
  if (!q) return reply({ error: "lat and lon must be decimal degrees." }, 400);
  const { value } = await findKept("alerts", alerts, alertsKey(q.lat, q.lon), ALERTS_FRESH_S, ALERTS_LAST_GOOD_S, ctx, async () => {
    const raw = await fetchSourceJson(alertsUrl(q), outOfBounds);
    const at = Math.floor(Date.now() / 1000);
    return { at, alerts: mapAlerts(raw, at) };
  });
  const ts = Math.floor(Date.now() / 1000);
  return reply(
    { v: 1, ts, poll: ALERTS_POLL_S, at: value?.at ?? 0, alerts: value && currentAlerts(value.alerts, ts) },
    200,
    60,
  );
}
