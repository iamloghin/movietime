// Read-only torbox-fallback Stremio addon helpers.
// Only lists files already present in the user's own TorBox account and requests
// playback links for those existing files. It never adds, searches, or creates downloads.
import { findProfile, newId, nowIso, pluginsFor } from "./db";
import type { Database, Plugin, Profile } from "./types";
import {
  humanSize,
  isJunkFile,
  isVideoFile,
  matchMovie,
  matchSeries,
  resolutionLabel,
  resolutionRank,
} from "./torbox-match";

export const PUBLIC_BASE_URL = "https://movietime-sync.vercel.app";
export const TORBOX_ADDON_ID = "app.movietime.torbox-fallback";
export const TORBOX_ADDON_NAME = "torbox-fallback";
const TORBOX_API = "https://api.torbox.app/v1/api";
const TORBOX_TIMEOUT_MS = 9000;
const CINEMETA_TIMEOUT_MS = 5000;
const MAX_STREAMS = 25;

export type TorboxKind = "torrent" | "webdl" | "usenet";

export const addonCorsHeaders: Record<string, string> = {
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Methods": "GET, HEAD, OPTIONS",
  "Access-Control-Allow-Headers": "*",
  "Access-Control-Max-Age": "86400",
};

export function addonJson(data: unknown, status = 200): Response {
  return new Response(JSON.stringify(data), {
    status,
    headers: { ...addonCorsHeaders, "Content-Type": "application/json; charset=utf-8", "Cache-Control": "no-store, max-age=0" },
  });
}

export function addonOptions(): Response {
  return new Response(null, { status: 204, headers: addonCorsHeaders });
}

export function torboxManifest(): Record<string, unknown> {
  return {
    id: TORBOX_ADDON_ID,
    version: "1.0.0",
    name: TORBOX_ADDON_NAME,
    description: "Last-resort fallback that checks only files already stored in your personal TorBox account.",
    resources: ["stream"],
    types: ["movie", "series"],
    idPrefixes: ["tt", "tmdb:"],
    catalogs: [],
  };
}

export function manifestUrlFor(token: string): string {
  return PUBLIC_BASE_URL + "/api/addons/torbox-fallback/" + encodeURIComponent(token) + "/manifest.json";
}

export function newAddonToken(): string {
  const bytes = crypto.getRandomValues(new Uint8Array(24));
  return Array.from(bytes, (b) => b.toString(16).padStart(2, "0")).join("");
}

export function isTorboxFallbackPlugin(plugin: Plugin): boolean {
  if (plugin.name === TORBOX_ADDON_NAME) return true;
  if (plugin.manifest && plugin.manifest.id === TORBOX_ADDON_ID) return true;
  return /\/api\/addons\/torbox-fallback\//.test(plugin.manifest_url || "");
}

export function findProfileByAddonToken(db: Database, token: string): Profile | undefined {
  const clean = (token || "").trim();
  if (!/^[a-f0-9]{32,96}$/i.test(clean)) return undefined;
  return db.profiles.find((p) => p.torbox_addon_token && p.torbox_addon_token === clean);
}

export function torboxStatus(db: Database, profile: Profile) {
  const key = profile.torbox_api_key || "";
  const plugins = pluginsFor(db, profile.user_profile_id);
  const enabled = plugins.some((p) => isTorboxFallbackPlugin(p) && p.enabled);
  return {
    has_torbox_api_key: key.length > 0,
    torbox_key_last4: key.length > 0 ? key.slice(-4) : null,
    torbox_addon_enabled: enabled,
    torbox_library_enabled: enabled && profile.torbox_library_enabled === true,
    trusted_redirect: enabled && !!profile.torbox_library_enabled && !!profile.torbox_redirect_secret,
    torbox_manifest_url: profile.torbox_addon_token && enabled ? manifestUrlFor(profile.torbox_addon_token) : null,
  };
}

/** Put (or move) the torbox-fallback plugin at the very end of the profile's plugin list. */
export function placeTorboxPluginLast(db: Database, profile: Profile): void {
  const token = profile.torbox_addon_token;
  if (!token) return;
  const url = manifestUrlFor(token);
  const at = nowIso();
  const mine = pluginsFor(db, profile.user_profile_id);
  const existing = mine.find((p) => isTorboxFallbackPlugin(p));
  const others = mine.filter((p) => !isTorboxFallbackPlugin(p));
  const ordered: Plugin[] = [
    ...others,
    {
      id: existing?.id ?? newId(),
      user_profile_id: profile.user_profile_id,
      manifest_url: url,
      manifest: torboxManifest(),
      name: TORBOX_ADDON_NAME,
      enabled: true,
      sort_order: others.length,
      created_at: existing?.created_at ?? at,
      updated_at: at,
    },
  ];
  db.plugins = db.plugins.filter((p) => p.user_profile_id.toUpperCase() !== profile.user_profile_id.toUpperCase());
  ordered.forEach((p, index) => db.plugins.push({ ...p, sort_order: index }));
  profile.updated_at = at;
}

export function removeTorboxPlugin(db: Database, profile: Profile): void {
  const mine = pluginsFor(db, profile.user_profile_id).filter((p) => !isTorboxFallbackPlugin(p));
  db.plugins = db.plugins.filter((p) => p.user_profile_id.toUpperCase() !== profile.user_profile_id.toUpperCase());
  mine.forEach((p, index) => db.plugins.push({ ...p, sort_order: index }));
  profile.updated_at = nowIso();
}

// ---------- TorBox API (read-only) ----------

export type TorboxFile = {
  id: number;
  name: string;
  short_name?: string | null;
  absolute_path?: string | null;
  size?: number | null;
  mimetype?: string | null;
  infected?: boolean | null;
};

export type TorboxItem = {
  kind: TorboxKind;
  id: number;
  name: string;
  ready: boolean;
  files: TorboxFile[];
};

async function fetchJson(url: string, init: RequestInit, timeoutMs: number): Promise<{ status: number; body: unknown } | null> {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), timeoutMs);
  try {
    // Follow redirects: Cinemeta answers 307 -> cinemeta-live.strem.io for some titles.
    const res = await fetch(url, { ...init, signal: controller.signal, cache: "no-store", redirect: "follow" });
    let body: unknown = null;
    try {
      body = await res.json();
    } catch {
      body = null;
    }
    return { status: res.status, body };
  } catch {
    return null;
  } finally {
    clearTimeout(timer);
  }
}

function sleep(ms: number): Promise<void> {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

/** fetchJson with one brief retry on transient failures (network/timeout, 429, 5xx). */
async function fetchJsonRetry(
  url: string,
  init: RequestInit,
  timeoutMs: number,
): Promise<{ status: number; body: unknown } | null> {
  let res = await fetchJson(url, init, timeoutMs);
  const transient = !res || res.status === 429 || res.status >= 500;
  if (transient) {
    await sleep(400);
    res = await fetchJson(url, init, timeoutMs);
  }
  return res;
}

// ---------- In-memory TTL cache + in-flight deduplication ----------

type CacheEntry<T> = { value: T; expires: number };

class TtlCache<T> {
  private store = new Map<string, CacheEntry<T>>();
  private inflight = new Map<string, Promise<T>>();
  private ttlMs: number;
  private maxEntries: number;
  constructor(ttlMs: number, maxEntries = 500) {
    this.ttlMs = ttlMs;
    this.maxEntries = maxEntries;
  }

  get(key: string): T | undefined {
    const hit = this.store.get(key);
    if (!hit) return undefined;
    if (hit.expires < Date.now()) {
      this.store.delete(key);
      return undefined;
    }
    return hit.value;
  }

  set(key: string, value: T): void {
    if (this.store.size >= this.maxEntries) {
      const oldest = this.store.keys().next().value;
      if (oldest !== undefined) this.store.delete(oldest);
    }
    this.store.set(key, { value, expires: Date.now() + this.ttlMs });
  }

  /** Return cached value, join an identical in-flight load, or start a new load. Only cacheable results are stored. */
  async getOrLoad(key: string, loader: () => Promise<T>, cacheable: (value: T) => boolean): Promise<T> {
    const cached = this.get(key);
    if (cached !== undefined) return cached;
    const pending = this.inflight.get(key);
    if (pending) return pending;
    const promise = (async () => {
      try {
        const value = await loader();
        if (cacheable(value)) this.set(key, value);
        return value;
      } finally {
        this.inflight.delete(key);
      }
    })();
    this.inflight.set(key, promise);
    return promise;
  }
}

const TORBOX_LIST_TTL_MS = 45_000;
const META_TTL_MS = 15 * 60_000;

/** Non-reversible key so raw API keys are not kept as map keys. */
function hashKey(value: string): string {
  let h1 = 0x811c9dc5;
  let h2 = 0x01000193;
  for (let i = 0; i < value.length; i++) {
    const c = value.charCodeAt(i);
    h1 = Math.imul(h1 ^ c, 0x01000193) >>> 0;
    h2 = Math.imul(h2 ^ c, 0x5bd1e995) >>> 0;
  }
  return h1.toString(16) + h2.toString(16) + ":" + value.length;
}

type KindListResult = ListResult;
const torboxKindCache = new TtlCache<KindListResult>(TORBOX_LIST_TTL_MS, 300);
const LAST_GOOD_MAX_AGE_MS = 10 * 60_000;
const lastGoodKindLists = new Map<string, { value: KindListResult; at: number }>();
const cinemetaCache = new TtlCache<CinemetaInfo>(META_TTL_MS, 1000);
const tmdbCache = new TtlCache<string>(META_TTL_MS, 1000);

function isReadyItem(raw: Record<string, unknown>): boolean {
  if (raw.download_finished === true || raw.download_present === true || raw.cached === true) return true;
  if (typeof raw.progress === "number" && raw.progress >= 1) return true;
  const state = String(raw.download_state ?? "").toLowerCase();
  // States such as "uploading (no peers)", "completed", "cached", "seeding".
  return /^(completed|cached|uploading|seeding)/.test(state);
}

export type ListResult = { ok: boolean; status: number; items: TorboxItem[]; error?: string };

async function listKindUncached(kind: TorboxKind, apiKey: string): Promise<ListResult> {
  const path = kind === "torrent" ? "torrents" : kind;
  const items: TorboxItem[] = [];
  const limit = 1000;
  for (let offset = 0; offset < 5000; offset += limit) {
    const url = `${TORBOX_API}/${path}/mylist?offset=${offset}&limit=${limit}`;
    const res = await fetchJsonRetry(url, { headers: { Authorization: "Bearer " + apiKey, Accept: "application/json" } }, TORBOX_TIMEOUT_MS);
    if (!res) return { ok: false, status: 0, items, error: "TorBox unreachable" };
    if (res.status !== 200) return { ok: false, status: res.status, items, error: "TorBox returned HTTP " + res.status };
    const body = res.body as { success?: boolean; data?: unknown } | null;
    const data = body && Array.isArray(body.data) ? (body.data as Record<string, unknown>[]) : [];
    for (const raw of data) {
      const id = Number(raw.id);
      if (!Number.isFinite(id)) continue;
      const files = Array.isArray(raw.files) ? (raw.files as TorboxFile[]) : [];
      items.push({
        kind,
        id,
        name: String(raw.name ?? ""),
        ready: isReadyItem(raw) && files.length > 0,
        files,
      });
    }
    if (data.length < limit) break;
  }
  return { ok: true, status: 200, items };
}

async function listKind(kind: TorboxKind, apiKey: string): Promise<ListResult> {
  const key = kind + ":" + hashKey(apiKey);
  return torboxKindCache.getOrLoad(
    key,
    () => listKindUncached(kind, apiKey),
    // Never cache failures (429, timeout, auth errors) or empty lists.
    (value) => value.ok && value.items.length > 0,
  ).then((value) => {
    if (value.ok && value.items.length > 0) {
      if (lastGoodKindLists.size >= 300) {
        const oldest = lastGoodKindLists.keys().next().value;
        if (oldest !== undefined) lastGoodKindLists.delete(oldest);
      }
      lastGoodKindLists.set(key, { value, at: Date.now() });
    }
    return value;
  });
}

export async function listAllTorboxItems(apiKey: string): Promise<{ ok: boolean; status: number; items: TorboxItem[]; error?: string }> {
  const results = await Promise.all([
    listKind("torrent", apiKey),
    listKind("webdl", apiKey),
    listKind("usenet", apiKey),
  ]);
  // If a kind failed transiently (429/timeout), fall back to its last good list (up to 10 min old).
  const kinds: TorboxKind[] = ["torrent", "webdl", "usenet"];
  results.forEach((result, index) => {
    if (result.ok) return;
    const last = lastGoodKindLists.get(kinds[index] + ":" + hashKey(apiKey));
    if (last && Date.now() - last.at <= LAST_GOOD_MAX_AGE_MS) results[index] = last.value;
  });
  const torrents = results[0];
  // Torrents are the primary list; web/usenet failures (e.g. plan limits) are ignored.
  if (!torrents.ok && results.every((r) => !r.ok)) {
    return { ok: false, status: torrents.status, items: [], error: torrents.error };
  }
  const items = results.flatMap((r) => (r.ok ? r.items : []));
  return { ok: true, status: 200, items };
}

type LinkFailure = "timeout" | "network" | "upstream" | "invalid_link";
type LinkRejection = "syntax" | "parse" | "scheme" | "auth_component" | "port" | "fragment" |
  "host_or_relative" | "root_path" | "credential_token" | "credential_present" | "encoding_depth" | "redirect_limit";
type LinkResult = { ok: true; url: string } | { ok: false; reason: LinkFailure; rejection?: LinkRejection; status: number; shape?: "absent" | "relative" | "network_path" | "absolute"; hostClass?: "api" | "cdn" | "other"; scheme?: "https" | "http" | "other" };

// Request a single file, never a zip. Capture the documented 307 at the API
// boundary: following it would fetch the actual video on the backend.
export async function resolveTorboxLink(
  kind: TorboxKind, apiKey: string, itemId: number, fileId: number, userIp?: string | null,
): Promise<LinkResult> {
  const path = kind === "torrent" ? "torrents" : kind;
  const idParam = kind === "torrent" ? "torrent_id" : kind === "webdl" ? "web_id" : "usenet_id";
  const params = new URLSearchParams({
    token: apiKey, [idParam]: String(itemId), file_id: String(fileId), redirect: "false",
  });
  if (userIp && /^\d{1,3}(\.\d{1,3}){3}$/.test(userIp)) params.set("user_ip", userIp);
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), TORBOX_TIMEOUT_MS);
  let status = 0;
  try {
    const endpoint = new URL(TORBOX_API + "/" + path + "/requestdl");
    // Prefer JSON. Never follow a redirect into a media response. A canonical
    // trailing slash is the only API redirect we retry, with our own parameters.
    for (const suffix of ["", "/"]) {
      const response = await fetch(endpoint.href + suffix + "?" + params, {
        method: "GET", redirect: "manual", cache: "no-store", signal: controller.signal,
        headers: { Accept: "application/json" },
      });
      status = response.status;
      const redirect = [301,302,303,307,308].includes(status);
      let link: unknown;
      if (redirect) {
        link = response.headers.get("location");
      } else if (status === 200 && response.headers.get("content-type")?.toLowerCase().includes("json")) {
        const body = await response.json().catch(() => null);
        if (body?.success !== false) link = body?.data;
      }
      if (!response.bodyUsed) await response.body?.cancel().catch(() => {});
      if (typeof link !== "string" || !link) return { ok:false, reason:"upstream", status, shape:"absent" };
      const shape: "network_path" | "absolute" | "relative" = link.startsWith("//") ? "network_path" : /^[a-z][a-z0-9+.-]*:/i.test(link) ? "absolute" : "relative";
      const invalid = {ok:false,reason:"invalid_link",status,shape} as const;
      if (/[\x00-\x1f\x7f\\]/.test(link) || link.trim() !== link) return { ...invalid, rejection: "syntax" };
      let url: URL;
      try { url = new URL(link, endpoint); } catch { return { ...invalid, rejection: "parse" }; }
      // TorBox Help Center, article 12667085. Match complete DNS labels only.
      const cdn = /^(?:[a-z0-9-]+\.)+(?:tb-cdn\.(?:cx|io|pw|sh|st|to|earth)|torbox\.app)$/.test(url.hostname);
      const hostClass: "api" | "cdn" | "other" = url.hostname === endpoint.hostname ? "api" : cdn ? "cdn" : "other";
      const scheme: "https" | "http" | "other" = url.protocol === "https:" ? "https" : url.protocol === "http:" ? "http" : "other";
      const rejected = { ...invalid, hostClass, scheme } as const;
      if (scheme !== "https") return { ...rejected, rejection: "scheme" };
      if (url.username || url.password) return { ...rejected, rejection: "auth_component" };
      if (url.port) return { ...rejected, rejection: "port" };
      if (url.hash) return { ...rejected, rejection: "fragment" };
      if (redirect && !suffix && hostClass === "api" && url.pathname === endpoint.pathname + "/") continue;
      if (hostClass !== "cdn" || shape === "relative") return { ...rejected, rejection: "host_or_relative" };
      if (url.pathname === "/") return { ...rejected, rejection: "root_path" };
      // Inspect encoded credentials without rewriting a signed CDN query.
      let decoded = url.href;
      for (let depth=0; depth<4; depth++) {
        if (decoded.includes(apiKey)) {
          const tokens = url.searchParams.getAll("token");
          return { ...rejected, rejection: tokens.length === 1 && tokens[0] === apiKey ? "credential_token" : "credential_present" };
        }
        const next = decoded.replace(/%([0-9a-f]{2})/gi, (_,hex) => String.fromCharCode(parseInt(hex,16)));
        if (next === decoded) return {ok:true,url:url.href};
        decoded = next;
      }
      return { ...rejected, rejection: "encoding_depth" };
    }
    return {ok:false,reason:"invalid_link",status,rejection:"redirect_limit"};
  } catch {
    return { ok: false, reason: controller.signal.aborted ? "timeout" : "network", status };
  } finally {
    clearTimeout(timer);
  }
}

export async function requestTorboxLink(
  kind: TorboxKind,
  apiKey: string,
  itemId: number,
  fileId: number,
  userIp?: string | null,
  mode: "legacy" | "discover" = "legacy",
): Promise<string | null> {
  const path = kind === "torrent" ? "torrents" : kind;
  const idParam = kind === "torrent" ? "torrent_id" : kind === "webdl" ? "web_id" : "usenet_id";
  const params = new URLSearchParams({
    token: apiKey,
    [idParam]: String(itemId),
    file_id: String(fileId),
    zip_link: "false",
  });
  if (userIp && /^\d{1,3}(\.\d{1,3}){3}$/.test(userIp)) params.set("user_ip", userIp);
  if (mode === "discover") {
    params.delete("zip_link");
    params.set("redirect","false");
    try {
      const response = await fetch(`${TORBOX_API}/${path}/requestdl?${params}`, {
        headers:{Accept:"application/json"},signal:AbortSignal.timeout(TORBOX_TIMEOUT_MS),
        cache:"no-store",redirect:"manual",
      });
      if (response.status===200 && response.headers.get("content-type")?.includes("json")) {
        const body=await response.json();
        return body?.success!==false && typeof body?.data==="string" ? body.data : null;
      }
      await response.body?.cancel();
      return [302,303,307,308].includes(response.status) ? response.headers.get("location") : null;
    } catch { return null; }
  }
  const res = await fetchJson(`${TORBOX_API}/${path}/requestdl?${params.toString()}`, { headers: { Accept: "application/json" } }, TORBOX_TIMEOUT_MS);
  if (!res || res.status !== 200) return null;
  const body = res.body as { success?: boolean; data?: unknown } | null;
  const link = body && typeof body.data === "string" ? body.data : null;
  if (!link || !/^https?:\/\//i.test(link)) return null;
  return link;
}

// ---------- Cinemeta ----------

export type CinemetaInfo = { title: string; titles: string[]; year: number | null };

function collectTitles(meta: Record<string, unknown>): string[] {
  const out: string[] = [];
  const push = (v: unknown) => {
    if (typeof v === "string" && v.trim() && !out.some((t) => t.toLowerCase() === v.trim().toLowerCase())) out.push(v.trim());
  };
  push(meta.name);
  for (const key of ["aliases", "alternativeTitles", "alternative_titles", "titles"]) {
    const v = meta[key];
    if (Array.isArray(v)) {
      for (const item of v) {
        if (typeof item === "string") push(item);
        else if (item && typeof item === "object") push((item as Record<string, unknown>).title ?? (item as Record<string, unknown>).name);
      }
    }
  }
  for (const key of ["originalName", "original_name", "originalTitle", "original_title", "localizedName"]) push(meta[key]);
  return out;
}

export async function fetchCinemeta(type: string, imdbId: string): Promise<CinemetaInfo | null> {
  const info = await cinemetaCache.getOrLoad(
    type + ":" + imdbId.toLowerCase(),
    async () => (await fetchCinemetaUncached(type, imdbId)) as CinemetaInfo,
    (value) => !!value,
  );
  return info ?? null;
}

async function fetchCinemetaUncached(type: string, imdbId: string): Promise<CinemetaInfo | null> {
  const url = `https://v3-cinemeta.strem.io/meta/${encodeURIComponent(type)}/${encodeURIComponent(imdbId)}.json`;
  const res = await fetchJsonRetry(url, { headers: { Accept: "application/json", "User-Agent": "Mozilla/5.0" } }, CINEMETA_TIMEOUT_MS);
  if (!res || res.status !== 200) return null;
  const meta = (res.body as { meta?: Record<string, unknown> } | null)?.meta;
  if (!meta || typeof meta.name !== "string" || !meta.name.trim()) return null;
  const yearText = String(meta.year ?? meta.releaseInfo ?? "");
  const ym = /(19|20)\d{2}/.exec(yearText);
  const titles = collectTitles(meta);
  return { title: meta.name.trim(), titles: titles.length ? titles : [meta.name.trim()], year: ym ? Number(ym[0]) : null };
}

/** Resolve a TMDB id (as sent by AIOMetadata, e.g. "tmdb:66683") to an IMDb id via TMDB's public page. */
export async function resolveTmdbToImdb(type: "movie" | "series", tmdbId: string): Promise<string | null> {
  if (!/^\d{1,10}$/.test(tmdbId)) return null;
  const resolved = await tmdbCache.getOrLoad(
    type + ":" + tmdbId,
    async () => (await resolveTmdbToImdbUncached(type, tmdbId)) as string,
    (value) => typeof value === "string" && /^tt\d+$/.test(value),
  );
  return resolved || null;
}

async function resolveTmdbToImdbUncached(type: "movie" | "series", tmdbId: string): Promise<string | null> {
  const path = type === "series" ? "tv" : "movie";
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), CINEMETA_TIMEOUT_MS);
  try {
    const res = await fetch(`https://www.themoviedb.org/${path}/${tmdbId}`, {
      headers: { "User-Agent": "curl/8.0", Accept: "text/html" },
      signal: controller.signal,
      redirect: "follow",
      cache: "no-store",
    });
    if (!res.ok) return null;
    const html = await res.text();
    const m = /imdb\.com\/title\/(tt\d{5,12})/i.exec(html);
    return m ? m[1] : null;
  } catch {
    return null;
  } finally {
    clearTimeout(timer);
  }
}

// ---------- Stream building ----------

export type StreamRequest = {
  type: "movie" | "series";
  imdbId: string;
  tmdbId: string | null;
  season: number | null;
  episode: number | null;
};

/** Decode percent-encoding up to 3 times (handles %3A and double-encoded %253A). */
export function decodeRepeated(value: string): string {
  let current = value;
  for (let i = 0; i < 3; i++) {
    if (!/%[0-9a-f]{2}/i.test(current)) break;
    try {
      const next = decodeURIComponent(current);
      if (next === current) break;
      current = next;
    } catch {
      break;
    }
  }
  return current;
}

export function parseStreamId(type: string, rawId: string): StreamRequest | null {
  if (type !== "movie" && type !== "series") return null;
  let id = decodeRepeated(rawId || "");
  id = id.replace(/\.json$/i, "");
  id = decodeRepeated(id).replace(/\.json$/i, "").trim();
  const parts = id.split(":");
  let imdbId = parts[0].trim();
  let tmdbId: string | null = null;
  let rest = parts.slice(1);
  if (/^tmdb$/i.test(imdbId) && parts.length >= 2 && /^\d{1,10}$/.test(parts[1].trim())) {
    tmdbId = parts[1].trim();
    imdbId = "";
    rest = parts.slice(2);
  } else if (/^tmdb:\d{1,10}$/i.test(id.split(":").slice(0, 2).join(":"))) {
    return null;
  }
  // "imdb:tt1234567" / "imdb_tt1234567" forms
  if (/^imdb$/i.test(imdbId) && parts.length >= 2 && /^tt\d{5,12}$/i.test(parts[1].trim())) {
    imdbId = parts[1].trim();
    rest = parts.slice(2);
  } else if (/^imdb[_-]?tt\d{5,12}$/i.test(imdbId)) {
    imdbId = imdbId.replace(/^imdb[_-]?/i, "");
  }
  if (!tmdbId && !/^tt\d{5,12}$/i.test(imdbId)) return null;
  if (type === "movie") return { type, imdbId, tmdbId, season: null, episode: null };
  if (rest.length < 2) return null;
  const season = Number(rest[0]);
  const episode = Number(rest[1]);
  if (!Number.isInteger(season) || !Number.isInteger(episode) || season < 0 || episode < 0) return null;
  return { type, imdbId, tmdbId, season, episode };
}

type Candidate = {
  kind: TorboxKind;
  itemId: number;
  fileId: number;
  filename: string;
  displayPath: string;
  size: number;
  confidence: number;
  resolution: number;
};

function fileLabel(file: TorboxFile): string {
  return String(file.short_name || (file.name || "").split(/[\\/]/).pop() || file.name || "");
}

export function findCandidates(items: TorboxItem[], req: StreamRequest, meta: CinemetaInfo): Candidate[] {
  const out: Candidate[] = [];
  for (const item of items) {
    if (!item.ready) continue;
    for (const file of item.files) {
      const fileId = Number(file.id);
      if (!Number.isFinite(fileId)) continue;
      if (file.infected === true) continue;
      const label = fileLabel(file);
      const fullPath = String(file.name || file.absolute_path || label);
      if (!isVideoFile(label) && !isVideoFile(fullPath)) continue;
      if (isJunkFile(fullPath) || isJunkFile(label)) continue;
      const fileText = fullPath + " " + label;
      let confidence = 0;
      if (req.type === "movie") {
        const movieTitles = meta.titles?.length ? meta.titles : [meta.title];
        const movieMatch = (text: string) => {
          let best = { matched: false, confidence: 0 };
          for (const t of movieTitles) {
            const r = matchMovie(text, t, meta.year);
            if (r.matched && r.confidence > best.confidence) best = r;
          }
          return best;
        };
        let m = movieMatch(fileText);
        if (!m.matched && item.files.length === 1) {
          m = movieMatch(item.name + " " + fileText);
        } else if (!m.matched) {
          // Multi-file item: allow the folder/item name to supply the title only if the file has no title of its own.
          const folderMatch = movieMatch(item.name);
          if (folderMatch.matched && item.files.filter((f) => isVideoFile(fileLabel(f)) && !isJunkFile(fileLabel(f))).length === 1) {
            m = { matched: true, confidence: folderMatch.confidence - 5 };
          }
        }
        if (!m.matched) continue;
        confidence = m.confidence;
      } else {
        if (req.season === null || req.episode === null) continue;
        const s = matchSeries(fileText, item.name, meta.titles?.length ? meta.titles : [meta.title], req.season, req.episode);
        if (!s.matched) continue;
        confidence = s.confidence;
      }
      out.push({
        kind: item.kind,
        itemId: item.id,
        fileId,
        filename: label,
        displayPath: fullPath,
        size: Number(file.size ?? 0) || 0,
        confidence,
        resolution: resolutionRank(fileText + " " + item.name),
      });
    }
  }
  out.sort((a, b) => b.confidence - a.confidence || b.resolution - a.resolution || b.size - a.size);
  const seen = new Set<string>();
  return out.filter((c) => {
    const key = c.kind + ":" + c.itemId + ":" + c.fileId;
    if (seen.has(key)) return false;
    seen.add(key);
    return true;
  }).slice(0, MAX_STREAMS);
}

export function buildStreams(candidates: Candidate[], token: string) {
  return candidates.map((c) => {
    const res = resolutionLabel(c.displayPath + " " + c.filename);
    const size = humanSize(c.size);
    const kindLabel = c.kind === "torrent" ? "Your TorBox Cloud" : c.kind === "webdl" ? "Your TorBox Cloud (web)" : "Your TorBox Cloud (usenet)";
    return {
      name: TORBOX_ADDON_NAME + "\n" + res,
      title: [c.filename, size, kindLabel].filter(Boolean).join("\n"),
      url:
        PUBLIC_BASE_URL +
        "/api/addons/torbox-fallback/" +
        encodeURIComponent(token) +
        "/play/" +
        c.kind +
        "/" +
        c.itemId +
        "/" +
        c.fileId,
      behaviorHints: {
        filename: c.filename,
        videoSize: c.size || undefined,
        notWebReady: false,
      },
    };
  });
}

export { findProfile };
