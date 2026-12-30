/** Per-team block cache: fresh copy (short TTL) plus a 7-day last-good copy, each in isolate memory
 * and the Cache API (same two-layer pattern as cache.ts; memory covers workers.dev where the Cache API is a no-op). */
export const LAST_GOOD_TTL_S = 7 * 24 * 3600;
/** Upper bound on `poll` for a block served stale (R7). */
export const STALE_MAX_POLL_S = 300;
/** `key` is a /board team key, or `v2-<team id>` for /v2 (never the same copy). */
export const freshKey = (key: string): string => `https://relay.internal/board-${key}`;
export const lastGoodKey = (key: string): string => `https://relay.internal/board-${key}-last-good`;

interface Mem {
  fresh: { body: string; expiresMs: number } | null;
  lastGood: string | null;
}
const memory = new Map<string, Mem>();
function memFor(key: string): Mem {
  let m = memory.get(key);
  if (!m) memory.set(key, (m = { fresh: null, lastGood: null }));
  return m;
}

/** Test hook: expire the in-memory fresh copies (as if the TTL passed). */
export function _expireBlockFresh(): void {
  for (const m of memory.values()) m.fresh = null;
}
/** Test hook: reset all in-memory state. */
export function _resetBlockMemory(): void {
  memory.clear();
}

function cacheable(body: string, ttlS: number): Response {
  return new Response(body, { headers: { "content-type": "application/json", "cache-control": `max-age=${ttlS}` } });
}

function parseBlock<T>(s: string): T | null {
  try {
    const x = JSON.parse(s) as unknown;
    return x && typeof x === "object" ? (x as T) : null;
  } catch {
    return null;
  }
}

async function readCache<T>(cache: Cache, url: string): Promise<T | null> {
  try {
    const hit = await cache.match(url);
    if (!hit) return null;
    const x = (await hit.json()) as unknown;
    return x && typeof x === "object" ? (x as T) : null;
  } catch {
    return null;
  }
}

async function writeCache(cache: Cache, puts: [string, string, number][]): Promise<void> {
  try {
    await Promise.all(puts.map(([url, body, ttl]) => cache.put(url, cacheable(body, ttl))));
  } catch (err) {
    console.warn("blocks: cache put failed:", err instanceof Error ? err.message : err);
  }
}

function withDeadline<T>(p: Promise<T>, ms: number): Promise<T> {
  let timer: ReturnType<typeof setTimeout>;
  const timeout = new Promise<never>((_, reject) => {
    timer = setTimeout(() => reject(new Error(`block deadline ${ms}ms exceeded`)), ms);
  });
  return Promise.race([p, timeout]).finally(() => clearTimeout(timer));
}

/**
 * Fresh hit -> that. Else build under a deadline and store as fresh + last-good. On throw/timeout:
 * last-good with stale:true and poll <= 300, else empty() with stale:true. Never throws.
 */
export async function getBlock<T>(
  key: string,
  freshTtlS: number,
  build: () => Promise<T>,
  empty: () => T,
  deadlineMs = 3000,
): Promise<T> {
  const nowMs = Date.now();
  const m = memFor(key);
  if (m.fresh && m.fresh.expiresMs > nowMs) {
    const hit = parseBlock<T>(m.fresh.body);
    if (hit) return hit;
  }
  const cache = caches.default;
  const cached = await readCache<T>(cache, freshKey(key));
  if (cached) return cached;

  try {
    const block = await withDeadline(build(), deadlineMs);
    const body = JSON.stringify(block);
    m.fresh = { body, expiresMs: nowMs + freshTtlS * 1000 };
    m.lastGood = body;
    await writeCache(cache, [
      [freshKey(key), body, freshTtlS],
      [lastGoodKey(key), body, LAST_GOOD_TTL_S],
    ]);
    return block;
  } catch (err) {
    console.warn(`block ${key}: build failed, serving stale:`, err instanceof Error ? err.message : err);
    let last: T | null = m.lastGood ? parseBlock<T>(m.lastGood) : null;
    if (!last) last = await readCache<T>(cache, lastGoodKey(key));
    const base = (last ?? empty()) as T & { poll?: unknown };
    // R7: a stale block asks the board back within 5 min, whatever the last-good poll said (SPEC §7.4).
    const poll = typeof base.poll === "number" ? Math.min(base.poll, STALE_MAX_POLL_S) : base.poll;
    const stale = { ...base, poll, stale: true } as T;
    // Hold the stale block briefly so a flapping upstream is not hammered by every board.
    const body = JSON.stringify(stale);
    m.fresh = { body, expiresMs: nowMs + freshTtlS * 1000 };
    await writeCache(cache, [[freshKey(key), body, freshTtlS]]);
    return stale;
  }
}
