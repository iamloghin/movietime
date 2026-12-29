// Server-side Refract auto-sync: pushes a profile's watch progress/history to its own Refract account.
import { createHash } from "node:crypto";
import { findProfile, nowIso, readDb, updateDb } from "./db";
import { decryptSecret } from "./profile-secrets";
import { deriveWatchStatus } from "./watch-status";
import type { Database, HistoryItem, Profile, RefractProfileState, RefractSyncStatus, RefractTitleState } from "./types";

export const REFRACT_BASE = "https://getrefract.app";
const PROGRESS_THROTTLE_MS = 2 * 60 * 1000;
const MAP_TTL_MS = 30 * 24 * 60 * 60 * 1000;
const MISS_TTL_MS = 24 * 60 * 60 * 1000;
const MAX_ATTEMPTS = 3;
const MAX_WAIT_MS = 10_000;
const REQUEST_TIMEOUT_MS = 15_000;

type Obj = Record<string, unknown>;
const obj = (v: unknown): Obj => (v && typeof v === "object" && !Array.isArray(v) ? (v as Obj) : {});

export type RefractDeps = {
  fetch?: typeof fetch;
  sleep?: (ms: number) => Promise<void>;
  now?: () => number;
};

let deps: Required<RefractDeps> = {
  fetch: (...args) => globalThis.fetch(...args),
  sleep: (ms) => new Promise((r) => setTimeout(r, ms)),
  now: () => Date.now(),
};

/** Test hook: replace network/clock. Pass null to restore defaults. */
export function setRefractDeps(next: RefractDeps | null) {
  deps = {
    fetch: next?.fetch ?? ((...args) => globalThis.fetch(...args)),
    sleep: next?.sleep ?? ((ms) => new Promise((r) => setTimeout(r, ms))),
    now: next?.now ?? (() => Date.now()),
  };
}

// ---------- profile flags ----------

export function hasRefractSecret(db: Database, profileId: string): boolean {
  const id = profileId.toUpperCase();
  return (db.profile_secrets ?? []).some((s) => s.profile_id.toUpperCase() === id && s.provider === "refract");
}

/** Default: enabled whenever the profile has a Refract key saved. */
export function refractSyncEnabled(db: Database, profile: Profile): boolean {
  if (typeof profile.refract_sync_enabled === "boolean") return profile.refract_sync_enabled;
  return hasRefractSecret(db, profile.user_profile_id);
}

export function parseRefractFlag(body: Record<string, unknown>): { present: boolean; value: boolean | null; error?: string } {
  for (const key of ["refract_sync_enabled", "refractSyncEnabled"]) {
    if (Object.prototype.hasOwnProperty.call(body, key) && body[key] !== undefined) {
      const v = body[key];
      if (typeof v === "boolean") return { present: true, value: v };
      if (v === null) return { present: true, value: null }; // reset to default
      return { present: true, value: null, error: "refract_sync_enabled must be a boolean" };
    }
  }
  return { present: false, value: null };
}

function readKey(db: Database, profileId: string): string | null {
  const id = profileId.toUpperCase();
  const secret = (db.profile_secrets ?? []).find((s) => s.profile_id.toUpperCase() === id && s.provider === "refract");
  if (!secret) return null;
  try {
    return decryptSecret(secret);
  } catch {
    return null;
  }
}

// ---------- history item helpers ----------

export type TitleRef =
  | { kind: "movie"; imdb: string; key: string }
  | { kind: "episode"; imdb: string; season: number; number: number; key: string }
  | { kind: "series_without_episode"; imdb: string; key: string }
  | { kind: "unsupported"; key: string };

export function titleRef(item: HistoryItem): TitleRef {
  const rawId = String(item.item_id || "").trim().toLowerCase();
  const type = String(item.item_type || "movie").toLowerCase();
  const isSeries = type === "series" || type === "show" || type === "tv" || /^tt\d+:\d+:\d+$/.test(rawId);
  const m = /^(tt\d+)(?::(\d+):(\d+))?$/.exec(rawId);
  if (!m) return { kind: "unsupported", key: rawId || "?" };
  const imdb = m[1];
  if (!isSeries) return { kind: "movie", imdb, key: "movie:" + imdb };
  let season: number | null = null;
  let number: number | null = null;
  if (m[2] !== undefined && m[3] !== undefined) {
    season = Number(m[2]);
    number = Number(m[3]);
  } else {
    const v = /^tt\d+:(\d+):(\d+)$/.exec(String(item.video_id || "").trim().toLowerCase());
    if (v) {
      season = Number(v[1]);
      number = Number(v[2]);
    } else if (item.season !== null && item.season !== undefined && item.episode !== null && item.episode !== undefined) {
      season = Number(item.season);
      number = Number(item.episode);
    }
  }
  if (season === null || number === null || !Number.isInteger(season) || !Number.isInteger(number) || season < 0 || number < 1) {
    return { kind: "series_without_episode", imdb, key: "show:" + imdb };
  }
  return { kind: "episode", imdb, season, number, key: "episode:" + imdb + ":" + season + ":" + number };
}

function validDate(value: string | null | undefined): string | null {
  if (!value) return null;
  const t = Date.parse(value);
  if (!Number.isFinite(t)) return null;
  if (t > Date.now() + 23 * 60 * 60 * 1000) return null;
  return new Date(t).toISOString();
}

export function watchedAtFor(item: HistoryItem): string {
  return validDate(item.last_watched_at) ?? validDate(item.updated_at) ?? validDate(item.first_watched_at) ?? new Date().toISOString();
}

export function roundToMinute(iso: string): string {
  return new Date(Math.floor(Date.parse(iso) / 60000) * 60000).toISOString();
}

export function movieIdempotencyKey(profileId: string, imdb: string, watchedAt: string): string {
  return createHash("sha256")
    .update(["movietime-refract-movie-v1", profileId.toUpperCase(), imdb.toLowerCase(), roundToMinute(watchedAt)].join("|"))
    .digest("hex");
}

// ---------- Refract HTTP client ----------

class RefractError extends Error {
  code: string;
  status: number;
  constructor(code: string, status: number) {
    super(code);
    this.code = code;
    this.status = status;
  }
}

type Reply = { status: number; body: unknown };

function retryAfterMs(res: Response, attempt: number): number {
  const raw = res.headers.get("retry-after");
  const secs = raw ? Number(raw) : NaN;
  if (Number.isFinite(secs) && secs >= 0) return Math.min(secs * 1000, MAX_WAIT_MS);
  return Math.min(1000 * 2 ** attempt, MAX_WAIT_MS);
}

async function call(key: string, method: string, path: string, body?: unknown, headers?: Record<string, string>): Promise<Reply> {
  let last: RefractError = new RefractError("NETWORK_ERROR", 0);
  for (let attempt = 0; attempt < MAX_ATTEMPTS; attempt++) {
    let res: Response;
    try {
      res = await deps.fetch(REFRACT_BASE + path, {
        method,
        headers: {
          Authorization: "Bearer " + key,
          Accept: "application/json",
          ...(body !== undefined ? { "Content-Type": "application/json" } : {}),
          ...(headers || {}),
        },
        body: body !== undefined ? JSON.stringify(body) : undefined,
        signal: AbortSignal.timeout(REQUEST_TIMEOUT_MS),
      });
    } catch {
      last = new RefractError("NETWORK_ERROR", 0);
      if (attempt < MAX_ATTEMPTS - 1) await deps.sleep(Math.min(1000 * 2 ** attempt, MAX_WAIT_MS));
      continue;
    }
    if (res.status === 429 || res.status >= 500 || res.status === 409) {
      let code = res.status === 429 ? "RATE_LIMITED" : res.status === 409 ? "CONFLICT" : "SERVER_ERROR";
      try {
        const parsed = obj(await res.clone().json());
        if (typeof parsed.code === "string" && /^[A-Z_]{1,64}$/.test(parsed.code)) code = parsed.code;
      } catch {}
      last = new RefractError(code, res.status);
      // 409 IDEMPOTENCY_KEY_IN_USE / CONFLICT: brief wait then retry.
      if (attempt < MAX_ATTEMPTS - 1) await deps.sleep(res.status === 409 ? 1000 : retryAfterMs(res, attempt));
      continue;
    }
    let parsed: unknown = null;
    if (res.status !== 204) {
      try {
        parsed = await res.json();
      } catch {
        parsed = null;
      }
    }
    if (res.status >= 400) {
      const code = obj(parsed).code;
      throw new RefractError(typeof code === "string" && /^[A-Z_]{1,64}$/.test(code) ? code : "HTTP_" + res.status, res.status);
    }
    return { status: res.status, body: parsed };
  }
  throw last;
}

async function listAll(key: string, path: string): Promise<Obj[]> {
  const out: Obj[] = [];
  let cursor: string | null = null;
  for (let page = 0; page < 200; page++) {
    const qs = new URLSearchParams({ limit: "200" });
    if (cursor) qs.set("cursor", cursor);
    const reply = await call(key, "GET", path + "?" + qs.toString());
    const body = obj(reply.body);
    for (const row of Array.isArray(body.data) ? body.data : []) out.push(obj(row));
    cursor = typeof body.next_cursor === "string" && body.next_cursor ? body.next_cursor : null;
    if (!cursor || body.has_more === false) break;
  }
  return out;
}

// ---------- id mapping ----------

type MapUpdates = Record<string, { refract_id: string | null; at: string }>;

function cachedMapping(db: Database, mapKey: string): { hit: boolean; id: string | null } {
  const entry = db.refract_id_map?.[mapKey];
  if (!entry) return { hit: false, id: null };
  const age = Date.now() - Date.parse(entry.at);
  const ttl = entry.refract_id ? MAP_TTL_MS : MISS_TTL_MS;
  if (!Number.isFinite(age) || age > ttl) return { hit: false, id: null };
  return { hit: true, id: entry.refract_id };
}

async function resolveRefractId(db: Database, key: string, kind: "movie" | "show", imdb: string, updates: MapUpdates): Promise<string | null> {
  const mapKey = kind + ":" + imdb;
  if (updates[mapKey]) return updates[mapKey].refract_id;
  const cached = cachedMapping(db, mapKey);
  if (cached.hit) return cached.id;
  const reply = await call(key, "GET", "/v1/search/imdb/" + encodeURIComponent(imdb) + "?type=" + kind);
  const data = obj(reply.body).data;
  const first = Array.isArray(data) && data.length ? obj(data[0]) : null;
  const work = first ? (first.type === "episode" ? obj(first.show) : first) : null;
  const id = work && typeof obj(work.ids).refract === "string" ? (obj(work.ids).refract as string) : null;
  updates[mapKey] = { refract_id: id, at: nowIso() };
  return id;
}

// ---------- per-profile state ----------

function profileState(db: Database, profileId: string): RefractProfileState {
  db.refract_sync = db.refract_sync ?? {};
  const id = profileId.toUpperCase();
  const existing = db.refract_sync[id];
  if (existing) {
    existing.titles = existing.titles ?? {};
    return existing;
  }
  const created: RefractProfileState = { status: emptyStatus(), titles: {} };
  db.refract_sync[id] = created;
  return created;
}

export function emptyStatus(): RefractSyncStatus {
  return {
    last_run_at: null,
    last_success_at: null,
    last_error_at: null,
    last_error_code: null,
    movies_logged: 0,
    movies_duplicate: 0,
    episodes_marked: 0,
    progress_sent: 0,
    unresolved: 0,
    failed: 0,
    last_backfill_at: null,
    last_backfill: null,
  };
}

export function refractStatusView(db: Database, profile: Profile) {
  const state = db.refract_sync?.[profile.user_profile_id.toUpperCase()];
  return {
    refract_key_saved: hasRefractSecret(db, profile.user_profile_id),
    refract_sync_enabled: refractSyncEnabled(db, profile),
    refract_sync_enabled_explicit: typeof profile.refract_sync_enabled === "boolean" ? profile.refract_sync_enabled : null,
    status: { ...emptyStatus(), ...(state?.status ?? {}) },
    tracked_titles: Object.keys(state?.titles ?? {}).length,
  };
}

type Counters = { movies_logged: number; movies_duplicate: number; episodes_marked: number; progress_sent: number; unresolved: number; failed: number; skipped: number };
const zeroCounters = (): Counters => ({ movies_logged: 0, movies_duplicate: 0, episodes_marked: 0, progress_sent: 0, unresolved: 0, failed: 0, skipped: 0 });

type TitleUpdate = { key: string; patch: RefractTitleState };

// ---------- live sync ----------

type Plan =
  | { action: "movie_watched"; ref: Extract<TitleRef, { kind: "movie" }>; item: HistoryItem; watchedAt: string }
  | { action: "episode_watched"; ref: Extract<TitleRef, { kind: "episode" }>; item: HistoryItem; watchedAt: string }
  | { action: "progress"; ref: Extract<TitleRef, { kind: "movie" | "episode" }>; item: HistoryItem; stop: boolean };

function completionMarker(item: HistoryItem, ref: TitleRef): string {
  // A series row moves between episodes: the marker includes the episode so the next finished episode syncs too.
  return ref.key + "|" + (item.times_watched ?? "") + "|" + watchedAtFor(item);
}

/**
 * Decide what to push for the items a client just synced. Pure: reads db, returns a plan.
 */
export function planLiveSync(db: Database, profileId: string, itemIds: string[], before: Map<string, HistoryItem>): Plan[] {
  const id = profileId.toUpperCase();
  const state = db.refract_sync?.[id];
  const plans: Plan[] = [];
  const wanted = new Set(itemIds);
  for (const item of db.history) {
    if (item.user_profile_id.toUpperCase() !== id || !wanted.has(item.item_id)) continue;
    const ref = titleRef(item);
    if (ref.kind !== "movie" && ref.kind !== "episode") continue;
    const status = deriveWatchStatus(item).watch_status;
    const ts = state?.titles?.[ref.key];
    if (status === "completed") {
      const marker = completionMarker(item, ref);
      if (ts?.completed_marker === marker) continue;
      const watchedAt = watchedAtFor(item);
      if (ref.kind === "movie") plans.push({ action: "movie_watched", ref, item, watchedAt });
      else plans.push({ action: "episode_watched", ref, item, watchedAt });
      continue;
    }
    if (status !== "in_progress" || !(item.time_offset > 0) || !(item.duration > 0)) continue;
    const prev = before.get(item.item_id);
    const prevRef = prev ? titleRef(prev) : null;
    // "Stop": the same title is reported again with an unchanged position (a pause/exit report), or it had no prior progress.
    const stop = !!prev && !!prevRef && prevRef.key === ref.key && prev.time_offset === item.time_offset && ts?.last_progress_offset !== item.time_offset;
    const last = ts?.last_progress_at ? Date.parse(ts.last_progress_at) : NaN;
    const due = !Number.isFinite(last) || deps.now() - last >= PROGRESS_THROTTLE_MS;
    if (!due && !stop) continue;
    if (ts?.last_progress_offset === item.time_offset && !stop) continue;
    plans.push({ action: "progress", ref, item, stop });
  }
  return plans;
}

async function pushProgress(key: string, refractId: string, ref: Extract<TitleRef, { kind: "movie" }> | Extract<TitleRef, { kind: "episode" }>, item: HistoryItem, stop: boolean) {
  const position = Math.max(0, Math.round(item.time_offset / 1000));
  const duration = Math.max(1, Math.round(item.duration / 1000));
  const body = { position_seconds: Math.min(position, 604800), duration_seconds: Math.min(duration, 604800), state: stop ? "paused" : "playing" };
  const path = ref.kind === "movie"
    ? "/v1/progress/movies/" + encodeURIComponent(refractId)
    : "/v1/progress/episodes/" + encodeURIComponent(refractId) + "/" + ref.season + "/" + ref.number;
  await call(key, "PUT", path, body);
}

async function logMovie(key: string, profileId: string, refractId: string, imdb: string, watchedAt: string): Promise<"logged" | "duplicate"> {
  const reply = await call(key, "POST", "/v1/history/movies", { movie_id: refractId, watched_at: watchedAt }, {
    "Idempotency-Key": movieIdempotencyKey(profileId, imdb, watchedAt),
  });
  return obj(reply.body).result === "duplicate" ? "duplicate" : "logged";
}

async function markEpisode(key: string, refractId: string, season: number, number: number, watchedAt: string) {
  await call(key, "PUT", "/v1/history/episodes/" + encodeURIComponent(refractId) + "/" + season + "/" + number, { watched_at: watchedAt });
}

function errorCode(err: unknown): string {
  return err instanceof RefractError ? err.code : "INTERNAL_ERROR";
}

async function persist(profileId: string, mapUpdates: MapUpdates, titleUpdates: TitleUpdate[], counters: Counters, lastError: string | null, ran: boolean) {
  await updateDb((db) => {
    if (Object.keys(mapUpdates).length) {
      db.refract_id_map = { ...(db.refract_id_map ?? {}), ...mapUpdates };
    }
    if (!ran) return;
    const state = profileState(db, profileId);
    for (const u of titleUpdates) state.titles[u.key] = { ...(state.titles[u.key] ?? {}), ...u.patch };
    const s = state.status;
    const at = nowIso();
    s.last_run_at = at;
    s.movies_logged += counters.movies_logged;
    s.movies_duplicate += counters.movies_duplicate;
    s.episodes_marked += counters.episodes_marked;
    s.progress_sent += counters.progress_sent;
    s.unresolved += counters.unresolved;
    s.failed += counters.failed;
    if (lastError) {
      s.last_error_at = at;
      s.last_error_code = lastError;
    } else if (counters.failed === 0) {
      s.last_success_at = at;
    }
  });
}

/** Runs the live sync for the items just ingested. Never throws. */
export async function runLiveSync(profileId: string, itemIds: string[], before: Map<string, HistoryItem>): Promise<void> {
  const id = profileId.toUpperCase();
  try {
    const db = await readDb();
    const profile = findProfile(db, id);
    if (!profile || !profile.is_active || !refractSyncEnabled(db, profile)) return;
    const key = readKey(db, id);
    if (!key) return;
    const plans = planLiveSync(db, id, itemIds, before);
    if (!plans.length) return;
    const counters = zeroCounters();
    const mapUpdates: MapUpdates = {};
    const titleUpdates: TitleUpdate[] = [];
    let lastError: string | null = null;
    for (const plan of plans) {
      const ref = plan.ref;
      try {
        const refractId = await resolveRefractId(db, key, ref.kind === "movie" ? "movie" : "show", ref.imdb, mapUpdates);
        if (!refractId) {
          counters.unresolved++;
          continue;
        }
        if (plan.action === "movie_watched") {
          const r = await logMovie(key, id, refractId, ref.imdb, plan.watchedAt);
          if (r === "duplicate") counters.movies_duplicate++;
          else counters.movies_logged++;
          titleUpdates.push({ key: ref.key, patch: { completed_marker: completionMarker(plan.item, ref), synced_at: nowIso() } });
        } else if (plan.action === "episode_watched") {
          await markEpisode(key, refractId, plan.ref.season, plan.ref.number, plan.watchedAt);
          counters.episodes_marked++;
          titleUpdates.push({ key: ref.key, patch: { completed_marker: completionMarker(plan.item, ref), synced_at: nowIso() } });
        } else {
          await pushProgress(key, refractId, ref, plan.item, plan.stop);
          counters.progress_sent++;
          titleUpdates.push({ key: ref.key, patch: { last_progress_at: new Date(deps.now()).toISOString(), last_progress_offset: plan.item.time_offset } });
        }
      } catch (err) {
        counters.failed++;
        lastError = errorCode(err);
        // Auth problems will fail every item; stop early.
        if (lastError === "INVALID_TOKEN" || lastError === "INSUFFICIENT_SCOPE") break;
      }
    }
    await persist(id, mapUpdates, titleUpdates, counters, lastError, true);
  } catch {
    // Never log request data or secrets.
    try {
      await persist(id, {}, [], { ...zeroCounters(), failed: 1 }, "INTERNAL_ERROR", true);
    } catch {}
  }
}

/** Snapshot of the profile's history rows before an upsert, keyed by item_id. */
export function snapshotHistory(db: Database, profileId: string): Map<string, HistoryItem> {
  const id = profileId.toUpperCase();
  const map = new Map<string, HistoryItem>();
  for (const h of db.history) if (h.user_profile_id.toUpperCase() === id) map.set(h.item_id, { ...h });
  return map;
}

export function shouldScheduleSync(db: Database, profile: Profile): boolean {
  return profile.is_active && hasRefractSecret(db, profile.user_profile_id) && refractSyncEnabled(db, profile);
}

// ---------- backfill ----------

export type BackfillReport = {
  profile_id: string;
  dry_run: boolean;
  candidates: number;
  sent: number;
  already_present: number;
  unresolved: number;
  failed: number;
  sent_items: { title: string; kind: string; ref: string; watched_at: string }[];
  already_present_items: { title: string; kind: string; ref: string }[];
  unresolved_items: { title: string; item_id: string; reason: string }[];
  failed_items: { title: string; ref: string; error: string }[];
};


export async function runBackfill(profileId: string, opts: { dryRun?: boolean } = {}): Promise<{ ok: true; report: BackfillReport } | { ok: false; status: number; error: string }> {
  const id = profileId.toUpperCase();
  const db = await readDb();
  const profile = findProfile(db, id);
  if (!profile) return { ok: false, status: 404, error: "Profile not found" };
  const key = readKey(db, id);
  if (!key) return { ok: false, status: 409, error: hasRefractSecret(db, id) ? "Refract key cannot be decrypted" : "No Refract key saved for this profile" };

  const report: BackfillReport = {
    profile_id: id, dry_run: !!opts.dryRun, candidates: 0, sent: 0, already_present: 0, unresolved: 0, failed: 0,
    sent_items: [], already_present_items: [], unresolved_items: [], failed_items: [],
  };
  const counters = zeroCounters();
  const mapUpdates: MapUpdates = {};
  const titleUpdates: TitleUpdate[] = [];
  let lastError: string | null = null;

  let moviePlays: Obj[];
  let episodeWatches: Obj[];
  try {
    moviePlays = await listAll(key, "/v1/history/movies");
    episodeWatches = await listAll(key, "/v1/history/episodes");
  } catch (err) {
    return { ok: false, status: 502, error: "Could not read Refract history (" + errorCode(err) + ")" };
  }
  const moviesByImdb = new Map<string, Obj[]>();
  const moviesByRefract = new Map<string, Obj[]>();
  for (const play of moviePlays) {
    const ids = obj(obj(play.movie).ids);
    if (typeof ids.imdb === "string") moviesByImdb.set(ids.imdb.toLowerCase(), [...(moviesByImdb.get(ids.imdb.toLowerCase()) ?? []), play]);
    if (typeof ids.refract === "string") moviesByRefract.set(ids.refract, [...(moviesByRefract.get(ids.refract) ?? []), play]);
  }
  const episodes = new Set<string>();
  for (const w of episodeWatches) {
    const ids = obj(obj(w.show).ids);
    const ep = obj(w.episode);
    const se = ep.season + ":" + ep.number;
    if (typeof ids.imdb === "string") episodes.add(ids.imdb.toLowerCase() + ":" + se);
    if (typeof ids.refract === "string") episodes.add(ids.refract + ":" + se);
  }

  const rows = db.history.filter((h) => h.user_profile_id.toUpperCase() === id && deriveWatchStatus(h).watch_status === "completed");
  for (const item of rows) {
    const ref = titleRef(item);
    const title = item.name || item.item_id;
    report.candidates++;
    if (ref.kind === "unsupported") {
      report.unresolved++;
      report.unresolved_items.push({ title, item_id: item.item_id, reason: "no IMDb id" });
      continue;
    }
    if (ref.kind === "series_without_episode") {
      report.unresolved++;
      report.unresolved_items.push({ title, item_id: item.item_id, reason: "series marked watched without a season/episode" });
      continue;
    }
    const watchedAt = watchedAtFor(item);
    const label = ref.kind === "movie" ? ref.imdb : ref.imdb + " S" + ref.season + "E" + ref.number;
    try {
      const refractId = await resolveRefractId(db, key, ref.kind === "movie" ? "movie" : "show", ref.imdb, mapUpdates);
      if (!refractId) {
        report.unresolved++;
        report.unresolved_items.push({ title, item_id: item.item_id, reason: "not found on Refract (" + label + ")" });
        continue;
      }
      if (ref.kind === "movie") {
        const plays = [...(moviesByImdb.get(ref.imdb) ?? []), ...(moviesByRefract.get(refractId) ?? [])];
        if (plays.length) {
          report.already_present++;
          report.already_present_items.push({ title, kind: "movie", ref: label });
          if (!opts.dryRun) titleUpdates.push({ key: ref.key, patch: { completed_marker: completionMarker(item, ref), synced_at: nowIso() } });
          continue;
        }
        if (!opts.dryRun) {
          const r = await logMovie(key, id, refractId, ref.imdb, watchedAt);
          if (r === "duplicate") {
            report.already_present++;
            report.already_present_items.push({ title, kind: "movie", ref: label });
            counters.movies_duplicate++;
          } else {
            report.sent++;
            report.sent_items.push({ title, kind: "movie", ref: label, watched_at: watchedAt });
            counters.movies_logged++;
          }
          moviesByImdb.set(ref.imdb, [{ watched_at: null }]);
        } else {
          report.sent++;
          report.sent_items.push({ title, kind: "movie", ref: label, watched_at: watchedAt });
        }
        if (!opts.dryRun) titleUpdates.push({ key: ref.key, patch: { completed_marker: completionMarker(item, ref), synced_at: nowIso() } });
      } else {
        const se = ref.season + ":" + ref.number;
        if (episodes.has(ref.imdb + ":" + se) || episodes.has(refractId + ":" + se)) {
          report.already_present++;
          report.already_present_items.push({ title, kind: "episode", ref: label });
          if (!opts.dryRun) titleUpdates.push({ key: ref.key, patch: { completed_marker: completionMarker(item, ref), synced_at: nowIso() } });
          continue;
        }
        if (!opts.dryRun) {
          await markEpisode(key, refractId, ref.season, ref.number, watchedAt);
          counters.episodes_marked++;
        }
        episodes.add(ref.imdb + ":" + se);
        report.sent++;
        report.sent_items.push({ title, kind: "episode", ref: label, watched_at: watchedAt });
        if (!opts.dryRun) titleUpdates.push({ key: ref.key, patch: { completed_marker: completionMarker(item, ref), synced_at: nowIso() } });
      }
    } catch (err) {
      const code = errorCode(err);
      report.failed++;
      report.failed_items.push({ title, ref: label, error: code });
      counters.failed++;
      lastError = code;
      if (code === "INVALID_TOKEN" || code === "INSUFFICIENT_SCOPE") break;
    }
  }
  if (!opts.dryRun) {
    counters.unresolved = report.unresolved;
    await updateDb((current) => {
      if (Object.keys(mapUpdates).length) current.refract_id_map = { ...(current.refract_id_map ?? {}), ...mapUpdates };
      const state = profileState(current, id);
      for (const u of titleUpdates) state.titles[u.key] = { ...(state.titles[u.key] ?? {}), ...u.patch };
      const s = state.status;
      const at = nowIso();
      s.last_run_at = at;
      s.movies_logged += counters.movies_logged;
      s.movies_duplicate += counters.movies_duplicate;
      s.episodes_marked += counters.episodes_marked;
      s.failed += counters.failed;
      if (lastError) {
        s.last_error_at = at;
        s.last_error_code = lastError;
      } else {
        s.last_success_at = at;
      }
      s.last_backfill_at = at;
      s.last_backfill = {
        candidates: report.candidates, sent: report.sent, already_present: report.already_present,
        unresolved: report.unresolved, failed: report.failed,
        unresolved_titles: report.unresolved_items.map((u) => u.title + " (" + u.reason + ")").slice(0, 200),
      };
    });
  } else if (Object.keys(mapUpdates).length) {
    await updateDb((current) => {
      current.refract_id_map = { ...(current.refract_id_map ?? {}), ...mapUpdates };
    });
  }
  return { ok: true, report };
}
