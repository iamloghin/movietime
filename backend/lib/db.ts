import { applyWatchStatus } from "./watch-status";
import { defaultRatingSources } from "./rating-sources";
import { get, put } from "@vercel/blob";
import { mkdir, readFile, writeFile } from "node:fs/promises";
import path from "node:path";
import type { Database, HistoryItem, Plugin, Profile, Settings } from "./types";

const BLOB_PATH = "movietime-db.json";
const FILE_PATH = process.env.MOVIETIME_DB_FILE || "/tmp/movietime-db.json";

export function storageKind(): "vercel-blob" | "file" {
  return process.env.BLOB_READ_WRITE_TOKEN ? "vercel-blob" : "file";
}

export function nowIso(): string {
  return new Date().toISOString();
}

export function canonicalId(raw: string): string {
  return decodeURIComponent(raw || "").trim().toUpperCase();
}

export function isValidProfileId(id: string): boolean {
  return /^[A-Z0-9]{1,64}$/.test(id);
}

export function newId(): string {
  return crypto.randomUUID();
}

export function defaultSettings(userProfileId: string, at = nowIso()): Settings {
  return {
    user_profile_id: userProfileId,
    interface_language: "ron",
    preferred_subtitle_languages: ["ron", "eng"],
    only_preferred_subtitles: false,
    continuous_subtitle_autosync: false,
    default_audio_language: "eng",
    subtitles_size: null,
    subtitles_offset: null,
    subtitles_text_color: null,
    subtitles_background_color: null,
    subtitles_outline_color: null,
    subtitles_bold: null,
    subtitles_background_enabled: null,
    subtitles_background_style: null,
    subtitles_background_opacity: null,
    autoplay_next: true,
    binge_watching: true,
    hardware_decoding: true,
    rating_sources: defaultRatingSources(),
    extra_settings: {},
    updated_at: at,
  };
}

function seedDatabase(): Database {
  const at = nowIso();
  const id = "DEMO01";
  const profile: Profile = {
    user_profile_id: id,
    display_name: "Demo",
    avatar: null,
    is_active: true,
    allow_user_plugin_edits: false,
    notes: "Starter profile",
    created_at: at,
    updated_at: at,
    last_seen_at: null,
  };
  const plugins: Plugin[] = [
    {
      id: newId(),
      user_profile_id: id,
      manifest_url: "https://v3-cinemeta.strem.io/manifest.json",
      name: "Cinemeta",
      enabled: true,
      sort_order: 0,
      created_at: at,
      updated_at: at,
    },
    {
      id: newId(),
      user_profile_id: id,
      manifest_url: "https://opensubtitles-v3.strem.io/manifest.json",
      name: "OpenSubtitles v3",
      enabled: true,
      sort_order: 1,
      created_at: at,
      updated_at: at,
    },
  ];
  return {
    version: 1,
    profiles: [profile],
    settings: [defaultSettings(id, at)],
    plugins,
    history: [],
    missing_subtitle_events: [],
  };
}

function normalizeDb(raw: unknown): Database {
  const obj = (raw && typeof raw === "object" ? raw : {}) as Partial<Database>;
  return {
    version: 1,
    profiles: Array.isArray(obj.profiles) ? obj.profiles : [],
    settings: Array.isArray(obj.settings) ? obj.settings : [],
    plugins: Array.isArray(obj.plugins) ? obj.plugins : [],
    history: Array.isArray(obj.history) ? (obj.history as HistoryItem[]).map((h) => (h && typeof h === "object" ? applyWatchStatus(h) : h)) : [],
    missing_subtitle_events: Array.isArray(obj.missing_subtitle_events) ? obj.missing_subtitle_events : [],
    profile_secrets: Array.isArray(obj.profile_secrets) ? obj.profile_secrets : [],
    refract_id_map: obj.refract_id_map && typeof obj.refract_id_map === "object" && !Array.isArray(obj.refract_id_map) ? obj.refract_id_map : {},
    refract_sync: obj.refract_sync && typeof obj.refract_sync === "object" && !Array.isArray(obj.refract_sync) ? obj.refract_sync : {},
  };
}

async function readBlob(): Promise<Database | null> {
  const result = await get(BLOB_PATH, { access: "private", useCache: false });
  if (!result || result.statusCode === 304 || !result.stream) return null;
  const text = await new Response(result.stream).text();
  if (!text.trim()) return null;
  return normalizeDb(JSON.parse(text));
}

async function writeBlob(db: Database): Promise<void> {
  await put(BLOB_PATH, JSON.stringify(db), {
    access: "private",
    allowOverwrite: true,
    contentType: "application/json",
    addRandomSuffix: false,
    cacheControlMaxAge: 60,
  });
}

async function readFileDb(): Promise<Database | null> {
  try {
    const text = await readFile(FILE_PATH, "utf8");
    if (!text.trim()) return null;
    return normalizeDb(JSON.parse(text));
  } catch (err) {
    const code = (err as NodeJS.ErrnoException).code;
    if (code === "ENOENT") return null;
    throw err;
  }
}

async function writeFileDb(db: Database): Promise<void> {
  await mkdir(path.dirname(FILE_PATH), { recursive: true });
  const tmp = FILE_PATH + ".tmp";
  await writeFile(tmp, JSON.stringify(db, null, 2), "utf8");
  await writeFile(FILE_PATH, JSON.stringify(db, null, 2), "utf8");
}

async function loadRaw(): Promise<Database | null> {
  return storageKind() === "vercel-blob" ? readBlob() : readFileDb();
}

async function saveRaw(db: Database): Promise<void> {
  if (storageKind() === "vercel-blob") await writeBlob(db);
  else await writeFileDb(db);
}

let chain: Promise<unknown> = Promise.resolve();

function withLock<T>(fn: () => Promise<T>): Promise<T> {
  const run = chain.then(fn, fn);
  chain = run.then(
    () => undefined,
    () => undefined,
  );
  return run;
}

export async function readDb(): Promise<Database> {
  return withLock(async () => {
    const existing = await loadRaw();
    if (existing) return existing;
    const seeded = seedDatabase();
    await saveRaw(seeded);
    return seeded;
  });
}

export async function updateDb<T>(mutator: (db: Database) => T | Promise<T>): Promise<T> {
  return withLock(async () => {
    const existing = await loadRaw();
    const db = existing ?? seedDatabase();
    const result = await mutator(db);
    await saveRaw(db);
    return result;
  });
}

export function findProfile(db: Database, rawId: string): Profile | undefined {
  const id = canonicalId(rawId);
  return db.profiles.find((p) => p.user_profile_id.toUpperCase() === id);
}

export function settingsFor(db: Database, id: string): Settings {
  const found = db.settings.find((s) => s.user_profile_id.toUpperCase() === id.toUpperCase());
  if (found) return found;
  const created = defaultSettings(id.toUpperCase());
  db.settings.push(created);
  return created;
}

export function pluginsFor(db: Database, id: string, enabledOnly = false): Plugin[] {
  return db.plugins
    .filter((p) => p.user_profile_id.toUpperCase() === id.toUpperCase())
    .filter((p) => (enabledOnly ? p.enabled : true))
    .sort((a, b) => a.sort_order - b.sort_order || a.created_at.localeCompare(b.created_at));
}

export function historyFor(db: Database, id: string, since?: string | null): HistoryItem[] {
  const sinceMs = since ? Date.parse(since) : NaN;
  return db.history
    .filter((h) => h.user_profile_id.toUpperCase() === id.toUpperCase())
    .filter((h) => (Number.isFinite(sinceMs) ? Date.parse(h.updated_at) > sinceMs : true))
    .sort((a, b) => (b.updated_at || "").localeCompare(a.updated_at || ""));
}

export function generateProfileId(existing: Set<string>): string {
  const alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  for (let attempt = 0; attempt < 50; attempt++) {
    let id = "";
    const bytes = crypto.getRandomValues(new Uint8Array(8));
    for (const b of bytes) id += alphabet[b % alphabet.length];
    if (!existing.has(id)) return id;
  }
  return "MT" + Date.now().toString(36).toUpperCase();
}
