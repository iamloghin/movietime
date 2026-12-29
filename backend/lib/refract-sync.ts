// Server-side Refract auto-sync: pushes a profile's watch progress/history to its own Refract account.
import { createHash, createHmac, timingSafeEqual } from "node:crypto";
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
  bulkBudgetMs?: number;
  continueLater?: (profileId: string) => Promise<void>;
};

let deps: Required<RefractDeps> = {
  fetch: (...args) => globalThis.fetch(...args),
  sleep: (ms) => new Promise((r) => setTimeout(r, ms)),
  now: () => Date.now(),
  bulkBudgetMs: 210_000,
  continueLater: async (profileId) => requestContinuation(profileId),
};

/** Test hook: replace network/clock. Pass null to restore defaults. */
export function setRefractDeps(next: RefractDeps | null) {
  deps = {
    fetch: next?.fetch ?? ((...args) => globalThis.fetch(...args)),
    sleep: next?.sleep ?? ((ms) => new Promise((r) => setTimeout(r, ms))),
    now: next?.now ?? (() => Date.now()),
    bulkBudgetMs: next?.bulkBudgetMs ?? 210_000,
    continueLater: next?.continueLater ?? (next ? async () => {} : async (profileId) => requestContinuation(profileId)),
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

async function call(key: string, method: string, path: string, body?: unknown, headers?: Record<string, string>, bulk?: BulkCtx): Promise<Reply> {
  let last: RefractError = new RefractError("NETWORK_ERROR", 0);
  const attempts = bulk ? 6 : MAX_ATTEMPTS;
  for (let attempt = 0; attempt < attempts; attempt++) {
    if (bulk) await bulkGate(bulk);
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
    if (bulk) observeRateLimit(res, bulk);
    if (res.status === 429 || res.status >= 500 || res.status === 409) {
      let code = res.status === 429 ? "RATE_LIMITED" : res.status === 409 ? "CONFLICT" : "SERVER_ERROR";
      try {
        const parsed = obj(await res.clone().json());
        if (typeof parsed.code === "string" && /^[A-Z_]{1,64}$/.test(parsed.code)) code = parsed.code;
      } catch {}
      last = new RefractError(code, res.status);
      if (bulk) {
        // Whole-series sync honors the full Retry-After; the window can be up to a minute.
        const wait = res.status === 409 ? 1000 * (attempt + 1)
          : res.status === 429 && !res.headers.get("retry-after") ? 60_000
          : fullRetryAfterMs(res, attempt);
        if (res.status === 429) bulk.pauseUntil = Math.max(bulk.pauseUntil, deps.now() + wait);
        if (attempt < attempts - 1) {
          if (res.status === 429) await bulkGate(bulk);
          else await bulkWait(bulk, wait);
        } else if (res.status === 429) {
          bulk.halted = "RATE_LIMITED";
        }
        continue;
      }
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

async function listAll(key: string, path: string, bulk?: BulkCtx): Promise<Obj[]> {
  const out: Obj[] = [];
  let cursor: string | null = null;
  for (let page = 0; page < 200; page++) {
    const qs = new URLSearchParams({ limit: "200" });
    if (cursor) qs.set("cursor", cursor);
    const reply = await call(key, "GET", path + "?" + qs.toString(), undefined, undefined, bulk);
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
    pending_series: Object.values(state?.titles ?? {}).filter((t) => t.series_pending).length,
  };
}

type Counters = { movies_logged: number; movies_duplicate: number; episodes_marked: number; progress_sent: number; unresolved: number; failed: number; skipped: number };
const zeroCounters = (): Counters => ({ movies_logged: 0, movies_duplicate: 0, episodes_marked: 0, progress_sent: 0, unresolved: 0, failed: 0, skipped: 0 });

type TitleUpdate = { key: string; patch: RefractTitleState };

// ---------- live sync ----------

type Plan =
  | { action: "movie_watched"; ref: Extract<TitleRef, { kind: "movie" }>; item: HistoryItem; watchedAt: string }
  | { action: "episode_watched"; ref: Extract<TitleRef, { kind: "episode" }>; item: HistoryItem; watchedAt: string }
  | { action: "series_watched"; ref: Extract<TitleRef, { kind: "series_without_episode" }>; item: HistoryItem; watchedAt: string }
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
    if (ref.kind === "series_without_episode") {
      if (deriveWatchStatus(item).watch_status !== "completed") continue;
      const ts = state?.titles?.[ref.key];
      const prev = before.get(item.item_id);
      const marker = completionMarker(item, ref);
      const newlyMarked = !!prev && deriveWatchStatus(prev).watch_status !== "completed";
      if (!ts?.series_pending && ts?.completed_marker) {
        if (ts.completed_marker === marker) continue;
        // Routine re-uploads of an already synced whole series must not repeat the work.
        if (prev && !newlyMarked && titleRef(prev).key === ref.key && (item.times_watched ?? 0) <= (prev.times_watched ?? 0)) continue;
      }
      const profile = findProfile(db, id);
      plans.push({ action: "series_watched", ref, item, watchedAt: profile ? seriesWatchedAt(item, profile) : watchedAtFor(item) });
      continue;
    }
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

export async function runLiveSync(profileId: string, itemIds: string[], before: Map<string, HistoryItem>, resumeOnly = false): Promise<void> {
  const id = profileId.toUpperCase();
  try {
    const db = await readDb();
    const profile = findProfile(db, id);
    if (!profile || !profile.is_active || !refractSyncEnabled(db, profile)) return;
    const key = readKey(db, id);
    if (!key) return;
    const plans = resumeOnly ? [] : planLiveSync(db, id, itemIds, before);

    // Resume whole series left unfinished by an earlier invocation.
    const titles = db.refract_sync?.[id]?.titles ?? {};
    const stalePending: string[] = [];
    for (const [titleKey, t] of Object.entries(titles)) {
      if (!t.series_pending) continue;
      if (plans.some((p) => p.ref.key === titleKey)) continue;
      const item = db.history.find((h) => h.user_profile_id.toUpperCase() === id && titleRef(h).key === titleKey && deriveWatchStatus(h).watch_status === "completed");
      if (!item) { stalePending.push(titleKey); continue; }
      const ref = titleRef(item);
      if (ref.kind === "series_without_episode") plans.push({ action: "series_watched", ref, item, watchedAt: seriesWatchedAt(item, profile) });
    }
    if (stalePending.length) {
      await updateDb((current) => {
        const st = profileState(current, id);
        for (const k of stalePending) if (st.titles[k]) st.titles[k] = { ...st.titles[k], series_pending: false };
      });
    }
    if (!plans.length) return;
    const counters = zeroCounters();
    const mapUpdates: MapUpdates = {};
    const titleUpdates: TitleUpdate[] = [];
    let lastError: string | null = null;

    // Queue whole series durably before doing any work, so they survive a timeout or a concurrent run.
    const seriesPlans = plans.filter((p): p is Extract<Plan, { action: "series_watched" }> => p.action === "series_watched");
    if (seriesPlans.length) {
      await updateDb((current) => {
        if (!findProfile(current, id)) return;
        const st = profileState(current, id);
        for (const p of seriesPlans) st.titles[p.ref.key] = { ...st.titles[p.ref.key], series_pending: true };
      });
    }

    for (const plan of plans) {
      if (plan.action === "series_watched") continue;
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
    const regularCount = plans.length - seriesPlans.length;
    if (regularCount > 0 || !seriesPlans.length) await persist(id, mapUpdates, titleUpdates, counters, lastError, true);
    if (seriesPlans.length) {
      if (fatalCode(lastError ?? "")) return;
      await processSeriesQueue(id, profile, key, seriesPlans.map((p) => p.item));
    }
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


// ---------- whole series ----------

type SeriesRef = Extract<TitleRef, { kind: "series_without_episode" }>;

export type SeriesSyncResult = {
  title: string;
  item_id: string;
  imdb: string;
  watched_at: string;
  total: number;
  marked: number;
  already_present: number;
  failed: number;
  pending: number;
  library_status: string | null;
  library_updated: boolean;
  complete: boolean;
  error: string | null;
  errors: { season: number; number: number; error: string }[];
};

type BulkCtx = { deadline: number; pauseUntil: number; halted: string | null };
const SERIES_CONCURRENCY = 4;
const BULK_BUDGET_MS = 210_000;
const LEASE_MS = 330_000;

function newBulk(budgetMs?: number): BulkCtx {
  return { deadline: deps.now() + (budgetMs ?? deps.bulkBudgetMs), pauseUntil: 0, halted: null };
}

function fullRetryAfterMs(res: Response, attempt: number): number {
  const raw = res.headers.get("retry-after");
  if (raw) {
    const secs = Number(raw);
    if (Number.isFinite(secs) && secs >= 0) return secs * 1000;
    const date = Date.parse(raw);
    if (Number.isFinite(date)) return Math.max(0, date - deps.now());
  }
  return Math.min(1000 * 2 ** attempt, 8000);
}

function observeRateLimit(res: Response, bulk: BulkCtx) {
  const h = res.headers.get("ratelimit");
  if (!h) return;
  const remaining = /(?:^|[;,\s])r=(\d+)/.exec(h);
  const reset = /(?:^|[;,\s])t=(\d+)/.exec(h);
  if (remaining && Number(remaining[1]) <= 3) {
    const seconds = reset ? Number(reset[1]) : 60;
    bulk.pauseUntil = Math.max(bulk.pauseUntil, deps.now() + (seconds + 1) * 1000);
  }
}

async function bulkWait(bulk: BulkCtx, wait: number) {
  if (wait <= 0) return;
  if (deps.now() + wait >= bulk.deadline) throw new RefractError("TIME_BUDGET", 0);
  await deps.sleep(wait);
}

async function bulkGate(bulk: BulkCtx) {
  if (bulk.halted) throw new RefractError(bulk.halted, 0);
  if (deps.now() >= bulk.deadline) throw new RefractError("TIME_BUDGET", 0);
  const until = bulk.pauseUntil;
  if (until > deps.now()) {
    await bulkWait(bulk, until - deps.now());
    if (bulk.pauseUntil === until) bulk.pauseUntil = 0;
  }
  if (bulk.halted) throw new RefractError(bulk.halted, 0);
}

function integer(v: unknown): number | null {
  if (typeof v === "number" && Number.isInteger(v)) return v;
  if (typeof v === "string" && /^\d+$/.test(v.trim())) return Number(v.trim());
  return null;
}

/** Refract exposes no episode-list endpoint; Cinemeta supplies the episode list and air dates. */
async function airedEpisodes(imdb: string): Promise<{ season: number; number: number }[]> {
  let last = "CINEMETA_UNAVAILABLE";
  for (let attempt = 0; attempt < 3; attempt++) {
    try {
      const res = await deps.fetch("https://v3-cinemeta.strem.io/meta/series/" + encodeURIComponent(imdb) + ".json", {
        headers: { Accept: "application/json", "User-Agent": "MovieTime-backend/1.0" },
        signal: AbortSignal.timeout(REQUEST_TIMEOUT_MS),
      });
      if (res.status === 404) return [];
      if (res.ok) {
        const meta = obj(obj(await res.json()).meta);
        const videos = Array.isArray(meta.videos) ? meta.videos : [];
        const out = new Map<string, { season: number; number: number }>();
        for (const raw of videos) {
          const v = obj(raw);
          const parsed = /^tt\d+:(\d+):(\d+)$/.exec(typeof v.id === "string" ? v.id : "");
          const season = integer(v.season) ?? (parsed ? Number(parsed[1]) : null);
          const number = integer(v.episode) ?? integer(v.number) ?? (parsed ? Number(parsed[2]) : null);
          if (season === null || number === null || season < 1 || number < 1) continue;
          const released = typeof v.released === "string" && v.released ? v.released : typeof v.firstAired === "string" ? v.firstAired : "";
          const at = released ? Date.parse(released) : NaN;
          if (!Number.isFinite(at) || at > deps.now()) continue;
          out.set(season + ":" + number, { season, number });
        }
        return [...out.values()].sort((a, b) => a.season - b.season || a.number - b.number);
      }
      last = "CINEMETA_HTTP_" + res.status;
      if (res.status !== 429 && res.status < 500) break;
      if (attempt < 2) await deps.sleep(Math.min(fullRetryAfterMs(res, attempt), 5000));
      continue;
    } catch {
      last = "CINEMETA_UNAVAILABLE";
    }
    if (attempt < 2) await deps.sleep(1000 * (attempt + 1));
  }
  throw new RefractError(last, 0);
}

function seriesWatchedAt(item: HistoryItem, profile: Profile): string {
  return validDate(item.last_watched_at) ?? validDate(item.updated_at) ?? validDate(item.first_watched_at)
    ?? validDate(profile.updated_at) ?? new Date().toISOString();
}

function episodeIndex(rows: Obj[]): Set<string> {
  const set = new Set<string>();
  for (const w of rows) {
    const ids = obj(obj(w.show).ids);
    const ep = obj(w.episode);
    const se = ep.season + ":" + ep.number;
    if (typeof ids.imdb === "string") set.add(ids.imdb.toLowerCase() + ":" + se);
    if (typeof ids.refract === "string") set.add(ids.refract + ":" + se);
  }
  return set;
}

async function acquireBulk(profileId: string): Promise<string | null> {
  const owner = crypto.randomUUID();
  return updateDb((db) => {
    if (!findProfile(db, profileId)) return null;
    const state = profileState(db, profileId);
    if (state.bulk_lease && state.bulk_lease.until > deps.now()) return null;
    state.bulk_lease = { owner, until: deps.now() + LEASE_MS };
    return owner;
  });
}

async function releaseBulk(profileId: string, owner: string | null) {
  if (!owner) return;
  try {
    await updateDb((db) => {
      const state = db.refract_sync?.[profileId.toUpperCase()];
      if (state?.bulk_lease?.owner === owner) delete state.bulk_lease;
    });
  } catch {}
}

function hasPendingSeries(db: Database, profileId: string): boolean {
  const titles = db.refract_sync?.[profileId.toUpperCase()]?.titles ?? {};
  return Object.values(titles).some((t) => t.series_pending === true);
}

const fatalCode = (code: string) => code === "INVALID_TOKEN" || code === "INSUFFICIENT_SCOPE";

async function syncWholeSeries(
  key: string, item: HistoryItem, ref: SeriesRef, refractId: string, episodes: Set<string>,
  watchedAt: string, bulk: BulkCtx, dryRun = false,
): Promise<SeriesSyncResult> {
  const result: SeriesSyncResult = {
    title: item.name || item.item_id, item_id: item.item_id, imdb: ref.imdb, watched_at: watchedAt,
    total: 0, marked: 0, already_present: 0, failed: 0, pending: 0,
    library_status: null, library_updated: false, complete: false, error: null, errors: [],
  };
  let list: { season: number; number: number }[];
  try {
    list = await airedEpisodes(ref.imdb);
  } catch (err) {
    result.error = errorCode(err);
    throw err;
  }
  result.total = list.length;
  if (!list.length) {
    result.error = "NO_AIRED_EPISODES";
    return result;
  }
  const missing: typeof list = [];
  for (const ep of list) {
    const se = ep.season + ":" + ep.number;
    if (episodes.has(ref.imdb + ":" + se) || episodes.has(refractId + ":" + se)) result.already_present++;
    else missing.push(ep);
  }

  if (dryRun) {
    result.marked = missing.length;
    try {
      const lib = await call(key, "GET", "/v1/library/" + encodeURIComponent(refractId));
      const current = obj(lib.body).status;
      result.library_status = typeof current === "string" ? current : null;
    } catch (err) {
      if (!(err instanceof RefractError && err.status === 404)) result.error = errorCode(err);
    }
    result.library_updated = result.library_status !== "completed" && result.library_status !== "up_to_date";
    result.complete = !result.error;
    return result;
  }

  let next = 0;
  const defer = (code: string) => code === "TIME_BUDGET" || code === "RATE_LIMITED";
  await Promise.all(Array.from({ length: Math.min(SERIES_CONCURRENCY, missing.length) }, async () => {
    while (next < missing.length) {
      const ep = missing[next++];
      try {
        await bulkGate(bulk);
        const reply = await call(key, "PUT",
          "/v1/history/episodes/" + encodeURIComponent(refractId) + "/" + ep.season + "/" + ep.number,
          { watched_at: watchedAt }, undefined, bulk);
        if (reply.status === 200) result.already_present++;
        else result.marked++;
        episodes.add(ref.imdb + ":" + ep.season + ":" + ep.number);
        episodes.add(refractId + ":" + ep.season + ":" + ep.number);
      } catch (err) {
        const code = errorCode(err);
        if (fatalCode(code)) {
          bulk.halted = code;
          result.pending++;
          result.error = code;
        } else if (defer(code)) {
          result.pending++;
          if (code === "RATE_LIMITED") result.error = code;
        } else {
          result.failed++;
          result.error = code;
          if (result.errors.length < 20) result.errors.push({ season: ep.season, number: ep.number, error: code });
        }
      }
    }
  }));
  if (result.pending || bulk.halted) return result;

  try {
    let current: string | null = null;
    const done = (status: unknown) => status === "completed" || status === "up_to_date";
    const path = "/v1/library/" + encodeURIComponent(refractId);
    try {
      const lib = await call(key, "GET", path, undefined, undefined, bulk);
      const status = obj(lib.body).status;
      current = typeof status === "string" ? status : null;
    } catch (err) {
      if (!(err instanceof RefractError && err.status === 404)) throw err;
    }
    if (!done(current)) {
      const reply = await call(key, "PUT", path, { status: "completed" }, undefined, bulk);
      result.library_updated = true;
      let actual = obj(reply.body).status;
      // Refract calls a continuing show "up_to_date" when every aired episode has been watched.
      if (typeof actual === "string" && !done(actual)) {
        const fallback = await call(key, "PUT", path, { status: "up_to_date" }, undefined, bulk);
        actual = obj(fallback.body).status;
      }
      if (typeof actual === "string" && !done(actual)) {
        result.library_status = actual;
        throw new RefractError("LIBRARY_STATUS_NOT_COMPLETED", 0);
      }
      current = typeof actual === "string" ? actual : "completed";
    }
    result.library_status = current;
    result.complete = result.failed === 0;
  } catch (err) {
    const code = errorCode(err);
    result.error = code;
    if (fatalCode(code)) bulk.halted = code;
    if (defer(code)) result.pending = 0;
    if (code === "TIME_BUDGET" || code === "RATE_LIMITED") result.complete = false;
  }
  return result;
}

function deferredSeries(result: SeriesSyncResult): boolean {
  return result.pending > 0 || result.error === "TIME_BUDGET" || result.error === "RATE_LIMITED";
}

/** Processes queued whole series for a profile under a lease. */
async function processSeriesQueue(id: string, profile: Profile, key: string, items: HistoryItem[]): Promise<void> {
  const owner = await acquireBulk(id);
  if (!owner) return; // The running job, or a later invocation, picks up the queued series.
  let continueNeeded = false;
  try {
    const db = await readDb();
    const bulk = newBulk();
    const counters = zeroCounters();
    const mapUpdates: MapUpdates = {};
    const titleUpdates: TitleUpdate[] = [];
    let lastError: string | null = null;
    let index: Set<string> | null = null;
    try {
      index = episodeIndex(await listAll(key, "/v1/history/episodes", bulk));
    } catch (err) {
      lastError = errorCode(err);
      if (lastError !== "TIME_BUDGET") counters.failed++;
      // The series remain queued. Wait for the rate-limit window before handing off.
      if (lastError === "TIME_BUDGET") {
        continueNeeded = true;
      } else if (lastError === "RATE_LIMITED") {
        const remaining = bulk.pauseUntil - deps.now();
        const wait = Math.min(Math.max(remaining, 0), 60_000);
        if (wait > 0 && deps.now() + wait < bulk.deadline + 30_000) {
          await deps.sleep(wait);
          continueNeeded = true;
        }
      }
    }
    if (index) {
      for (const original of items) {
        const ref = titleRef(original);
        if (ref.kind !== "series_without_episode") continue;
        let result: SeriesSyncResult | null = null;
        try {
          if (bulk.halted) throw new RefractError(bulk.halted, 0);
          if (deps.now() >= bulk.deadline) throw new RefractError("TIME_BUDGET", 0);
          const refractId = await resolveRefractId(db, key, "show", ref.imdb, mapUpdates);
          if (!refractId) {
            counters.unresolved++;
            titleUpdates.push({ key: ref.key, patch: { series_pending: false } });
            continue;
          }
          result = await syncWholeSeries(key, original, ref, refractId, index, seriesWatchedAt(original, profile), bulk);
        } catch (err) {
          const code = errorCode(err);
          if (code !== "TIME_BUDGET") {
            lastError = code;
            counters.failed++;
          }
          if (code === "TIME_BUDGET" || code === "RATE_LIMITED") continueNeeded = true;
          else titleUpdates.push({ key: ref.key, patch: { series_pending: false } });
          if (fatalCode(code)) break;
          continue;
        }
        counters.episodes_marked += result.marked;
        titleUpdates.push({ key: ref.key, patch: seriesPatch(result, original, ref) });
        if (result.error === "NO_AIRED_EPISODES") counters.unresolved++;
        else if (result.error) {
          lastError = result.error;
          counters.failed += Math.max(1, result.failed);
        }
        if (deferredSeries(result)) continueNeeded = true;
      }
    }
    await persist(id, mapUpdates, titleUpdates, counters, lastError, true);
  } finally {
    await releaseBulk(id, owner);
  }
  if (!continueNeeded) {
    try {
      const latest = await readDb();
      const processed = new Set(items.map((i) => titleRef(i).key));
      const titles = latest.refract_sync?.[id]?.titles ?? {};
      continueNeeded = Object.entries(titles).some(([k, t]) => t.series_pending && !processed.has(k));
    } catch {}
  }
  if (continueNeeded) await deps.continueLater(id);
}

function seriesPatch(result: SeriesSyncResult, item: HistoryItem, ref: TitleRef): RefractTitleState {
  if (result.complete) {
    return { completed_marker: completionMarker(item, ref), synced_at: nowIso(), series_pending: false };
  }
  return { series_pending: deferredSeries(result), synced_at: nowIso() };
}

// Signed continuation: lets a function that ran out of time start another invocation.
function continuationToken(profileId: string, stamp: string): string | null {
  const secret = process.env.SECRETS_ENC_KEY?.trim() || process.env.MOVIETIME_ADMIN_PASSWORD?.trim();
  if (!secret) return null;
  return createHmac("sha256", secret).update("movietime-refract-continue-v1|" + profileId.toUpperCase() + "|" + stamp).digest("hex");
}

export function verifyContinuation(profileId: string, header: string | null): boolean {
  if (!header) return false;
  const [stamp, token] = header.split(".");
  if (!stamp || !token || !/^\d+$/.test(stamp)) return false;
  if (Math.abs(Date.now() - Number(stamp)) > 5 * 60 * 1000) return false;
  const expected = continuationToken(profileId, stamp);
  if (!expected || expected.length !== token.length) return false;
  return timingSafeEqual(Buffer.from(expected), Buffer.from(token));
}

async function requestContinuation(profileId: string): Promise<void> {
  if (process.env.VERCEL_ENV !== "production") return;
  const stamp = String(Date.now());
  const token = continuationToken(profileId, stamp);
  if (!token) return;
  const host = process.env.VERCEL_PROJECT_PRODUCTION_URL || "movietime-sync.vercel.app";
  try {
    await fetch("https://" + host + "/api/v1/profiles/" + encodeURIComponent(profileId) + "/refract/continue", {
      method: "POST",
      headers: { "x-movietime-continuation": stamp + "." + token },
      signal: AbortSignal.timeout(10_000),
    });
  } catch {
    // Pending series remain queued and resume on the next history sync or backfill.
  }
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
  pending: number;
  series_items: SeriesSyncResult[];
};


type BackfillResult = { ok: true; report: BackfillReport } | { ok: false; status: number; error: string };

export async function runBackfill(profileId: string, opts: { dryRun?: boolean } = {}): Promise<BackfillResult> {
  if (opts.dryRun) return runBackfillInner(profileId, opts);
  const id = profileId.toUpperCase();
  const owner = await acquireBulk(id);
  if (!owner) {
    const db = await readDb();
    if (!findProfile(db, id)) return { ok: false, status: 404, error: "Profile not found" };
    return { ok: false, status: 409, error: "A Refract backfill or series sync is already running for this profile" };
  }
  let result: BackfillResult;
  try {
    result = await runBackfillInner(profileId, opts);
  } finally {
    await releaseBulk(id, owner);
  }
  // A live request may have queued another series while this backfill was running.
  if (result.ok && result.report.pending === 0) {
    try {
      const db = await readDb();
      const profile = findProfile(db, id);
      if (profile && shouldScheduleSync(db, profile) && hasPendingSeries(db, id)) await deps.continueLater(id);
    } catch {}
  }
  return result;
}

async function runBackfillInner(profileId: string, opts: { dryRun?: boolean }): Promise<BackfillResult> {
  const id = profileId.toUpperCase();
  const db = await readDb();
  const profile = findProfile(db, id);
  if (!profile) return { ok: false, status: 404, error: "Profile not found" };
  const key = readKey(db, id);
  if (!key) return { ok: false, status: 409, error: hasRefractSecret(db, id) ? "Refract key cannot be decrypted" : "No Refract key saved for this profile" };

  const report: BackfillReport = {
    profile_id: id, dry_run: !!opts.dryRun, candidates: 0, sent: 0, already_present: 0, unresolved: 0, failed: 0,
    sent_items: [], already_present_items: [], unresolved_items: [], failed_items: [],
    pending: 0, series_items: [],
  };
  const bulk = newBulk();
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
  // Short writes first; whole series follow and may span several invocations.
  rows.sort((a, b) => Number(titleRef(a).kind === "series_without_episode") - Number(titleRef(b).kind === "series_without_episode"));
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
      const watchedAt = seriesWatchedAt(item, profile);
      const make = (): SeriesSyncResult => ({
        title, item_id: item.item_id, imdb: ref.imdb, watched_at: watchedAt,
        total: 0, marked: 0, already_present: 0, failed: 0, pending: 0,
        library_status: null, library_updated: false, complete: false, error: "TIME_BUDGET", errors: [],
      });
      let result: SeriesSyncResult;
      try {
        if (!opts.dryRun && (bulk.halted || deps.now() >= bulk.deadline)) {
          result = make();
        } else {
          const refractId = await resolveRefractId(db, key, "show", ref.imdb, mapUpdates);
          if (!refractId) {
            report.unresolved++;
            report.unresolved_items.push({ title, item_id: item.item_id, reason: "not found on Refract (" + ref.imdb + ")" });
            continue;
          }
          result = await syncWholeSeries(key, item, ref, refractId, episodes, watchedAt, bulk, !!opts.dryRun);
        }
      } catch (err) {
        const code = errorCode(err);
        result = make();
        result.error = code;
      }
      report.series_items.push(result);
      if (!opts.dryRun) counters.episodes_marked += result.marked;
      if (result.error === "NO_AIRED_EPISODES") {
        report.unresolved++;
        report.unresolved_items.push({ title, item_id: item.item_id, reason: "no aired regular episodes found (" + ref.imdb + ")" });
        continue;
      }
      if (result.marked > 0 || result.library_updated) {
        report.sent++;
        report.sent_items.push({ title, kind: "series", ref: ref.imdb, watched_at: watchedAt });
      }
      if (deferredSeries(result)) {
        report.pending++;
      } else if (result.error) {
        report.failed++;
        report.failed_items.push({ title, ref: ref.imdb, error: result.error });
        counters.failed++;
        lastError = result.error;
      } else if (result.marked === 0 && !result.library_updated) {
        report.already_present++;
        report.already_present_items.push({ title, kind: "series", ref: ref.imdb });
      }
      if (!opts.dryRun) titleUpdates.push({ key: ref.key, patch: seriesPatch(result, item, ref) });
      if (fatalCode(result.error ?? "") || fatalCode(bulk.halted ?? "")) break;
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
        pending: report.pending,
      };
    });
  } else if (Object.keys(mapUpdates).length) {
    await updateDb((current) => {
      current.refract_id_map = { ...(current.refract_id_map ?? {}), ...mapUpdates };
    });
  }
  return { ok: true, report };
}
