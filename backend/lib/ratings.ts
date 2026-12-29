import { get, put } from "@vercel/blob";
import { mkdir, readFile, rename, writeFile } from "node:fs/promises";
import path from "node:path";
import { RATING_SOURCES, type RatingSource } from "./rating-sources";

export type Rating = { source: RatingSource; value: number; scale: number; votes?: number };
export type RatingItem = { id: string; ratings: Rating[]; updated_at: string };
type Entry = { item: RatingItem; expiresAt: number; storedAt: number; degraded: boolean; keyless?: boolean };
export type RatingCredential = { value: string; quotaId: string };
type CredentialResolver = () => Promise<RatingCredential | null>;
type Quota = { day: string; used: number; blockedUntil: number };
type Snapshot = { entries?: Record<string, Entry>; quotas?: Record<string, Quota> };
type Obj = Record<string, unknown>;

const HOUR = 60 * 60 * 1000;
const FULL_TTL = 24 * HOUR;
const EMPTY_TTL = 6 * HOUR;
const RETRY_TTL = 5 * 60 * 1000;
const MAX_ENTRIES = 3000;
const DAILY_LIMIT = 950;
const BLOB_PATH = process.env.VERCEL_ENV === "preview" ? "movietime-ratings-cache-preview-v1.json" : "movietime-ratings-cache-v1.json";

const SCALES: Record<RatingSource, number> = {
  imdb: 10, tomatoes: 100, tomatoesAudience: 100, metacritic: 100, metacriticUser: 100,
  letterboxd: 5, tmdb: 10, trakt: 100, rogerebert: 4, myanimelist: 10,
};
const ALIASES: Record<string, RatingSource> = {
  imdb: "imdb", tomatoes: "tomatoes", popcorn: "tomatoesAudience",
  tomatoesaudience: "tomatoesAudience", audience: "tomatoesAudience",
  metacritic: "metacritic", metacriticuser: "metacriticUser", letterboxd: "letterboxd",
  tmdb: "tmdb", trakt: "trakt", rogerebert: "rogerebert", myanimelist: "myanimelist", mal: "myanimelist",
};

function obj(v: unknown): Obj {
  return v && typeof v === "object" && !Array.isArray(v) ? v as Obj : {};
}
function num(v: unknown): number | null {
  if (typeof v === "number") return Number.isFinite(v) ? v : null;
  if (typeof v === "string" && v.trim() && /^\d+(?:\.\d+)?$/.test(v.trim())) return Number(v.trim());
  return null;
}
function round(v: number): number { return Math.round(v * 10) / 10; }

export function normalizeRatings(raw: unknown): Rating[] {
  if (!Array.isArray(raw)) return [];
  const out = new Map<RatingSource, Rating>();
  for (const entry of raw) {
    const r = obj(entry);
    if (typeof r.source !== "string") continue;
    const key = r.source.toLowerCase();
    if (!Object.prototype.hasOwnProperty.call(ALIASES, key)) continue;
    const source = ALIASES[key];
    const v = num(r.value);
    if (v === null || v <= 0) continue;
    const score = num(r.score);
    let value = v;

    // MDBList currently returns TMDB on 0-100 and Letterboxd on 0-10.
    // Use its normalized score to distinguish older response formats.
    if (source === "tmdb") {
      if (score !== null && score > 0) {
        if (Math.abs(v - score) <= Math.abs(v * 10 - score)) value = v / 10;
      } else if (v > 10) value = v / 10;
      else if (r.score === null) value = v / 10;
    } else if (source === "letterboxd") {
      if (score !== null && score > 0) {
        const candidates = [
          { natural: v / 2, percent: v * 10 },
          { natural: v, percent: v * 20 },
          { natural: v / 20, percent: v },
        ];
        candidates.sort((a, b) => Math.abs(a.percent - score) - Math.abs(b.percent - score));
        value = candidates[0].natural;
      } else value = v > 10 ? v / 20 : v / 2;
    } else if (source === "metacriticUser") {
      if (score !== null && score > 0) {
        if (Math.abs(v * 10 - score) < Math.abs(v - score)) value = v * 10;
      } else if (v <= 10) value = v * 10;
    }

    const scale = SCALES[source];
    if (value <= 0 || value > scale + 0.05) continue;
    value = round(Math.min(value, scale));
    if (value <= 0 || out.has(source)) continue;
    const rating: Rating = { source, value, scale };
    const votes = num(r.votes);
    if (votes !== null && votes >= 0) rating.votes = Math.round(votes);
    out.set(source, rating);
  }
  return RATING_SOURCES.flatMap((s) => out.has(s) ? [out.get(s)!] : []);
}

export function parseRatingIds(raw: string | null): { ok: true; ids: string[] } | { ok: false; error: string } {
  if (!raw) return { ok: false, error: "ids must be a comma-separated list of IMDb IDs" };
  const parts = raw.split(",");
  if (parts.some((id) => !/^tt[0-9]+$/.test(id) || id.length > 32)) {
    return { ok: false, error: "Each id must match ^tt\\d+$" };
  }
  const ids = [...new Set(parts)];
  if (ids.length > 50) return { ok: false, error: "A maximum of 50 IMDb IDs is allowed" };
  return { ok: true, ids };
}

let cache = new Map<string, Entry>();
let today = () => new Date().toISOString().slice(0, 10);
let quotas: Record<string, Quota> = Object.create(null);
let loadedAt = 0;
let loading: Promise<void> | null = null;
let writeChain: Promise<unknown> = Promise.resolve();
const inflight = new Map<string, { task: Promise<void>; keyed: boolean }>();

function localPath(): string {
  if (process.env.MOVIETIME_RATINGS_CACHE_FILE) return process.env.MOVIETIME_RATINGS_CACHE_FILE;
  if (process.env.MOVIETIME_DB_FILE) return process.env.MOVIETIME_DB_FILE + ".ratings-cache.json";
  return "/tmp/movietime-ratings-cache.json";
}

async function readSnapshot(): Promise<Snapshot | null> {
  try {
    let text: string;
    if (process.env.BLOB_READ_WRITE_TOKEN) {
      const result = await get(BLOB_PATH, { access: "private", useCache: false, abortSignal: AbortSignal.timeout(3000) });
      if (!result || result.statusCode === 304 || !result.stream) return null;
      text = await new Response(result.stream).text();
    } else {
      text = await readFile(localPath(), "utf8");
    }
    return JSON.parse(text) as Snapshot;
  } catch {
    return null;
  }
}

function mergeSnapshot(s: Snapshot | null) {
  if (!s || typeof s !== "object") return;
  for (const [id, e] of Object.entries(s.entries ?? {})) {
    if (!/^tt[0-9]+$/.test(id) || !e?.item || !Array.isArray(e.item.ratings)) continue;
    const current = cache.get(id);
    if (!current || e.storedAt > current.storedAt) cache.set(id, e);
  }
  for (const [id, q] of Object.entries(s.quotas ?? {})) {
    if (!q || typeof q.day !== "string") continue;
    const current = quotas[id];
    if (!current) {
      quotas[id] = { ...q };
      continue;
    }
    const blockedUntil = Math.max(current.blockedUntil || 0, Number(q.blockedUntil) || 0);
    if (q.day === today()) {
      current.used = current.day === today() ? Math.max(current.used, Number(q.used) || 0) : Number(q.used) || 0;
      current.day = today();
    }
    current.blockedUntil = blockedUntil;
  }
  prune();
}

function prune() {
  const now = Date.now();
  for (const [id, e] of cache) {
    if (now - e.storedAt > 7 * FULL_TTL) cache.delete(id);
  }
  for (const [id, q] of Object.entries(quotas)) {
    if (q.day !== today() && q.blockedUntil <= now) delete quotas[id];
  }
  if (cache.size > MAX_ENTRIES) {
    const sorted = [...cache.entries()].sort((a, b) => a[1].storedAt - b[1].storedAt);
    for (const [id] of sorted.slice(0, cache.size - MAX_ENTRIES)) cache.delete(id);
  }
}

async function loadCache(force = false): Promise<void> {
  if (!force && loadedAt && Date.now() - loadedAt < 5 * 60 * 1000) return;
  if (loading) return loading;
  loading = (async () => {
    mergeSnapshot(await readSnapshot());
    loadedAt = Date.now();
  })().finally(() => { loading = null; });
  return loading;
}

function persist(): Promise<void> {
  const run = writeChain.then(async () => {
    try {
      prune();
      const text = JSON.stringify({ entries: Object.fromEntries(cache), quotas });
      if (process.env.BLOB_READ_WRITE_TOKEN) {
        await put(BLOB_PATH, text, {
          access: "private", allowOverwrite: true, contentType: "application/json",
          addRandomSuffix: false, cacheControlMaxAge: 60, abortSignal: AbortSignal.timeout(4000),
        });
      } else {
        const file = localPath();
        await mkdir(path.dirname(file), { recursive: true });
        await writeFile(file + ".tmp", text, "utf8");
        await rename(file + ".tmp", file);
      }
    } catch {
      // The in-memory cache remains available if persistent storage fails.
    }
  });
  writeChain = run.catch(() => undefined);
  return run;
}

function nextUtcMidnight(): number {
  const d = new Date();
  return Date.UTC(d.getUTCFullYear(), d.getUTCMonth(), d.getUTCDate() + 1);
}

type Media = { ratings: Rating[]; type?: string };

async function fetchMdbList(ids: string[], credential: RatingCredential): Promise<{ media: Map<string, Media>; failed: boolean }> {
  const media = new Map<string, Media>();
  const key = credential.value;
  if (!key) return { media, failed: true };
  let quota = quotas[credential.quotaId];
  if (!quota) quota = quotas[credential.quotaId] = { day: today(), used: 0, blockedUntil: 0 };
  if (quota.day !== today()) quota = quotas[credential.quotaId] = { day: today(), used: 0, blockedUntil: quota.blockedUntil };
  if (Date.now() < quota.blockedUntil || quota.used >= DAILY_LIMIT) return { media, failed: true };

  quota.used += 1;
  try {
    const url = new URL("https://api.mdblist.com/imdb/any/");
    url.searchParams.set("apikey", key);
    const res = await fetch(url, {
      method: "POST",
      headers: { "Content-Type": "application/json", Accept: "application/json", "User-Agent": "MovieTime/1.0" },
      body: JSON.stringify({ ids }),
      cache: "no-store",
      redirect: "error",
      signal: AbortSignal.timeout(7000),
    });
    const remainingRaw = res.headers.get("x-ratelimit-remaining");
    const remaining = remainingRaw === null ? null : num(remainingRaw);
    const reset = num(res.headers.get("x-ratelimit-reset"));
    const resetAt = reset && reset > 0 ? reset * 1000 : nextUtcMidnight();

    if (res.status === 429) {
      const retry = res.headers.get("retry-after");
      let delay = 60_000;
      if (retry) {
        const seconds = num(retry);
        if (seconds !== null) delay = seconds * 1000;
        else {
          const date = Date.parse(retry);
          if (Number.isFinite(date)) delay = date - Date.now();
        }
      }
      quota.blockedUntil = Date.now() + Math.max(1000, Math.min(delay, 24 * HOUR));
      return { media, failed: true };
    }
    if (!res.ok) {
      // Avoid repeatedly calling upstream with a rejected key or during an outage.
      quota.blockedUntil = Date.now() + 30_000;
      return { media, failed: true };
    }
    if (remaining !== null) {
      const limit = num(res.headers.get("x-ratelimit-limit"));
      if (limit !== null && limit >= remaining) quota.used = Math.max(quota.used, limit - remaining);
      if (remaining <= 5) quota.blockedUntil = Math.max(Date.now() + 1000, Math.min(resetAt, nextUtcMidnight()));
    }
    const data: unknown = await res.json();
    if (!Array.isArray(data)) return { media, failed: true };
    for (const raw of data) {
      const m = obj(raw);
      const id = obj(m.ids).imdb ?? m.imdb_id ?? m.imdbid;
      if (typeof id === "string" && ids.includes(id)) {
        media.set(id, { ratings: normalizeRatings(m.ratings), type: typeof m.type === "string" ? m.type : undefined });
      }
    }
    return { media, failed: false };
  } catch {
    // Do not log fetch errors: upstream URLs contain the API key.
    quota.blockedUntil = Date.now() + 15_000;
    return { media, failed: true };
  }
}

async function fetchCinemeta(id: string, type?: string, deadline = Date.now() + 12000): Promise<{ rating: Rating | null; failed: boolean }> {
  const order = type === "show" || type === "series" ? ["series"] :
    type === "movie" ? ["movie"] : ["movie", "series"];
  let failed = false;
  for (const kind of order) {
    const remaining = deadline - Date.now();
    if (remaining <= 0) return { rating: null, failed: true };
    try {
      const res = await fetch(`https://v3-cinemeta.strem.io/meta/${kind}/${id}.json`, {
        headers: { Accept: "application/json" },
        cache: "no-store",
        signal: AbortSignal.timeout(Math.min(3500, remaining)),
      });
      if (res.status === 404) continue;
      if (!res.ok) { failed = true; continue; }
      const data = obj(await res.json());
      const meta = obj(data.meta);
      const value = num(meta.imdbRating);
      if (value !== null && value > 0 && value <= 10) {
        return { rating: { source: "imdb", value: round(value), scale: 10 }, failed: false };
      }
      if (Object.keys(meta).length) break;
    } catch {
      failed = true;
    }
  }
  return { rating: null, failed };
}

async function refresh(ids: string[], credential: RatingCredential | null): Promise<void> {
  const { media, failed } = credential
    ? await fetchMdbList(ids, credential)
    : { media: new Map<string, Media>(), failed: false };
  // Keyless callers receive only the IMDb rating from Cinemeta.
  const missing = ids.filter((id) => !media.get(id)?.ratings.some((r) => r.source === "imdb"));
  const fallback = new Map<string, { rating: Rating | null; failed: boolean }>();
  const deadline = Date.now() + 12000;
  let next = 0;
  async function worker() {
    while (next < missing.length) {
      const id = missing[next++];
      fallback.set(id, await fetchCinemeta(id, media.get(id)?.type, deadline));
    }
  }
  await Promise.all(Array.from({ length: Math.min(6, missing.length) }, () => worker()));

  const now = Date.now();
  for (const id of ids) {
    const ratings = [...(media.get(id)?.ratings ?? [])];
    const fb = fallback.get(id);
    if (fb?.rating) ratings.unshift(fb.rating);
    const keyless = !credential;
    const degraded = failed || Boolean(fb?.failed);
    const previous = cache.get(id);
    let entry: Entry;
    if ((degraded || keyless) && previous && previous.item.ratings.length && now - previous.storedAt <= 7 * FULL_TTL && !previous.keyless) {
      // Keep previously retrieved ratings during a temporary upstream failure
      // or when a caller without a key requests an expired shared entry.
      entry = { ...previous, expiresAt: now + RETRY_TTL, degraded: true };
    } else {
      entry = {
        item: { id, ratings, updated_at: new Date(now).toISOString() },
        storedAt: now,
        expiresAt: now + ((degraded || keyless) ? (keyless && !degraded ? EMPTY_TTL : RETRY_TTL) : ratings.length ? FULL_TTL : EMPTY_TTL),
        degraded,
        keyless,
      };
    }
    cache.set(id, entry);
  }
  await persist();
}

export async function getRatings(
  ids: string[],
  resolveCredential: CredentialResolver = async () => null,
): Promise<{ items: RatingItem[]; degraded: boolean; cached: boolean; keyless: boolean }> {
  const now = Date.now();
  const fresh = (id: string) => {
    const e = cache.get(id);
    return Boolean(e && e.expiresAt > Date.now());
  };
  if (!loadedAt) await loadCache();
  // On a miss, check whether another serverless instance has already cached the title.
  else if (ids.some((id) => !fresh(id) && !inflight.has(id)) && now - loadedAt > 30_000) await loadCache(true);

  let credentialResolved = false;
  let credential: RatingCredential | null = null;
  const needsLookup = ids.some((id) => !fresh(id) || Boolean(cache.get(id)?.keyless));
  if (needsLookup) {
    try { credential = await resolveCredential(); } catch { credential = null; }
    credentialResolved = true;
  }

  const usable = (id: string) => fresh(id) && !(credential && cache.get(id)?.keyless);
  const waiting: Promise<void>[] = [];
  const needed: string[] = [];
  let cached = true;

  // If a keyed caller encounters an in-flight keyless lookup, wait and then upgrade it.
  const upgrades: string[] = [];
  for (const id of ids) {
    if (usable(id)) continue;
    cached = false;
    const pending = inflight.get(id);
    if (pending) {
      waiting.push(pending.task);
      if (credential && !pending.keyed) upgrades.push(id);
    } else needed.push(id);
  }

  function start(group: string[]) {
    if (!group.length) return;
    const task = refresh(group, credential)
      .catch(() => undefined)
      .finally(() => {
        for (const id of group) {
          if (inflight.get(id)?.task === task) inflight.delete(id);
        }
      });
    for (const id of group) inflight.set(id, { task, keyed: Boolean(credential) });
    waiting.push(task);
  }
  start(needed);
  await Promise.all(waiting);

  if (upgrades.length && credentialResolved && credential) {
    const again: string[] = [];
    for (const id of upgrades) {
      if (usable(id)) continue;
      const pending = inflight.get(id);
      if (pending) waiting.push(pending.task);
      else again.push(id);
    }
    start(again);
    await Promise.all(waiting);
  }

  let degraded = false;
  let keyless = false;
  const items = ids.map((id): RatingItem => {
    const e = cache.get(id);
    if (!e) {
      degraded = true;
      return { id, ratings: [], updated_at: new Date().toISOString() };
    }
    if (e.degraded) degraded = true;
    if (e.keyless) keyless = true;
    return e.item;
  });
  return { items, degraded, cached, keyless };
}

/** IMDb rating already present in the shared ratings store, without contacting rating providers. */
export async function storedImdbRating(id: string): Promise<number | null> {
  try {
    await loadCache();
    let e = cache.get(id);
    if ((!e || e.expiresAt <= Date.now()) && Date.now() - loadedAt > 30_000) {
      await loadCache(true);
      e = cache.get(id);
    }
    const r = e?.item.ratings.find((x) => x.source === "imdb");
    return r && r.value > 0 ? r.value : null;
  } catch {
    return null;
  }
}

/** Reset process memory; used to test persistence between cold starts. */
export function resetRatingsMemory(): void {
  cache = new Map();
  quotas = Object.create(null);
  loadedAt = 0;
  loading = null;
  inflight.clear();
}

const clients = new Map<string, { count: number; reset: number }>();
export function checkRatingsRateLimit(req: Request): number {
  const now = Date.now();
  const ip = req.headers.get("x-vercel-forwarded-for")?.split(",")[0].trim()
    || req.headers.get("x-forwarded-for")?.split(",")[0].trim()
    || req.headers.get("x-real-ip") || "local";
  for (const [k, v] of clients) if (v.reset <= now) clients.delete(k);
  let entry = clients.get(ip);
  if (!entry) {
    if (clients.size >= 5000) clients.delete(clients.keys().next().value!);
    entry = { count: 0, reset: now + 60_000 };
    clients.set(ip, entry);
  }
  entry.count += 1;
  return entry.count > 120 ? Math.max(1, Math.ceil((entry.reset - now) / 1000)) : 0;
}
