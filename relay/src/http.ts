/** Headers for every upstream NHL/ESPN-NHL fetch. api-web.nhle.com answers 429 to requests with no User-Agent, and Workers send none by default. */
export const UPSTREAM_HEADERS = {
  "User-Agent": "Mozilla/5.0 (compatible; sports-board-relay/0.1)",
  Accept: "application/json",
};

/** A source failure. The message is a fixed phrase, safe to log: never a URL (it can carry a ZIP or coordinates). */
export class SourceError extends Error {}

/** For /v2/place, /v2/local and /v2/alerts: the board gives up after 4 s. Covers the body read. */
export const SOURCE_TIMEOUT_MS = 2500;

/** `on400` may turn a 400 body into an answer (NWS says "out of bounds" that way); undefined = a failure. */
export async function fetchSourceJson(url: string, on400?: (body: string) => unknown): Promise<unknown> {
  const ctrl = new AbortController();
  const timer = setTimeout(() => ctrl.abort(), SOURCE_TIMEOUT_MS);
  try {
    const res = await fetch(url, { signal: ctrl.signal, headers: UPSTREAM_HEADERS });
    if (!res.ok) {
      const answer = res.status === 400 ? on400?.(await res.text()) : undefined;
      if (answer !== undefined) return answer;
      throw new SourceError(`HTTP ${res.status}`);
    }
    return JSON.parse(await res.text()) as unknown;
  } catch (err) {
    if (err instanceof SourceError) throw err;
    if (ctrl.signal.aborted) throw new SourceError("timeout");
    throw new SourceError(err instanceof SyntaxError ? "bad JSON" : "fetch failed");
  } finally {
    clearTimeout(timer);
  }
}

export function isObj(x: unknown): x is Record<string, unknown> {
  return typeof x === "object" && x !== null && !Array.isArray(x);
}
