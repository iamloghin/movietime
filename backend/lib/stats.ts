import { sanitizeUrlField } from "./telemetry";
import { missingSubtitleCounts } from "./missing-subtitles";
import type { Database, HistoryItem, Profile } from "./types";
import { deriveWatchStatus } from "./watch-status";
import { publicAvatar } from "./profile-avatar";

function ms(value: number): number {
  return Number.isFinite(value) ? value : 0;
}

export function progressRatio(item: HistoryItem): number {
  if (item.duration > 0) return Math.max(0, Math.min(1, item.time_offset / item.duration));
  return 0;
}

export function isCompleted(item: HistoryItem): boolean {
  return deriveWatchStatus(item).watch_status === "completed";
}

export function isInProgress(item: HistoryItem): boolean {
  return deriveWatchStatus(item).watch_status === "in_progress";
}

export function isNotStarted(item: HistoryItem): boolean {
  return deriveWatchStatus(item).watch_status === "not_started";
}

function watchSeconds(item: HistoryItem): number {
  const watched = ms(item.time_watched_ms ?? 0);
  const offset = ms(item.time_offset);
  const completedDuration = isCompleted(item) && ms(item.duration) > 0 ? ms(item.duration) : 0;
  return Math.max(0, watched, offset, completedDuration) / 1000;
}

function bump(map: Map<string, number>, key: string | null | undefined) {
  const label = (key || "").trim();
  if (!label) return;
  map.set(label, (map.get(label) || 0) + 1);
}

function ranked(map: Map<string, number>, limit = 8) {
  return [...map.entries()]
    .sort((a, b) => b[1] - a[1] || a[0].localeCompare(b[0]))
    .slice(0, limit)
    .map(([name, count]) => ({ name, count }));
}

function seenWithin(profile: Profile, msAgo: number, now: number): boolean {
  if (!profile.last_seen_at) return false;
  const t = Date.parse(profile.last_seen_at);
  return Number.isFinite(t) && now - t <= msAgo;
}

function episodeBadge(item: HistoryItem): string | null {
  const season = item.season;
  const episode = item.episode;
  if (season == null || episode == null) return null;
  return "S" + String(season).padStart(2, "0") + "E" + String(episode).padStart(2, "0");
}

export function buildStats(db: Database) {
  const now = Date.now();
  const profilesById = new Map(db.profiles.map((p) => [p.user_profile_id, p]));
  const sources = new Map<string, number>();
  const qualities = new Map<string, number>();
  const subs = new Map<string, number>();
  const devices = new Map<string, number>();

  let totalWatchTimeSeconds = 0;
  let totalInProgressCount = 0;
  let totalCompletedCount = 0;
  let totalNotStartedCount = 0;

  for (const item of db.history) {
    totalWatchTimeSeconds += watchSeconds(item);
    if (isInProgress(item)) totalInProgressCount++;
    if (isCompleted(item)) totalCompletedCount++;
    if (isNotStarted(item)) totalNotStartedCount++;
    bump(sources, item.source_addon || item.source_name);
    bump(qualities, item.source_quality);
    bump(subs, item.subtitle_lang);
    bump(devices, item.device_platform);
  }

  const recentActivity = db.history
    .slice()
    .sort((a, b) => (b.updated_at || "").localeCompare(a.updated_at || ""))
    .slice(0, 30)
    .map((item) => {
      const profile = profilesById.get(item.user_profile_id);
      const ratio = progressRatio(item);
      const remainingMs = item.duration > 0 ? Math.max(0, item.duration - item.time_offset) : 0;
      return {
        user_profile_id: item.user_profile_id,
        display_name: profile?.display_name || item.user_profile_id,
        avatar: publicAvatar(profile?.avatar),
        item_id: item.item_id,
        title: item.name || item.item_id,
        item_type: item.item_type,
        episode_badge: episodeBadge(item),
        progress_percent: Math.round(ratio * 100),
        time_offset: item.time_offset,
        time_watched_ms: item.time_watched_ms ?? 0,
        duration: item.duration,
        remaining_ms: remainingMs,
        status: isCompleted(item) ? "completed" : isInProgress(item) ? "in_progress" : "not_started",
        subtitle_lang: item.subtitle_lang ?? null,
        subtitle_label: sanitizeUrlField(item.subtitle_label ?? null),
        source_addon: item.source_addon ?? null,
        source_name: sanitizeUrlField(item.source_name ?? null),
        source_quality: item.source_quality ?? null,
        device_platform: item.device_platform ?? null,
        device_name: item.device_name ?? null,
        updated_at: item.updated_at,
      };
    });

  const profiles = db.profiles
    .slice()
    .sort((a, b) => a.user_profile_id.localeCompare(b.user_profile_id))
    .map((profile) => {
      const items = db.history.filter((h) => h.user_profile_id === profile.user_profile_id);
      const latest = items.slice().sort((a, b) => (b.updated_at || "").localeCompare(a.updated_at || ""))[0];
      return {
        user_profile_id: profile.user_profile_id,
        display_name: profile.display_name,
        avatar: publicAvatar(profile.avatar),
        is_active: profile.is_active,
        last_seen_at: profile.last_seen_at,
        totalWatchTimeSeconds: items.reduce((sum, item) => sum + watchSeconds(item), 0),
        inProgressCount: items.filter(isInProgress).length,
        completedCount: items.filter(isCompleted).length,
        notStartedCount: items.filter(isNotStarted).length,
        moviesCount: items.filter((item) => (item.item_type || "movie") === "movie").length,
        seriesCount: items.filter((item) => item.item_type === "series").length,
        lastTitle: latest ? latest.name || latest.item_id : null,
        lastDevice: latest ? latest.device_name || latest.device_platform || null : null,
      };
    });

  return {
    totals: {
      totalProfiles: db.profiles.length,
      activeProfiles: db.profiles.filter((p) => p.is_active).length,
      activeLast24h: db.profiles.filter((p) => seenWithin(p, 24 * 60 * 60 * 1000, now)).length,
      activeLast7d: db.profiles.filter((p) => seenWithin(p, 7 * 24 * 60 * 60 * 1000, now)).length,
      totalWatchTimeSeconds: Math.round(totalWatchTimeSeconds),
      totalInProgressCount,
      totalCompletedCount,
      totalNotStartedCount,
      totalHistoryItems: db.history.length,
      ...missingSubtitleCounts(db),
      topSources: ranked(sources),
      topSourceQualities: ranked(qualities),
      topSubtitleLangs: ranked(subs),
      deviceBreakdown: ranked(devices),
      recentActivity,
    },
    profiles,
    serverTime: new Date().toISOString(),
  };
}
