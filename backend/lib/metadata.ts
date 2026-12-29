// Enriched Stremio metadata and reviews from TMDB and Trakt, using each profile's own keys.
import { get, put } from "@vercel/blob";
import { mkdir, readFile, rename, writeFile } from "node:fs/promises";
import path from "node:path";
import { findProfile, isValidProfileId, readDb } from "./db";
import { decryptSecret } from "./profile-secrets";
import { getRatings, storedImdbRating } from "./ratings";
import type { SecretProvider } from "./secret-providers";

type Obj = Record<string, unknown>;
export type MetaType = "movie" | "series";
type Credential = { value: string; version: string };
type Credentials = { tmdb: Credential | null; trakt: Credential | null; mdblist: Credential | null };
type Entry = { value: unknown; expiresAt: number; storedAt: number };

const HOUR = 60 * 60 * 1000;
const META_TTL = 12 * HOUR;
const REVIEWS_TTL = 6 * HOUR;
const PERSON_TTL = 24 * HOUR;
const DEGRADED_TTL = 2 * 60 * 1000;
const TIMEOUT = 8000;
const MAX_ENTRIES = 200;
const MAX_BYTES = 8 * 1024 * 1024;
const TMDB_IMAGE = "https://image.tmdb.org/t/p/";

const obj = (v: unknown): Obj => (v && typeof v === "object" && !Array.isArray(v) ? v as Obj : {});
const arr = (v: unknown): unknown[] => (Array.isArray(v) ? v : []);
const str = (v: unknown): string => (typeof v === "string" ? v.trim() : "");
const uniq = (v: string[]): string[] => [...new Set(v.filter(Boolean))];

export const META_MANIFEST = {
  id: "app.movietime.meta",
  version: "1.0.0",
  name: "MovieTime Metadata",
  description: "Movie and series metadata enriched with TMDB and your saved ratings.",
  resources: ["meta"],
  types: ["movie", "series"],
  catalogs: [],
  idPrefixes: ["tt"],
  behaviorHints: { configurable: false },
};

class UpstreamError extends Error {
  code: string;
  status: number;
  constructor(code: string, status = 0) { super(code); this.code = code; this.status = status; }
}

// ---------- profiles ----------

export function validAddonProfileSyntax(raw: string): string | null {
  try {
    const id = decodeURIComponent(raw || "").trim().toUpperCase();
    return isValidProfileId(id) ? id : null;
  } catch { return null; }
}

export async function profileCredentials(raw: string): Promise<{ id: string; credentials: Credentials } | null> {
  const id = validAddonProfileSyntax(raw);
  if (!id) return null;
  const db = await readDb();
  const profile = findProfile(db, id);
  if (!profile || !profile.is_active) return null;
  const pid = profile.user_profile_id.toUpperCase();
  const read = (provider: SecretProvider): Credential | null => {
    const secret = (db.profile_secrets ?? []).find((s) => s.profile_id.toUpperCase() === pid && s.provider === provider);
    if (!secret) return null;
    try { return { value: decryptSecret(secret), version: provider + ":" + secret.iv }; }
    catch { return null; }
  };
  const token = read("tmdb_token");
  return { id: pid, credentials: { tmdb: token ?? read("tmdb"), trakt: read("trakt"), mdblist: read("mdblist") } };
}

// ---------- persistent cache ----------

let cache = new Map<string, Entry>();
type Mapping = { imdb: string | null; expiresAt: number; storedAt: number };
let mappings = new Map<string, Mapping>();
let mappingInflight = new Map<string, Promise<string | null>>();
const MAX_MAPPINGS = 10000;
let loadedAt = 0;
let loading: Promise<void> | null = null;
let writeChain: Promise<unknown> = Promise.resolve();
const inflight = new Map<string, Promise<unknown>>();

function blobPath(): string {
  return process.env.VERCEL_ENV === "preview" ? "movietime-metadata-cache-preview-v1.json" : "movietime-metadata-cache-v1.json";
}
function localPath(): string {
  return (process.env.MOVIETIME_DB_FILE || "/tmp/movietime-db.json") + ".metadata-cache.json";
}

async function loadCache() {
  if (loadedAt && Date.now() - loadedAt < 5 * 60 * 1000) return;
  if (loading) return loading;
  loading = (async () => {
    try {
      let text: string | null = null;
      if (process.env.BLOB_READ_WRITE_TOKEN) {
        const result = await get(blobPath(), { access: "private", useCache: false, abortSignal: AbortSignal.timeout(3000) });
        if (result && result.statusCode !== 304 && result.stream) text = await new Response(result.stream).text();
      } else {
        text = await readFile(localPath(), "utf8");
      }
      if (text) {
        const snapshot = obj(JSON.parse(text));
        const entries = obj(snapshot.entries);
        for (const [k, raw] of Object.entries(obj(snapshot.mappings))) {
          const m = raw as Mapping;
          if (!m || typeof m.expiresAt !== "number" || m.expiresAt <= Date.now()) continue;
          const current = mappings.get(k);
          if (!current || current.storedAt < m.storedAt) mappings.set(k, m);
        }
        for (const [k, raw] of Object.entries(entries)) {
          const e = raw as Entry;
          if (!e || typeof e.expiresAt !== "number" || e.expiresAt <= Date.now()) continue;
          const current = cache.get(k);
          if (!current || current.storedAt < e.storedAt) cache.set(k, e);
        }
      }
    } catch {
      // Cache is optional; upstream sources remain available.
    } finally {
      loadedAt = Date.now();
      loading = null;
    }
  })();
  return loading;
}

function prune() {
  const now = Date.now();
  for (const [k, m] of mappings) if (m.expiresAt <= now) mappings.delete(k);
  if (mappings.size > MAX_MAPPINGS) {
    const oldest = [...mappings.entries()].sort((a, b) => a[1].storedAt - b[1].storedAt);
    for (const [k] of oldest.slice(0, mappings.size - MAX_MAPPINGS)) mappings.delete(k);
  }
  for (const [k, e] of cache) if (e.expiresAt <= now) cache.delete(k);
  const sorted = [...cache.entries()].sort((a, b) => b[1].storedAt - a[1].storedAt);
  let bytes = 0;
  sorted.forEach(([k, e], i) => {
    bytes += JSON.stringify(e).length;
    if (i >= MAX_ENTRIES || bytes > MAX_BYTES) cache.delete(k);
  });
}

async function persist() {
  writeChain = writeChain.then(async () => {
    try {
      prune();
      const text = JSON.stringify({ entries: Object.fromEntries(cache), mappings: Object.fromEntries(mappings) });
      if (process.env.BLOB_READ_WRITE_TOKEN) {
        await put(blobPath(), text, {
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
      // Keep the in-memory copy.
    }
  });
  await writeChain;
}

async function cached<T>(key: string, load: () => Promise<{ value: T; ttl: number }>): Promise<T> {
  await loadCache();
  const hit = cache.get(key);
  if (hit && hit.expiresAt > Date.now()) return structuredClone(hit.value) as T;
  const running = inflight.get(key);
  if (running) return structuredClone(await running) as T;
  const task = (async () => {
    const { value, ttl } = await load();
    if (ttl > 0) {
      cache.set(key, { value: structuredClone(value), storedAt: Date.now(), expiresAt: Date.now() + ttl });
      await persist();
    }
    return value;
  })();
  inflight.set(key, task);
  try { return structuredClone(await task) as T; }
  finally { inflight.delete(key); }
}

export function resetMetadataMemory() {
  cache = new Map();
  mappings = new Map();
  mappingInflight = new Map();
  loadedAt = 0;
  loading = null;
  inflight.clear();
}

// ---------- upstream ----------

async function getJson(url: string, headers: Record<string, string>, service: string): Promise<unknown> {
  let res: Response;
  try {
    res = await fetch(url, {
      headers: { Accept: "application/json", "User-Agent": "MovieTime-backend/1.0", ...headers },
      signal: AbortSignal.timeout(TIMEOUT),
      cache: "no-store",
    });
  } catch {
    throw new UpstreamError(service + "_UNAVAILABLE");
  }
  if (!res.ok) throw new UpstreamError(service + "_HTTP_" + res.status, res.status);
  try { return await res.json(); }
  catch { throw new UpstreamError(service + "_INVALID_RESPONSE"); }
}

function tmdb(credential: Credential, endpoint: string, params: Record<string, string> = {}): Promise<unknown> {
  const url = new URL("https://api.themoviedb.org/3" + endpoint);
  for (const [k, v] of Object.entries(params)) url.searchParams.set(k, v);
  const headers: Record<string, string> = {};
  // v4 read access tokens are JWTs; v3 API keys go in the query string.
  if (credential.value.startsWith("eyJ")) headers.Authorization = "Bearer " + credential.value;
  else url.searchParams.set("api_key", credential.value);
  return getJson(url.toString(), headers, "TMDB");
}

function trakt(credential: Credential, endpoint: string): Promise<unknown> {
  return getJson("https://api.trakt.tv" + endpoint, {
    "trakt-api-version": "2",
    "trakt-api-key": credential.value,
    "Content-Type": "application/json",
  }, "TRAKT");
}

function image(file: unknown, size: string): string | null {
  const p = str(file);
  return p.startsWith("/") ? TMDB_IMAGE + size + p : null;
}

function codeOf(err: unknown): string {
  return err instanceof UpstreamError ? err.code : "INTERNAL_ERROR";
}

async function cinemeta(type: MetaType, id: string): Promise<unknown> {
  try {
    return await getJson("https://v3-cinemeta.strem.io/meta/" + type + "/" + encodeURIComponent(id) + ".json", {}, "CINEMETA");
  } catch (err) {
    if (err instanceof UpstreamError && err.status === 404) return { meta: null };
    throw err;
  }
}

async function findTmdb(credential: Credential, type: MetaType, imdb: string): Promise<number | null> {
  const data = obj(await tmdb(credential, "/find/" + encodeURIComponent(imdb), { external_source: "imdb_id" }));
  const first = obj(arr(type === "movie" ? data.movie_results : data.tv_results)[0]);
  return typeof first.id === "number" && Number.isInteger(first.id) && first.id > 0 ? first.id : null;
}

function knownTmdbId(meta: Obj): number | null {
  const v = meta.moviedb_id;
  const n = typeof v === "number" ? v : typeof v === "string" && /^\d+$/.test(v) ? Number(v) : NaN;
  return Number.isInteger(n) && n > 0 ? n : null;
}

// ---------- person and title identifiers ----------

const LOOKUP_CONCURRENCY = 12;

function positiveId(v: unknown): number | null {
  return typeof v === "number" && Number.isInteger(v) && v > 0 ? v : null;
}

function imdbId(v: unknown, prefix: "tt" | "nm"): string | null {
  const id = str(v);
  return (prefix === "tt" ? /^tt\d+$/ : /^nm\d+$/).test(id) ? id : null;
}

async function pool<T>(items: T[], concurrency: number, work: (item: T) => Promise<void>): Promise<void> {
  let next = 0;
  await Promise.all(Array.from({ length: Math.min(concurrency, items.length) }, async () => {
    while (next < items.length) {
      const item = items[next++];
      await work(item);
    }
  }));
}

type MappingKind = "person" | "movie" | "tv";

function rememberMapping(kind: MappingKind, id: number, imdb: string | null) {
  const now = Date.now();
  mappings.delete(kind + ":" + id);
  mappings.set(kind + ":" + id, { imdb, storedAt: now, expiresAt: now + (imdb ? 7 * PERSON_TTL : PERSON_TTL) });
}

function mapped(kind: MappingKind, id: number): Mapping | null {
  const m = mappings.get(kind + ":" + id);
  return m && m.expiresAt > Date.now() ? m : null;
}

/** Resolves TMDB ids to IMDb ids. The outer request persists all new mappings together. */
async function resolveMappings(
  credential: Credential, kind: MappingKind, ids: number[], deadline: number,
): Promise<{ values: Map<number, string | null>; degraded: boolean }> {
  const values = new Map<number, string | null>();
  let degraded = false;
  await pool([...new Set(ids)], LOOKUP_CONCURRENCY, async (id) => {
    const hit = mapped(kind, id);
    if (hit) { values.set(id, hit.imdb); return; }
    if (Date.now() >= deadline) { degraded = true; values.set(id, null); return; }
    // Deduplicate only within the same profile credential.
    const key = credential.version + "|" + kind + ":" + id;
    let task = mappingInflight.get(key);
    if (!task) {
      task = (async () => {
        for (let attempt = 0; ; attempt++) {
          try {
            const data = obj(await tmdb(credential, "/" + kind + "/" + id + "/external_ids"));
            const imdb = imdbId(data.imdb_id, kind === "person" ? "nm" : "tt");
            rememberMapping(kind, id, imdb);
            return imdb;
          } catch (err) {
            if (err instanceof UpstreamError && err.status === 404) {
              rememberMapping(kind, id, null);
              return null;
            }
            if (err instanceof UpstreamError && (err.status === 429 || err.status >= 500) && attempt < 2 && Date.now() + 1000 < deadline) {
              await new Promise((r) => setTimeout(r, 500 * (attempt + 1)));
              continue;
            }
            throw err;
          }
        }
      })();
      mappingInflight.set(key, task);
    }
    try {
      values.set(id, await task);
    } catch {
      degraded = true;
      values.set(id, null);
    } finally {
      if (mappingInflight.get(key) === task) mappingInflight.delete(key);
    }
  });
  return { values, degraded };
}

// ---------- metadata ----------

function poorDescription(v: unknown): boolean {
  const d = str(v);
  if (!d) return true;
  if (/^(plot unknown|unknown plot|no description( available)?|no overview( available)?|no plot( available)?|n\/a|tbd|tba)[.!]?$/i.test(d)) return true;
  return d.length < 80;
}

function placeholderEpisode(v: unknown): boolean {
  const t = str(v);
  return !t || /^(tba|tbd|unknown|untitled|episode\s*\d+|episodul\s*\d+|ep\.?\s*\d+)[.!]?$/i.test(t);
}

function isRecent(meta: Obj, details: Obj, type: MetaType): boolean {
  const raw = type === "movie"
    ? str(details.release_date) || str(meta.released)
    : str(details.first_air_date) || str(meta.released);
  let t = Date.parse(raw);
  if (!Number.isFinite(t)) {
    const year = /\b(\d{4})\b/.exec(str(meta.year) || str(meta.releaseInfo));
    if (year) t = Date.UTC(Number(year[1]), 0, 1);
  }
  if (!Number.isFinite(t)) return false;
  const cutoff = new Date();
  cutoff.setUTCMonth(cutoff.getUTCMonth() - 12);
  return t >= cutoff.getTime();
}

function episodeNumber(v: unknown): number | null {
  if (typeof v === "number" && Number.isInteger(v)) return v;
  if (typeof v === "string" && /^\d+$/.test(v)) return Number(v);
  return null;
}

function videoCoords(v: Obj): { season: number; number: number } | null {
  const m = /^tt\d+:(\d+):(\d+)$/.exec(str(v.id));
  const season = episodeNumber(v.season) ?? (m ? Number(m[1]) : null);
  const number = episodeNumber(v.episode) ?? episodeNumber(v.number) ?? (m ? Number(m[2]) : null);
  return season !== null && number !== null ? { season, number } : null;
}

function needsEpisodeData(v: Obj): boolean {
  const title = str(v.name) || str(v.title);
  return placeholderEpisode(title) || !(str(v.overview) || str(v.description)) || !str(v.thumbnail);
}

export async function getEnrichedMeta(type: MetaType, id: string, profileId: string | null, credentials: Credentials | null): Promise<unknown> {
  const credential = credentials?.tmdb ?? null;
  if (!profileId || !credential) {
    // Without a TMDB key the original Cinemeta response is returned unchanged.
    return cached("plain:" + type + ":" + id, async () => ({ value: await cinemeta(type, id), ttl: META_TTL }));
  }
  const key = ["meta-v2", profileId, type, id, credential.version].join(":");
  return cached(key, async () => {
    const original = await cinemeta(type, id);
    const base = obj(obj(original).meta);
    if (!Object.keys(base).length) return { value: original, ttl: META_TTL };
    const meta = structuredClone(base);
    let degraded = false;
    const kind = type === "movie" ? "movie" : "tv";
    const params = {
      language: "ro-RO",
      append_to_response: type === "series" ? "aggregate_credits,credits,images" : "credits,images",
      include_image_language: "en,ro,null",
    };

    let details: Obj | null = null;
    let tmdbId = knownTmdbId(meta);
    try {
      if (tmdbId) {
        try {
          details = obj(await tmdb(credential, "/" + kind + "/" + tmdbId, params));
        } catch (err) {
          if (!(err instanceof UpstreamError && err.status === 404)) throw err;
        }
      }
      if (!details) {
        tmdbId = await findTmdb(credential, type, id);
        if (tmdbId) details = obj(await tmdb(credential, "/" + kind + "/" + tmdbId, params));
      }
    } catch {
      degraded = true;
    }

    const soft = <T,>(p: Promise<T>): Promise<T | null> => p.catch((err) => {
      if (!(err instanceof UpstreamError && err.status === 404)) degraded = true;
      return null;
    });

    if (details && tmdbId) {
      const d = details;
      const tid = tmdbId;

      // Description: replace a missing or poor Cinemeta description with Romanian TMDB text, then English.
      if (poorDescription(meta.description)) {
        let description = str(d.overview);
        if (!description) {
          const english = await soft(tmdb(credential, "/" + kind + "/" + tid, { language: "en-US" }));
          description = str(obj(english).overview);
        }
        if (description) meta.description = description;
      }

      // Cast and crew.
      const aggregate = obj(d.aggregate_credits);
      const credits = obj(d.credits);
      const rawCast = arr(aggregate.cast).length ? arr(aggregate.cast) : arr(credits.cast);
      const castEntries = rawCast.map(obj)
        .filter((c) => str(c.name))
        .map((c, i) => ({ c, i }))
        .sort((a, b) => {
          const ao = typeof a.c.order === "number" ? a.c.order : a.i;
          const bo = typeof b.c.order === "number" ? b.c.order : b.i;
          return ao - bo || a.i - b.i;
        });
      const cast: Obj[] = castEntries.map(({ c }) => ({
        name: str(c.name),
        character: str(c.character) || uniq(arr(c.roles).map((r) => str(obj(r).character))).join(" / "),
        photo: image(c.profile_path, "w185"),
        tmdb_id: positiveId(c.id),
      }));

      type Crew = { name: string; tmdb_id: number | null; jobs: string[]; episodes: number; photo: string | null };
      const crewSource = arr(aggregate.crew).length ? arr(aggregate.crew) : arr(credits.crew);
      const crew: Crew[] = crewSource.map(obj).map((c) => ({
        name: str(c.name),
        tmdb_id: positiveId(c.id),
        jobs: [str(c.job), ...arr(c.jobs).map((j) => str(obj(j).job))].filter(Boolean),
        episodes: typeof c.total_episode_count === "number" ? c.total_episode_count : 0,
        photo: image(c.profile_path, "w185"),
      })).filter((c) => c.name);
      crew.sort((a, b) => b.episodes - a.episodes);
      const DIRECTOR_JOBS = ["Director", "Series Director"];
      const WRITER_JOBS = ["Writer", "Screenplay", "Story", "Teleplay", "Creator"];
      const createdBy = arr(d.created_by).map(obj);
      const directors = uniq(crew.filter((c) => c.jobs.some((j) => DIRECTOR_JOBS.includes(j))).map((c) => c.name)).slice(0, 10);
      const writers = uniq([
        ...createdBy.map((c) => str(c.name)),
        ...crew.filter((c) => c.jobs.some((j) => WRITER_JOBS.includes(j))).map((c) => c.name),
      ]).slice(0, 10);

      type PersonRef = { name: string; tmdb_id: number | null; imdb_id?: string | null; photo: string | null; job: string };
      const samePerson = (c: Crew, person: PersonRef) =>
        person.tmdb_id !== null && c.tmdb_id !== null ? c.tmdb_id === person.tmdb_id : c.name === person.name;

      const directorEntries: PersonRef[] = directors.map((name) => {
        const first = crew.find((c) => c.name === name && c.jobs.some((j) => DIRECTOR_JOBS.includes(j)))!;
        const entry: PersonRef = { name, tmdb_id: first.tmdb_id, photo: crew.find((c) => c.name === name)?.photo ?? null, job: "Director" };
        entry.job = uniq(crew.filter((c) => samePerson(c, entry)).flatMap((c) => c.jobs).filter((j) => DIRECTOR_JOBS.includes(j))).join(" / ") || "Director";
        return entry;
      });
      const creators: PersonRef[] = [];
      for (const c of createdBy) {
        if (!str(c.name)) continue;
        const id = positiveId(c.id);
        if (creators.some((x) => id !== null ? x.tmdb_id === id : x.name === str(c.name))) continue;
        creators.push({ name: str(c.name), tmdb_id: id, photo: image(c.profile_path, "w185"), job: "Creator" });
      }
      const writerEntries: PersonRef[] = writers.map((name) => {
        const creator = creators.find((c) => c.name === name);
        const first = creator ?? crew.find((c) => c.name === name && c.jobs.some((j) => WRITER_JOBS.includes(j)))!;
        const entry: PersonRef = {
          name, tmdb_id: first.tmdb_id,
          photo: crew.find((c) => c.name === name)?.photo ?? null,
          job: "Writer",
        };
        const jobs = crew.filter((c) => samePerson(c, entry)).flatMap((c) => c.jobs).filter((j) => WRITER_JOBS.includes(j));
        entry.job = uniq([...(creator ? ["Creator"] : []), ...jobs]).join(" / ") || "Writer";
        return entry;
      });

      const allPeople: Obj[] = [...cast, ...directorEntries, ...writerEntries, ...creators];
      const personIds = allPeople.map((x) => positiveId(x.tmdb_id)).filter((x): x is number => x !== null);
      if (personIds.length) {
        const resolved = await resolveMappings(credential, "person", personIds, Date.now() + 10000);
        if (resolved.degraded) degraded = true;
        for (const x of allPeople) {
          const id = positiveId(x.tmdb_id);
          const imdb = id !== null ? resolved.values.get(id) ?? null : null;
          if (imdb) x.imdb_id = imdb;
        }
      }

      const extras: Obj = { ...obj(meta.app_extras) };
      if (cast.length) {
        // Preserve any additional fields already supplied for the same cast member.
        const previous = arr(extras.cast).map(obj);
        extras.cast = cast.map((c) => {
          const old = previous.find((x) => str(x.name) === c.name);
          return old ? { ...old, ...c } : c;
        });
        meta.cast = cast.map((c) => str(c.name));
      }
      const crewOutput = (list: PersonRef[], previous: unknown): Obj[] => list.map((x) => {
        const old = arr(previous).map(obj).find((p) => str(p.name) === x.name);
        return { ...(old ?? {}), ...x, imdb_id: x.imdb_id ?? null };
      });
      if (directors.length) {
        meta.director = directors;
        extras.directors = crewOutput(directorEntries, extras.directors);
      }
      if (writers.length) {
        meta.writer = writers;
        meta.writers = writers;
        extras.writers = crewOutput(writerEntries, extras.writers);
      }
      if (type === "series" && (creators.length || !("creators" in extras))) {
        extras.creators = crewOutput(creators, extras.creators);
      }
      if (Object.keys(extras).length) meta.app_extras = extras;

      // Backdrop: replace a missing one, and prefer TMDB for titles from the last 12 months.
      const images = obj(d.images);
      const backdrop = image(d.backdrop_path, "w1280")
        ?? image(obj(arr(images.backdrops)[0]).file_path, "w1280");
      if (backdrop && (!str(meta.background) || isRecent(meta, d, type))) meta.background = backdrop;
      if (!str(meta.poster)) {
        const poster = image(d.poster_path, "w500");
        if (poster) meta.poster = poster;
      }

      // Logo: English or Romanian PNG only.
      const logos = arr(images.logos).map(obj)
        .filter((l) => ["en", "ro"].includes(str(l.iso_639_1)) && str(l.file_path).toLowerCase().endsWith(".png"));
      logos.sort((a, b) => {
        const lang = (l: Obj) => (l.iso_639_1 === "ro" ? 0 : 1);
        const score = (l: Obj) => (typeof l.vote_average === "number" ? l.vote_average : 0);
        return lang(a) - lang(b) || score(b) - score(a);
      });
      const logo = image(logos[0]?.file_path, "original");
      if (logo) meta.logo = logo;

      if (!meta.moviedb_id) meta.moviedb_id = tid;

      // Keep Cinemeta's episode list and fill only missing fields.
      if (type === "series" && Array.isArray(meta.videos)) {
        const videos = meta.videos.map((v) => ({ ...obj(v) }));
        const seasons = uniq(videos.filter(needsEpisodeData).map((v) => {
          const c = videoCoords(v);
          return c ? String(c.season) : "";
        })).map(Number).sort((a, b) => a - b).slice(0, 60);

        const seasonData = new Map<number, Map<number, { ro: Obj; en: Obj }>>();
        let next = 0;
        const started = Date.now();
        await Promise.all(Array.from({ length: Math.min(5, seasons.length) }, async () => {
          while (next < seasons.length) {
            const season = seasons[next++];
            if (Date.now() - started > 15000) { degraded = true; continue; }
            const endpoint = "/tv/" + tid + "/season/" + season;
            const ro = await soft(tmdb(credential, endpoint, { language: "ro-RO" }));
            const map = new Map<number, { ro: Obj; en: Obj }>();
            for (const e of arr(obj(ro).episodes).map(obj)) {
              const n = episodeNumber(e.episode_number);
              if (n !== null) map.set(n, { ro: e, en: {} });
            }
            const needEnglish = videos.some((v) => {
              const c = videoCoords(v);
              if (!c || c.season !== season || !needsEpisodeData(v)) return false;
              const e = map.get(c.number)?.ro ?? {};
              return (placeholderEpisode(str(v.name) || str(v.title)) && placeholderEpisode(e.name))
                || (!(str(v.overview) || str(v.description)) && !str(e.overview));
            });
            if (needEnglish) {
              const en = await soft(tmdb(credential, endpoint, { language: "en-US" }));
              for (const e of arr(obj(en).episodes).map(obj)) {
                const n = episodeNumber(e.episode_number);
                if (n === null) continue;
                const entry = map.get(n);
                if (entry) entry.en = e;
                else map.set(n, { ro: {}, en: e });
              }
            }
            seasonData.set(season, map);
          }
        }));

        meta.videos = meta.videos.map((raw) => {
          const v = obj(raw);
          const c = videoCoords(v);
          const e = c ? seasonData.get(c.season)?.get(c.number) : undefined;
          if (!e) return raw;
          const out = { ...v };
          if (placeholderEpisode(str(v.name) || str(v.title))) {
            const title = [str(e.ro.name), str(e.en.name)].find((t) => !placeholderEpisode(t));
            if (title) {
              out.name = title;
              if ("title" in out) out.title = title;
            }
          }
          if (!(str(v.overview) || str(v.description))) {
            const overview = str(e.ro.overview) || str(e.en.overview);
            if (overview) {
              out.overview = overview;
              if ("description" in out) out.description = overview;
            }
          }
          if (!str(v.thumbnail)) {
            const thumb = image(e.ro.still_path, "w500") ?? image(e.en.still_path, "w500");
            if (thumb) out.thumbnail = thumb;
          }
          return out;
        });
      }
    }

    // IMDb rating from MovieTime's shared ratings store.
    if (!str(meta.imdbRating) && !(typeof meta.imdbRating === "number" && meta.imdbRating > 0)) {
      let rating = await storedImdbRating(id);
      const mdb = credentials?.mdblist;
      if (rating === null && mdb) {
        try {
          const r = await getRatings([id], async () => ({ value: mdb.value, quotaId: profileId + ":" + mdb.version }));
          rating = r.items[0]?.ratings.find((x) => x.source === "imdb")?.value ?? null;
        } catch {
          rating = null;
        }
      }
      if (rating !== null && rating > 0) meta.imdbRating = String(rating);
    }

    if (!details) {
      // TMDB could not provide the title: keep Cinemeta, except for a rating that was filled in.
      return { value: { ...obj(original), meta }, ttl: degraded ? DEGRADED_TTL : META_TTL };
    }
    return { value: { ...obj(original), meta }, ttl: degraded ? DEGRADED_TTL : META_TTL };
  });
}

// ---------- reviews ----------

function tmdbReviewsFrom(data: unknown) {
  return arr(obj(data).results).map(obj).filter((r) => str(r.content)).map((r) => {
    const author = obj(r.author_details);
    return {
      author: str(r.author) || str(author.name) || str(author.username) || "Anonymous",
      rating: typeof author.rating === "number" ? author.rating : null,
      content: str(r.content),
      date: str(r.created_at) || str(r.updated_at) || null,
      url: str(r.url) || null,
    };
  });
}

export async function getReviews(type: MetaType, id: string, profileId: string, credentials: Credentials): Promise<unknown> {
  const tc = credentials.tmdb;
  const kc = credentials.trakt;
  const key = ["reviews", profileId, type, id, tc?.version ?? "-", kc?.version ?? "-"].join(":");
  return cached(key, async () => {
    const errors: Record<string, string> = {};
    const tmdbTask = (async () => {
      if (!tc) return { available: false, reviews: [] as ReturnType<typeof tmdbReviewsFrom> };
      try {
        // Prefer the IMDb lookup, which does not depend on Cinemeta.
        const tid = await findTmdb(tc, type, id);
        if (!tid) return { available: true, reviews: [] as ReturnType<typeof tmdbReviewsFrom> };
        const endpoint = "/" + (type === "movie" ? "movie" : "tv") + "/" + tid + "/reviews";
        const [ro, en] = await Promise.allSettled([
          tmdb(tc, endpoint, { language: "ro-RO", page: "1" }),
          tmdb(tc, endpoint, { language: "en-US", page: "1" }),
        ]);
        if (ro.status === "rejected" && en.status === "rejected") throw en.reason;
        const merge = [
          ...(ro.status === "fulfilled" ? arr(obj(ro.value).results) : []),
          ...(en.status === "fulfilled" ? arr(obj(en.value).results) : []),
        ];
        const seen = new Set<string>();
        const unique = merge.filter((r) => {
          const o = obj(r);
          const k = str(o.id) || str(o.author) + "|" + str(o.content);
          if (seen.has(k)) return false;
          seen.add(k);
          return true;
        });
        if (ro.status === "rejected") errors.tmdb = codeOf(ro.reason);
        if (en.status === "rejected") errors.tmdb = codeOf(en.reason);
        return { available: true, reviews: tmdbReviewsFrom({ results: unique }) };
      } catch (err) {
        errors.tmdb = codeOf(err);
        return { available: true, reviews: [] as ReturnType<typeof tmdbReviewsFrom> };
      }
    })();

    const traktTask = (async () => {
      if (!kc) return { available: false, ratings: null, comments: [] as unknown[] };
      const base = "/" + (type === "movie" ? "movies" : "shows") + "/" + encodeURIComponent(id);
      const [rating, comments] = await Promise.allSettled([
        trakt(kc, base + "/ratings"),
        trakt(kc, base + "/comments/likes?limit=20&page=1"),
      ]);
      let ratings: { rating: number | null; votes: number; distribution: Record<string, number> } | null = null;
      if (rating.status === "fulfilled") {
        const r = obj(rating.value);
        const dist = obj(r.distribution);
        const distribution: Record<string, number> = {};
        for (let i = 1; i <= 10; i++) {
          const n = Number(dist[String(i)]);
          distribution[String(i)] = Number.isFinite(n) && n >= 0 ? n : 0;
        }
        ratings = {
          rating: typeof r.rating === "number" ? Math.round(r.rating * 10) / 10 : null,
          votes: typeof r.votes === "number" ? r.votes : 0,
          distribution,
        };
      } else if (!(rating.reason instanceof UpstreamError && rating.reason.status === 404)) {
        errors.trakt_ratings = codeOf(rating.reason);
      }
      let list: unknown[] = [];
      if (comments.status === "fulfilled") {
        list = arr(comments.value).map(obj).filter((c) => str(c.comment)).map((c) => {
          const user = obj(c.user);
          const commentId = typeof c.id === "number" ? c.id : null;
          return {
            id: commentId,
            author: str(user.username) || str(user.name) || "Anonymous",
            content: str(c.comment),
            rating: typeof c.user_rating === "number" ? c.user_rating : null,
            likes: typeof c.likes === "number" ? c.likes : 0,
            spoiler: c.spoiler === true,
            review: c.review === true,
            language: str(c.language) || null,
            date: str(c.created_at) || null,
            url: commentId !== null ? "https://trakt.tv/comments/" + commentId : null,
          };
        });
      } else if (!(comments.reason instanceof UpstreamError && comments.reason.status === 404)) {
        errors.trakt_comments = codeOf(comments.reason);
      }
      return { available: true, ratings, comments: list };
    })();

    const [t, k] = await Promise.all([tmdbTask, traktTask]);
    const failed = Object.keys(errors).length > 0;
    const configured = Boolean(tc || kc);
    return {
      value: { id, type, tmdb: t, trakt: k, errors },
      ttl: !configured ? 0 : failed ? DEGRADED_TTL : REVIEWS_TTL,
    };
  });
}

// ---------- person pages ----------

export class PersonError extends Error {
  status: number;
  constructor(message: string, status: number) { super(message); this.status = status; }
}

type Section = "acting" | "directing" | "writing" | "creator";
type Candidate = {
  key: string;
  tmdbId: number;
  kind: "movie" | "tv";
  name: string;
  year: number | null;
  roles: string[];
  popularity: number;
  tmdbPoster: string | null;
};

const PERSON_LIMIT = 60;

function personSourceError(err: unknown): PersonError {
  if (err instanceof PersonError) return err;
  if (err instanceof UpstreamError && err.status === 404) return new PersonError("Person not found", 404);
  return new PersonError("Unable to load person details", 502);
}

function translationBiography(data: Obj, language: string): string {
  const list = arr(obj(data.translations).translations).map(obj);
  const matches = list.filter((t) => str(t.iso_639_1) === language && str(obj(t.data).biography));
  const preferred = matches.find((t) => str(t.iso_3166_1) === (language === "en" ? "US" : "RO")) ?? matches[0];
  return preferred ? str(obj(preferred.data).biography) : "";
}

export async function getPerson(rawId: string, profileId: string, credentials: Credentials): Promise<unknown> {
  const credential = credentials.tmdb;
  if (!credential) throw new PersonError("No TMDB key is saved for this profile", 409);
  const key = ["person-v1", profileId, rawId, credential.version].join(":");
  return cached(key, async () => {
    let personId: number | null = null;
    let data: Obj;
    try {
      if (/^nm\d+$/.test(rawId)) {
        const found = obj(await tmdb(credential, "/find/" + encodeURIComponent(rawId), { external_source: "imdb_id" }));
        personId = positiveId(obj(arr(found.person_results)[0]).id);
        if (!personId) throw new PersonError("Person not found", 404);
      } else {
        personId = positiveId(Number(rawId));
      }
      if (!personId) throw new PersonError("Person not found", 404);
      data = obj(await tmdb(credential, "/person/" + personId, {
        language: "ro-RO",
        append_to_response: "combined_credits,external_ids,translations",
      }));
    } catch (err) {
      throw personSourceError(err);
    }

    let degraded = false;
    let biography = str(data.biography);
    if (!biography) {
      biography = translationBiography(data, "ro") || translationBiography(data, "en");
    }
    if (!biography) {
      try {
        biography = str(obj(await tmdb(credential, "/person/" + personId, { language: "en-US" })).biography);
      } catch {
        degraded = true;
      }
    }

    const personImdb = imdbId(obj(data.external_ids).imdb_id, "nm") ?? imdbId(data.imdb_id, "nm");
    if (personImdb) rememberMapping("person", personId, personImdb);

    const combined = obj(data.combined_credits);
    const sections: Record<Section, Map<string, Candidate>> = {
      acting: new Map(), directing: new Map(), writing: new Map(), creator: new Map(),
    };

    const add = (section: Section, c: Obj, role: string) => {
      const kind = c.media_type === "movie" ? "movie" : c.media_type === "tv" ? "tv" : null;
      const id = positiveId(c.id);
      if (!kind || !id) return;
      const name = kind === "movie" ? str(c.title) || str(c.original_title) : str(c.name) || str(c.original_name);
      if (!name) return;
      const date = kind === "movie" ? str(c.release_date) : str(c.first_air_date);
      const ym = /^(\d{4})/.exec(date);
      const k = kind + ":" + id;
      const existing = sections[section].get(k);
      if (existing) {
        if (role && !existing.roles.includes(role)) existing.roles.push(role);
        return;
      }
      sections[section].set(k, {
        key: k, tmdbId: id, kind, name,
        year: ym ? Number(ym[1]) : null,
        roles: role ? [role] : [],
        popularity: typeof c.popularity === "number" && Number.isFinite(c.popularity) ? c.popularity : 0,
        tmdbPoster: image(c.poster_path, "w342"),
      });
      const direct = imdbId(c.imdb_id, "tt") ?? imdbId(obj(c.external_ids).imdb_id, "tt");
      if (direct && !mapped(kind, id)) rememberMapping(kind, id, direct);
    };

    for (const c of arr(combined.cast).map(obj)) add("acting", c, str(c.character));
    for (const c of arr(combined.crew).map(obj)) {
      const job = str(c.job);
      const department = str(c.department);
      if (job === "Creator" || job === "Co-Creator") add("creator", c, job);
      if (job === "Director" || job === "Series Director" || job === "Co-Director") add("directing", c, job);
      if (department === "Writing" || ["Writer", "Screenplay", "Story", "Teleplay", "Novel", "Original Story"].includes(job)) {
        add("writing", c, job || "Writer");
      }
    }

    const names: Section[] = ["acting", "directing", "writing", "creator"];
    const sorted = new Map<Section, Candidate[]>();
    for (const name of names) {
      sorted.set(name, [...sections[name].values()].sort((a, b) =>
        b.popularity - a.popularity || (b.year ?? 0) - (a.year ?? 0) || a.name.localeCompare(b.name)));
    }

    // Resolve only as many titles as needed, refilling slots left by titles without an IMDb id.
    const attempted = new Set<string>();
    const deadline = Date.now() + 20000;
    while (attempted.size < 600 && Date.now() < deadline) {
      const need = new Map<string, Candidate>();
      for (const name of names) {
        let count = 0;
        for (const c of sorted.get(name)!) {
          if (count >= PERSON_LIMIT) break;
          const known = mapped(c.kind, c.tmdbId);
          if (known) {
            if (known.imdb) count++;
          } else if (!attempted.has(c.key)) {
            need.set(c.key, c);
            count++;
          }
        }
      }
      if (!need.size) break;
      const batch = [...need.values()].slice(0, 600 - attempted.size);
      for (const c of batch) attempted.add(c.key);
      await Promise.all((["movie", "tv"] as const).map(async (kind) => {
        const ids = batch.filter((c) => c.kind === kind).map((c) => c.tmdbId);
        if (!ids.length) return;
        const result = await resolveMappings(credential, kind, ids, deadline);
        if (result.degraded) degraded = true;
      }));
    }

    const output = {} as Record<Section, Obj[]>;
    for (const name of names) {
      const list: Obj[] = [];
      const seen = new Set<string>();
      for (const c of sorted.get(name)!) {
        if (list.length >= PERSON_LIMIT) break;
        const known = mapped(c.kind, c.tmdbId);
        if (!known) {
          // Stop at an unresolved higher-ranked title only if the time limit prevented loading it.
          if (!attempted.has(c.key)) degraded = true;
          continue;
        }
        if (!known.imdb || seen.has(known.imdb)) continue;
        seen.add(known.imdb);
        const metahub = "https://images.metahub.space/poster/small/" + known.imdb + "/img";
        list.push({
          imdb_id: known.imdb,
          type: c.kind === "movie" ? "movie" : "series",
          name: c.name,
          year: c.year,
          poster: metahub,
          ...(name === "acting" ? { character: c.roles.join(" / ") } : { job: c.roles.join(" / ") }),
          popularity: c.popularity,
        });
      }
      output[name] = list;
    }

    // Metahub does not have a poster for every title; use TMDB when Metahub confirms it is missing.
    const posterItems = new Map<string, { items: Obj[]; fallback: string }>();
    for (const name of names) {
      for (const item of output[name]) {
        const imdb = str(item.imdb_id);
        const c = sorted.get(name)!.find((x) => mapped(x.kind, x.tmdbId)?.imdb === imdb);
        if (!c?.tmdbPoster) continue;
        const entry = posterItems.get(imdb);
        if (entry) entry.items.push(item);
        else posterItems.set(imdb, { items: [item], fallback: c.tmdbPoster });
      }
    }
    const posterDeadline = Date.now() + 5000;
    await pool([...posterItems.entries()], 16, async ([imdb, entry]) => {
      if (Date.now() >= posterDeadline) return;
      try {
        const res = await fetch("https://images.metahub.space/poster/small/" + imdb + "/img", {
          method: "HEAD",
          headers: { "User-Agent": "MovieTime-backend/1.0" },
          signal: AbortSignal.timeout(Math.max(1, Math.min(2500, posterDeadline - Date.now()))),
          cache: "no-store",
        });
        if (res.status === 404 || res.status === 410) {
          for (const item of entry.items) item.poster = entry.fallback;
        }
      } catch {
        // Keep the Metahub URL if its availability could not be checked.
      }
    });

    const value = {
      id: personId,
      imdb_id: personImdb,
      name: str(data.name),
      photo: image(data.profile_path, "w342"),
      biography,
      birthday: str(data.birthday) || null,
      deathday: str(data.deathday) || null,
      place_of_birth: str(data.place_of_birth) || null,
      known_for_department: str(data.known_for_department) || null,
      credits: output,
    };
    return { value, ttl: degraded ? DEGRADED_TTL : PERSON_TTL };
  });
}
