import { fetchInputs } from "./espn";
import { buildBills, emptyResponse } from "./map";
import type { BillsResponse } from "./types";
import { composeBoard, emptyHockey, type GameIds, type HockeyBlock } from "./board";
import { getBlock } from "./blocks";
import { fetchSabres } from "./nhl";
import { fetchSabresEspn } from "./espn_nhl";
import { fetchRoc } from "./ht";
import { fetchRocWeb } from "./web_roc";
import { buildV2 } from "./v2";
import { handleAlerts, handleLocal, handlePlace } from "./local";

type Env = Cloudflare.Env;

const CORS = { "access-control-allow-origin": "*" };

function json(data: unknown | string, status = 200, cacheControl = "max-age=5", source?: string): Response {
  const headers: Record<string, string> = { "content-type": "application/json", "cache-control": cacheControl, ...CORS };
  if (source) headers["x-relay-cache"] = source; // /firmware: channels|fallback
  return new Response(typeof data === "string" ? data : JSON.stringify(data), { status, headers });
}

const BILLS_FRESH_TTL_S = 1; // ESPN itself serves max-age 3 (scoreboard) / 7 (summary): lower gains nothing
const SABRES_FRESH_TTL_S = 8; // NHL landing TTL (SPEC §7.3)
const ROC_FRESH_TTL_S = 20; // HockeyTech live-away clock TTL (SPEC §7.3)
/** HockeyTech's share of the 3 s block deadline; amerks.com gets 1.3 s after it (fix round 1, option a). */
const ROC_HT_BUDGET_MS = 1600;

/** NHL API, else the ESPN scoreboard (SPEC §7.4). If both fail the error propagates and getBlock serves last-good. */
async function buildSabres(nowS: number): Promise<HockeyBlock> {
  try {
    return await fetchSabres(nowS);
  } catch (err) {
    console.warn("sabres: NHL failed, trying ESPN:", err instanceof Error ? err.message : err);
    return fetchSabresEspn(nowS);
  }
}

/**
 * HockeyTech, else amerks.com (SPEC §7.4 Amerks ladder). fetchRoc's messages are key-free by contract; never log a
 * HockeyTech URL. If both fail the error propagates and getBlock serves last-good.
 */
async function buildRoc(nowS: number, env: Env, ids?: GameIds): Promise<HockeyBlock> {
  try {
    return await fetchRoc(nowS, env.HOCKEYTECH_KEY, ROC_HT_BUDGET_MS, ids);
  } catch (err) {
    console.warn("roc: HockeyTech failed, trying amerks.com:", err instanceof Error ? err.message : "unknown error");
    return fetchRocWeb(nowS, ids);
  }
}

async function handleBoard(url: URL, env: Env): Promise<Response> {
  if (url.searchParams.has("mock")) return handleMock(url, env);

  const nowMs = Date.now();
  const nowS = Math.floor(nowMs / 1000);
  // Blocks are fetched in parallel, each with its own deadline and last-good copy.
  const [bills, sabres, roc] = await Promise.all([
    getBlock<BillsResponse>(
      "bills",
      BILLS_FRESH_TTL_S,
      async () => buildBills(await fetchInputs(), nowMs),
      () => ({ ...emptyResponse(nowMs), poll: 60 }),
    ),
    getBlock<HockeyBlock>("sabres", SABRES_FRESH_TTL_S, () => buildSabres(nowS), () => ({ ...emptyHockey("nhl"), poll: 60 })), // failure fallback: retry soon (a genuine none keeps 21600)
    getBlock<HockeyBlock>("roc", ROC_FRESH_TTL_S, () => buildRoc(nowS, env), () => ({ ...emptyHockey("ht"), poll: 60 })),
  ]);
  return json(composeBoard({ bills, sabres, roc }, nowMs)); // always 200 for the board
}

/** The picked teams (SPEC §7.7); always 200. */
async function handleV2Board(url: URL, env: Env): Promise<Response> {
  if (url.searchParams.has("mock")) return handleV2Mock(url, env);
  return json(await buildV2(url.searchParams.get("teams"), Date.now(), (nowS, ids) => buildRoc(nowS, env, ids)));
}

/** The mock fixtures (~1 MB) load on the first mock request only, never at isolate start (per-request CPU on /board). */
async function handleMock(url: URL, env: Env): Promise<Response> {
  if (env.ALLOW_MOCK !== "true") return json({ error: "mock disabled" }, 404);
  const { composeMock } = await import("./mocks_board");
  const { status, body } = composeMock(url.searchParams);
  return json(body, status, "no-store"); // never touches the last-good cache
}

async function handleV2Mock(url: URL, env: Env): Promise<Response> {
  if (env.ALLOW_MOCK !== "true") return json({ error: "mock disabled" }, 404);
  const { composeMockV2 } = await import("./mocks_v2"); // on demand, as above
  const { status, body } = composeMockV2(url.searchParams);
  return json(body, status, "no-store");
}

interface FirmwareManifest {
  version: string;
  url: string;
  sha256: string;
  /** Owner's "update now" switch (SPEC §7.6): present only when exactly true. Older boards ignore it. */
  now?: true;
}

const SEMVER_RE = /^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(-[0-9A-Za-z-]+(\.[0-9A-Za-z-]+)*)?(\+[0-9A-Za-z.-]+)?$/;
const SHA256_RE = /^[0-9a-fA-F]{64}$/;
const MANIFEST_TIMEOUT_MS = 5000;

/** Manifest shape the board relies on: semver version, https github.com url, 64-hex sha256. null if invalid.
 *  `now` is passed through only when it is exactly `true`; any other value (and every other field) is dropped. */
function validManifest(x: unknown): FirmwareManifest | null {
  if (!x || typeof x !== "object") return null;
  const { version, url, sha256, now } = x as Record<string, unknown>;
  if (typeof version !== "string" || version.length > 64 || !SEMVER_RE.test(version)) return null;
  if (typeof sha256 !== "string" || !SHA256_RE.test(sha256)) return null;
  if (typeof url !== "string" || url.length > 299) return null;
  let u: URL;
  try {
    u = new URL(url);
  } catch {
    return null;
  }
  if (u.protocol !== "https:" || u.hostname !== "github.com") return null;
  return { version, url, sha256: sha256.toLowerCase(), ...(now === true ? { now: true as const } : {}) };
}

/** CI writes <channel>.json to the "channels" release; null on any failure or invalid body. */
async function fetchChannelManifest(channel: "beta" | "stable", env: Env): Promise<FirmwareManifest | null> {
  const ctrl = new AbortController();
  const timer = setTimeout(() => ctrl.abort(), MANIFEST_TIMEOUT_MS);
  try {
    const res = await fetch(`https://github.com/${env.FW_REPO}/releases/download/channels/${channel}.json`, {
      signal: ctrl.signal,
      redirect: "follow", // release assets 302 to a CDN host
      headers: { accept: "application/json" },
      cf: { cacheTtlByStatus: { "200-299": 60, "300-599": -1 }, cacheEverything: true }, // short: an "update now" flip reaches boards within ~2 min
    });
    if (!res.ok) return null;
    return validManifest(JSON.parse(await res.text()));
  } catch (err) {
    console.warn(`firmware ${channel}: channel manifest unavailable:`, err instanceof Error ? err.message : err);
    return null;
  } finally {
    clearTimeout(timer);
  }
}

/** Old behaviour: manifest built from the FW_* vars in wrangler.toml. */
function fallbackManifest(channel: "beta" | "stable", env: Env): FirmwareManifest {
  const version = channel === "beta" ? env.FW_BETA_VERSION : env.FW_STABLE_VERSION;
  const sha256 = channel === "beta" ? env.FW_BETA_SHA256 : env.FW_STABLE_SHA256;
  return { version, url: `https://github.com/${env.FW_REPO}/releases/download/v${version}/firmware.bin`, sha256 };
}

/** Never 5xx: the channels-release manifest when valid, else the vars-based one (which the board rejects if its sha is empty). */
async function handleFirmware(channel: "beta" | "stable", env: Env): Promise<Response> {
  const manifest = await fetchChannelManifest(channel, env);
  if (manifest) return json(manifest, 200, "max-age=60", "channels");
  return json(fallbackManifest(channel, env), 200, "max-age=60", "fallback");
}

export default {
  async fetch(request: Request, env: Env, ctx: ExecutionContext): Promise<Response> {
    if (request.method === "OPTIONS") {
      return new Response(null, { status: 204, headers: { ...CORS, "access-control-allow-methods": "GET, HEAD, OPTIONS" } });
    }
    if (request.method !== "GET" && request.method !== "HEAD") return json({ error: "method not allowed" }, 405);

    const url = new URL(request.url);
    const path = url.pathname.replace(/\/+$/, "") || "/";

    if (path === "/board") return handleBoard(url, env);
    if (path === "/v2/board") return handleV2Board(url, env);
    if (path === "/v2/place") return handlePlace(url, ctx);
    if (path === "/v2/local") return handleLocal(url, ctx);
    if (path === "/v2/alerts") return handleAlerts(url, ctx);

    const fw = /^\/firmware\/(beta|stable)\.json$/.exec(path);
    if (fw) return handleFirmware(fw[1] as "beta" | "stable", env);

    if (path === "/") {
      return json(
        { name: "sports-board-relay", endpoints: ["/v2/board?teams=<ids>", "/board", "/board?mock=1&bills=<case>&sabres=<case>&roc=<case>", "/v2/board?mock=1&teams=<ids>&cases=<cases>", "/v2/place?zip=<zip>", "/v2/local?lat=<lat>&lon=<lon>", "/v2/alerts?lat=<lat>&lon=<lon>", "/firmware/beta.json", "/firmware/stable.json"] },
        200,
        "max-age=300",
      );
    }
    return json({ error: "not found" }, 404);
  },
} satisfies ExportedHandler<Env>;
