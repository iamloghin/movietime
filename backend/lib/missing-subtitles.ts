// Missing preferred subtitles debug log: parsing, sanitizing, and summarizing events.
import { newId, nowIso } from "./db";
import { asNumber, asString, pick } from "./http";
import { sanitizeUrlField } from "./telemetry";
import type { Database, MissingSubtitleEvent, Settings } from "./types";

export const MAX_MISSING_SUBTITLE_EVENTS = 2000;

function obj(value: unknown): Record<string, unknown> {
  return value && typeof value === "object" && !Array.isArray(value) ? (value as Record<string, unknown>) : {};
}

/** Strip any embedded URLs down to their hostname, and drop obvious key/token query fragments. */
export function sanitizeText(value: unknown, maxLen = 300): string | null {
  if (value === null || value === undefined) return null;
  let text = asString(value).trim();
  if (!text) return null;
  text = text.replace(/[a-z][a-z0-9+.-]*:\/\/[^\s"'<>]+/gi, (url) => sanitizeUrlField(url) ?? "");
  text = text.replace(/\b(api[_-]?key|token|auth|password|secret)=[^\s&]+/gi, "$1=<removed>");
  text = text.trim();
  if (!text) return null;
  return text.slice(0, maxLen);
}

function stringList(value: unknown, max = 30): string[] {
  let list: unknown[] = [];
  if (Array.isArray(value)) list = value;
  else if (typeof value === "string") list = value.split(/[,;|]/);
  const out: string[] = [];
  for (const item of list) {
    const clean = typeof item === "string" || typeof item === "number" ? sanitizeText(item, 80) : null;
    if (clean && !out.includes(clean)) out.push(clean);
    if (out.length >= max) break;
  }
  return out;
}

function normalizePlatform(value: unknown): string {
  const raw = asString(value).trim().toLowerCase().replace(/[\s_]+/g, "-");
  if (!raw) return "unknown";
  if (["android-phone", "phone", "android", "android-mobile", "mobile"].includes(raw)) return "android-phone";
  if (["android-tv", "androidtv", "tv"].includes(raw)) return "android-tv";
  if (["tizen", "samsung", "samsung-tv"].includes(raw)) return "tizen";
  if (["webos", "lg", "lg-tv"].includes(raw)) return "webos";
  return raw.slice(0, 40);
}

function normalizeReason(value: unknown, total: number, available: string[], preferred: string[]): string {
  const raw = asString(value).trim().toLowerCase().replace(/[\s-]+/g, "_");
  if (raw) return raw.slice(0, 80);
  if (total <= 0) return "no_subtitles_returned";
  const pref = new Set(preferred.map((p) => p.toLowerCase()));
  if (available.length && !available.some((a) => pref.has(a.toLowerCase()))) return "only_non_preferred_languages";
  return "unknown";
}

function normalizeAction(value: unknown): string {
  const raw = asString(value).trim().toLowerCase().replace(/[\s-]+/g, "_");
  return raw ? raw.slice(0, 80) : "prompted";
}

export function parseMissingSubtitleEvent(
  body: unknown,
  userProfileId: string,
  settings?: Settings,
): MissingSubtitleEvent | null {
  const root = obj(body);
  const nested = obj(pick(root, "event"));
  const src = { ...root, ...nested };

  const itemId = asString(pick(src, "item_id", "itemId", "meta_id", "metaId", "id")).trim();
  const videoId = asString(pick(src, "video_id", "videoId", "episode_id", "episodeId")).trim();
  if (!itemId && !videoId) return null;

  const preferredRaw = pick(src, "preferred_languages", "preferredLanguages", "preferred_subtitle_languages", "preferredSubtitleLanguages");
  let preferred = stringList(preferredRaw, 10);
  if (!preferred.length && settings) preferred = stringList(settings.preferred_subtitle_languages, 10);

  const available = stringList(
    pick(src, "available_languages", "availableLanguages", "found_languages", "foundLanguages", "returned_languages", "returnedLanguages"),
    50,
  );
  const totalRaw = pick(src, "total_subtitles_returned", "totalSubtitlesReturned", "subtitle_count", "subtitleCount", "total");
  const total = Math.max(0, Math.round(asNumber(totalRaw, available.length ? available.length : 0)));

  const createdRaw = asString(pick(src, "created_at", "createdAt", "timestamp")).trim();
  const createdMs = createdRaw ? Date.parse(createdRaw) : NaN;

  const itemType = asString(pick(src, "item_type", "itemType", "type"), "movie").trim().toLowerCase() || "movie";

  return {
    id: newId(),
    user_profile_id: userProfileId,
    item_id: (itemId || videoId.split(":")[0]).slice(0, 120),
    video_id: videoId ? videoId.slice(0, 160) : null,
    item_type: itemType.slice(0, 40),
    title: sanitizeText(pick(src, "title", "name"), 300) ?? (itemId || videoId),
    preferred_languages: preferred,
    available_languages: available,
    total_subtitles_returned: total,
    subtitle_addons_queried: stringList(
      pick(src, "subtitle_addons_queried", "subtitleAddonsQueried", "addons_queried", "addonsQueried", "subtitle_addons", "subtitleAddons"),
      30,
    ),
    source_addon: sanitizeText(pick(src, "source_addon", "sourceAddon"), 120),
    source_name: sanitizeText(pick(src, "source_name", "sourceName"), 200),
    reason: normalizeReason(pick(src, "reason", "cause"), total, available, preferred),
    action: normalizeAction(pick(src, "action", "user_action", "userAction")),
    device_platform: normalizePlatform(pick(src, "device_platform", "devicePlatform", "platform")),
    device_name: sanitizeText(pick(src, "device_name", "deviceName"), 120),
    app_version: sanitizeText(pick(src, "app_version", "appVersion"), 40),
    created_at: Number.isFinite(createdMs) ? new Date(createdMs).toISOString() : nowIso(),
  };
}

export function appendMissingSubtitleEvent(db: Database, event: MissingSubtitleEvent): void {
  const list = Array.isArray(db.missing_subtitle_events) ? db.missing_subtitle_events : [];
  db.missing_subtitle_events = [event, ...list]
    .sort((a, b) => (b.created_at || "").localeCompare(a.created_at || ""))
    .slice(0, MAX_MISSING_SUBTITLE_EVENTS);
}

export type MissingSubtitleFilters = {
  profile?: string | null;
  platform?: string | null;
  reason?: string | null;
  action?: string | null;
  q?: string | null;
};

export function filterMissingSubtitleEvents(events: MissingSubtitleEvent[], f: MissingSubtitleFilters): MissingSubtitleEvent[] {
  const profile = (f.profile || "").trim().toUpperCase();
  const platform = (f.platform || "").trim().toLowerCase();
  const reason = (f.reason || "").trim().toLowerCase();
  const action = (f.action || "").trim().toLowerCase();
  const q = (f.q || "").trim().toLowerCase();
  return events
    .filter((e) => !profile || profile === "ALL" || e.user_profile_id.toUpperCase() === profile)
    .filter((e) => !platform || platform === "all" || (e.device_platform || "unknown").toLowerCase() === platform)
    .filter((e) => !reason || reason === "all" || (e.reason || "").toLowerCase() === reason)
    .filter((e) => !action || action === "all" || (e.action || "").toLowerCase() === action)
    .filter(
      (e) =>
        !q ||
        (e.title || "").toLowerCase().includes(q) ||
        (e.item_id || "").toLowerCase().includes(q) ||
        (e.video_id || "").toLowerCase().includes(q),
    )
    .sort((a, b) => (b.created_at || "").localeCompare(a.created_at || ""));
}

function countBy(events: MissingSubtitleEvent[], key: (e: MissingSubtitleEvent) => string) {
  const map = new Map<string, number>();
  for (const e of events) {
    const k = key(e) || "unknown";
    map.set(k, (map.get(k) || 0) + 1);
  }
  return [...map.entries()].sort((a, b) => b[1] - a[1] || a[0].localeCompare(b[0]));
}

export function summarizeMissingSubtitles(events: MissingSubtitleEvent[]) {
  const titles = new Map<
    string,
    { item_id: string; title: string; item_type: string; count: number; last_seen: string; sample_available_languages: string[] }
  >();
  for (const e of events) {
    const key = e.item_id || e.title;
    const existing = titles.get(key);
    if (!existing) {
      titles.set(key, {
        item_id: e.item_id,
        title: e.title || e.item_id,
        item_type: e.item_type,
        count: 1,
        last_seen: e.created_at,
        sample_available_languages: e.available_languages || [],
      });
    } else {
      existing.count++;
      if ((e.created_at || "") > (existing.last_seen || "")) {
        existing.last_seen = e.created_at;
        existing.sample_available_languages = e.available_languages || [];
        if (e.title) existing.title = e.title;
      }
    }
  }
  const byReason = countBy(events, (e) => e.reason);
  return {
    total_events: events.length,
    unique_titles: titles.size,
    continued_count: events.filter((e) => e.action === "continued_without_subtitle").length,
    cancelled_count: events.filter((e) => e.action === "cancelled").length,
    top_reason: byReason[0]?.[0] ?? null,
    by_reason: byReason.map(([reason, count]) => ({ reason, count })),
    by_platform: countBy(events, (e) => e.device_platform).map(([platform, count]) => ({ platform, count })),
    by_action: countBy(events, (e) => e.action).map(([action, count]) => ({ action, count })),
    top_missing_titles: [...titles.values()]
      .sort((a, b) => b.count - a.count || (b.last_seen || "").localeCompare(a.last_seen || ""))
      .slice(0, 10),
  };
}

export function missingSubtitleCounts(db: Database) {
  const events = Array.isArray(db.missing_subtitle_events) ? db.missing_subtitle_events : [];
  const now = Date.now();
  const within = (iso: string, ms: number) => {
    const t = Date.parse(iso);
    return Number.isFinite(t) && now - t <= ms;
  };
  return {
    missing_subtitles_count: events.length,
    missing_subtitles_last_24h: events.filter((e) => within(e.created_at, 24 * 60 * 60 * 1000)).length,
    missing_subtitles_last_7d: events.filter((e) => within(e.created_at, 7 * 24 * 60 * 60 * 1000)).length,
  };
}
