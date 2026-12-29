import { asBool, asNumber, asString, pick } from "./http";
import { publicRatingSources, settingsRatingSources, validRatingSources } from "./rating-sources";
import { newId, nowIso } from "./db";
import type { Database, HistoryItem, Plugin, Settings } from "./types";
import { parseSeasonEpisode, sanitizeExtra, sanitizeHost, sanitizeUrlField } from "./telemetry";
import { applyWatchStatus } from "./watch-status";
import { accumulateTimeWatched, initialTimeWatched } from "./watch-time";

function obj(value: unknown): Record<string, unknown> {
  return value && typeof value === "object" && !Array.isArray(value) ? (value as Record<string, unknown>) : {};
}

export function mergeSettings(current: Settings, body: unknown): Settings {
  const root = obj(body);
  const nested = obj(root.settings);
  const src = { ...root, ...nested };
  const next: Settings = { ...current, extra_settings: { ...(current.extra_settings || {}) } };

  const lang = pick<unknown>(src, "interface_language", "interfaceLanguage");
  if (lang !== undefined) next.interface_language = asString(lang, current.interface_language);

  const subs = pick<unknown>(src, "preferred_subtitle_languages", "preferredSubtitleLanguages");
  if (Array.isArray(subs)) {
    next.preferred_subtitle_languages = subs.map((s) => asString(s)).filter(Boolean).slice(0, 3);
  }

  const only = pick<unknown>(src, "only_preferred_subtitles", "onlyPreferredSubtitles");
  if (only !== undefined) next.only_preferred_subtitles = asBool(only, current.only_preferred_subtitles);

  const autosync = pick<unknown>(src, "continuous_subtitle_autosync", "continuousSubtitleAutosync");
  if (autosync !== undefined) next.continuous_subtitle_autosync = asBool(autosync, current.continuous_subtitle_autosync);

  const audio = pick<unknown>(src, "default_audio_language", "defaultAudioLanguage");
  if (audio !== undefined) next.default_audio_language = asString(audio, current.default_audio_language);

  const size = pick<unknown>(src, "subtitles_size", "subtitlesSize");
  if (size !== undefined) next.subtitles_size = size === null ? null : asNumber(size, current.subtitles_size ?? 0);

  const offset = pick<unknown>(src, "subtitles_offset", "subtitlesOffset");
  if (offset !== undefined) next.subtitles_offset = offset === null ? null : asNumber(offset, current.subtitles_offset ?? 0);

  for (const [snake, camel, key] of [
    ["subtitles_text_color", "subtitlesTextColor", "subtitles_text_color"],
    ["subtitles_background_color", "subtitlesBackgroundColor", "subtitles_background_color"],
    ["subtitles_outline_color", "subtitlesOutlineColor", "subtitles_outline_color"],
  ] as const) {
    const value = pick<unknown>(src, snake, camel);
    if (value !== undefined) {
      (next as unknown as Record<string, unknown>)[key] = value === null ? null : asString(value);
    }
  }

  const bold = pick<unknown>(src, "subtitles_bold", "subtitlesBold");
  if (bold !== undefined) next.subtitles_bold = bold === null ? null : asBool(bold, current.subtitles_bold ?? false);

  const bgEnabled = pick<unknown>(src, "subtitles_background_enabled", "subtitlesBackgroundEnabled", "subtitles_background", "subtitlesBackground");
  if (bgEnabled !== undefined) next.subtitles_background_enabled = bgEnabled === null ? null : asBool(bgEnabled, current.subtitles_background_enabled ?? false);

  const bgStyle = pick<unknown>(src, "subtitles_background_style", "subtitlesBackgroundStyle", "subtitles_background_type", "subtitlesBackgroundType");
  if (bgStyle !== undefined) next.subtitles_background_style = bgStyle === null ? null : asString(bgStyle).trim().toLowerCase() || null;

  const bgOpacity = pick<unknown>(src, "subtitles_background_opacity", "subtitlesBackgroundOpacity");
  if (bgOpacity !== undefined) {
    next.subtitles_background_opacity = bgOpacity === null ? null : Math.max(0, Math.min(100, Math.round(asNumber(bgOpacity, current.subtitles_background_opacity ?? 0))));
  }

  // Derive background enabled/style/opacity from an RGBA background color when not explicitly sent.
  const bgColor = pick<unknown>(src, "subtitles_background_color", "subtitlesBackgroundColor");
  if (typeof bgColor === "string" && bgColor.trim()) {
    const derived = deriveBackgroundFromColor(bgColor);
    if (derived) {
      if (bgEnabled === undefined) next.subtitles_background_enabled = derived.enabled;
      if (bgStyle === undefined) next.subtitles_background_style = derived.style;
      if (bgOpacity === undefined) next.subtitles_background_opacity = derived.opacity;
    }
  }
  if (next.subtitles_background_style === "none" && bgEnabled === undefined && bgColor === undefined) next.subtitles_background_enabled = false;

  const autoplay = pick<unknown>(src, "autoplay_next", "autoplayNext");
  if (autoplay !== undefined) next.autoplay_next = asBool(autoplay, current.autoplay_next);

  const binge = pick<unknown>(src, "binge_watching", "bingeWatching");
  if (binge !== undefined) next.binge_watching = asBool(binge, current.binge_watching);

  const hw = pick<unknown>(src, "hardware_decoding", "hardwareDecoding");
  if (hw !== undefined) next.hardware_decoding = asBool(hw, current.hardware_decoding);

  const ratingSources = settingsRatingSources(body);
  if (ratingSources.present) {
    next.rating_sources = validRatingSources(ratingSources.value)
      ? [...ratingSources.value]
      : publicRatingSources(current.rating_sources);
  } else {
    next.rating_sources = publicRatingSources(current.rating_sources);
  }

  const extra = pick<unknown>(src, "extra_settings", "extraSettings");
  if (extra && typeof extra === "object" && !Array.isArray(extra)) {
    next.extra_settings = { ...next.extra_settings, ...(extra as Record<string, unknown>) };
  }

  next.updated_at = nowIso();
  return next;
}

export function parsePluginList(body: unknown, userProfileId: string): Plugin[] {
  const root = Array.isArray(body) ? body : obj(body).plugins;
  if (!Array.isArray(root)) return [];
  const at = nowIso();
  return root.map((item, index) => {
    const row = obj(item);
    const url = asString(pick(row, "manifest_url", "manifestUrl", "transportUrl", "url"));
    const manifestRaw = pick<unknown>(row, "manifest");
    const manifest =
      manifestRaw && typeof manifestRaw === "object" && !Array.isArray(manifestRaw)
        ? (manifestRaw as Record<string, unknown>)
        : null;
    return {
      id: asString(pick(row, "id")) || newId(),
      user_profile_id: userProfileId,
      manifest_url: url,
      manifest,
      name: asString(pick(row, "name"), url),
      enabled: asBool(pick(row, "enabled"), true),
      sort_order: asNumber(pick(row, "sort_order", "sortOrder"), index),
      created_at: asString(pick(row, "created_at", "createdAt"), at),
      updated_at: at,
    };
  }).filter((p) => p.manifest_url);
}

export function replacePlugins(db: Database, userProfileId: string, plugins: Plugin[]) {
  db.plugins = db.plugins.filter((p) => p.user_profile_id.toUpperCase() !== userProfileId.toUpperCase());
  plugins.forEach((p, index) => {
    db.plugins.push({ ...p, user_profile_id: userProfileId, sort_order: p.sort_order ?? index });
  });
}

function optionalText(row: Record<string, unknown>, ...keys: string[]): string | null | undefined {
  const value = pick<unknown>(row, ...keys);
  if (value === undefined) return undefined;
  if (value === null) return null;
  const text = asString(value).trim();
  if (!text) return null;
  return sanitizeUrlField(text);
}

function optionalNumber(row: Record<string, unknown>, ...keys: string[]): number | null | undefined {
  const value = pick<unknown>(row, ...keys);
  if (value === undefined) return undefined;
  if (value === null || value === "") return null;
  const n = asNumber(value, NaN);
  return Number.isFinite(n) ? n : null;
}

function historyFrom(row: Record<string, unknown>, userProfileId: string): HistoryItem | null {
  const itemId = asString(pick(row, "item_id", "itemId", "id"));
  if (!itemId) return null;
  const watchedRaw = pick<unknown>(row, "watched");
  let watched: string | boolean | null = null;
  if (typeof watchedRaw === "boolean" || typeof watchedRaw === "string") watched = watchedRaw;
  else if (typeof watchedRaw === "number") watched = watchedRaw !== 0;
  const video = pick<unknown>(row, "video_id", "videoId");
  const videoId = video === undefined || video === null ? null : asString(video);
  const parsedEpisode = parseSeasonEpisode(videoId);
  const season = optionalNumber(row, "season");
  const episode = optionalNumber(row, "episode");
  const posterRaw = pick<unknown>(row, "poster");
  const extraRaw = pick<unknown>(row, "extra_telemetry", "extraTelemetry");
  const hostRaw = pick<unknown>(row, "source_host", "sourceHost");

  const item: HistoryItem = {
    user_profile_id: userProfileId,
    item_id: itemId,
    item_type: asString(pick(row, "item_type", "itemType", "type"), "movie"),
    name: asString(pick(row, "name", "title")),
    poster: posterRaw === undefined || posterRaw === null ? "" : asString(posterRaw),
    video_id: videoId,
    time_offset: asNumber(pick(row, "time_offset", "timeOffset"), 0),
    duration: asNumber(pick(row, "duration"), 0),
    watched,
    in_library: asBool(pick(row, "in_library", "inLibrary"), false),
    last_watched_at: (() => {
      const v = pick<unknown>(row, "last_watched_at", "lastWatchedAt", "lastWatched");
      return v === undefined || v === null ? null : asString(v);
    })(),
    updated_at: asString(pick(row, "updated_at", "updatedAt"), nowIso()),
    season: season === undefined ? parsedEpisode.season : season,
    episode: episode === undefined ? parsedEpisode.episode : episode,
    subtitle_lang: optionalText(row, "subtitle_lang", "subtitleLang"),
    subtitle_label: optionalText(row, "subtitle_label", "subtitleLabel"),
    subtitle_source: optionalText(row, "subtitle_source", "subtitleSource"),
    subtitle_delay: optionalNumber(row, "subtitle_delay", "subtitleDelay"),
    subtitle_sync_mode: optionalText(row, "subtitle_sync_mode", "subtitleSyncMode"),
    audio_lang: optionalText(row, "audio_lang", "audioLang"),
    audio_track: optionalText(row, "audio_track", "audioTrack"),
    source_name: optionalText(row, "source_name", "sourceName"),
    source_addon: optionalText(row, "source_addon", "sourceAddon"),
    source_quality: optionalText(row, "source_quality", "sourceQuality"),
    source_host: hostRaw === undefined ? undefined : sanitizeHost(hostRaw === null ? null : asString(hostRaw)),
    device_platform: optionalText(row, "device_platform", "devicePlatform"),
    device_name: optionalText(row, "device_name", "deviceName"),
    app_version: optionalText(row, "app_version", "appVersion"),
    watch_count: optionalNumber(row, "watch_count", "watchCount"),
    first_watched_at: optionalText(row, "first_watched_at", "firstWatchedAt"),
    extra_telemetry: extraRaw === undefined ? undefined : sanitizeExtra(extraRaw),
  };
  const watchedMsRaw = pick<unknown>(row, "time_watched_ms", "timeWatchedMs");
  if (watchedMsRaw !== undefined && watchedMsRaw !== null && watchedMsRaw !== "") {
    const v = asNumber(watchedMsRaw, 0);
    item.time_watched_ms = Number.isFinite(v) && v > 0 ? v : 0;
  }
  const deltaRaw = pick<unknown>(row, "time_watched_delta_ms", "timeWatchedDeltaMs");
  if (deltaRaw !== undefined && deltaRaw !== null && deltaRaw !== "") {
    const v = asNumber(deltaRaw, 0);
    (item as HistoryItem & { __timeWatchedDeltaMs?: number | null }).__timeWatchedDeltaMs = Number.isFinite(v) ? v : 0;
  }
  applyWatchStatus(item, row);
  (item as HistoryItem & { __statusProvided?: boolean }).__statusProvided = [
    "watch_status", "watchStatus", "completed", "flagged_watched", "flaggedWatched", "times_watched", "timesWatched", "state",
  ].some((k) => Object.prototype.hasOwnProperty.call(row, k));
  (item as HistoryItem & { __posterProvided?: boolean }).__posterProvided = posterRaw !== undefined && asString(posterRaw) !== "";
  (item as HistoryItem & { __videoProvided?: boolean }).__videoProvided = video !== undefined && video !== null && asString(video) !== "";
  return item;
}

export function parseHistoryItems(body: unknown, userProfileId: string): HistoryItem[] {
  const list = Array.isArray(body) ? body : obj(body).items;
  if (!Array.isArray(list)) return [];
  return list.map((item) => historyFrom(obj(item), userProfileId)).filter((h): h is HistoryItem => !!h);
}

const TELEMETRY_KEYS = [
  "season",
  "episode",
  "subtitle_lang",
  "subtitle_label",
  "subtitle_source",
  "subtitle_delay",
  "subtitle_sync_mode",
  "audio_lang",
  "audio_track",
  "source_name",
  "source_addon",
  "source_quality",
  "source_host",
  "device_platform",
  "device_name",
  "app_version",
  "watch_count",
  "first_watched_at",
  "extra_telemetry",
] as const;

function mergeTelemetry(current: HistoryItem, incoming: HistoryItem): HistoryItem {
  const merged: HistoryItem = {
    ...current,
    item_type: incoming.item_type || current.item_type,
    name: incoming.name || current.name,
    time_offset: incoming.time_offset,
    duration: incoming.duration || current.duration,
    watched: incoming.watched ?? current.watched,
    in_library: incoming.in_library,
    last_watched_at: incoming.last_watched_at ?? current.last_watched_at,
    updated_at: incoming.updated_at,
    poster: (incoming as HistoryItem & { __posterProvided?: boolean }).__posterProvided ? incoming.poster : current.poster,
    video_id: (incoming as HistoryItem & { __videoProvided?: boolean }).__videoProvided ? incoming.video_id : current.video_id,
    user_profile_id: current.user_profile_id,
  };
  for (const key of TELEMETRY_KEYS) {
    const value = incoming[key];
    if (value !== undefined && value !== null && value !== "") {
      (merged as Record<string, unknown>)[key] = value;
    }
  }
  if (!merged.first_watched_at) merged.first_watched_at = current.first_watched_at ?? current.last_watched_at ?? current.updated_at;
  // Episode identity for the incoming row: if it carries no season/episode/video, it is the same episode.
  const incomingForTime: HistoryItem = {
    ...incoming,
    season: incoming.season ?? ((incoming as HistoryItem & { __videoProvided?: boolean }).__videoProvided ? null : current.season),
    episode: incoming.episode ?? ((incoming as HistoryItem & { __videoProvided?: boolean }).__videoProvided ? null : current.episode),
    video_id: (incoming as HistoryItem & { __videoProvided?: boolean }).__videoProvided ? incoming.video_id : current.video_id,
  };
  const incomingFlagged = incoming as HistoryItem & { __statusProvided?: boolean };
  if (incomingFlagged.__statusProvided || incoming.explicit_unwatched) {
    merged.watch_status = incoming.watch_status ?? null;
    merged.completed = incoming.completed ?? null;
    merged.explicit_unwatched = incoming.explicit_unwatched ?? false;
    if (incoming.times_watched !== undefined && incoming.times_watched !== null) merged.times_watched = incoming.times_watched;
    if (incoming.flagged_watched !== undefined && incoming.flagged_watched !== null) merged.flagged_watched = incoming.flagged_watched;
    if (incoming.watched === null || incoming.watched === undefined) merged.watched = incoming.explicit_unwatched ? false : current.watched;
    if (incoming.explicit_unwatched) {
      merged.watched = false;
      merged.flagged_watched = false;
    }
    applyWatchStatus(merged);
  } else {
    // Progress-only sync: keep an explicit unwatch only while there is still no progress.
    if (merged.explicit_unwatched && (merged.time_offset > 0 || incoming.watched === true)) merged.explicit_unwatched = false;
    if (incoming.watched === null || incoming.watched === undefined) merged.watched = current.watched;
    applyWatchStatus(merged);
  }
  merged.time_watched_ms = accumulateTimeWatched(current, incomingForTime, merged);
  delete (merged as HistoryItem & { __timeWatchedDeltaMs?: number | null }).__timeWatchedDeltaMs;
  return merged;
}

function normalizeNewHistory(item: HistoryItem): HistoryItem {
  const next: HistoryItem = { ...item };
  delete (next as HistoryItem & { __statusProvided?: boolean }).__statusProvided;
  delete (next as HistoryItem & { __posterProvided?: boolean }).__posterProvided;
  delete (next as HistoryItem & { __videoProvided?: boolean }).__videoProvided;
  next.time_watched_ms = initialTimeWatched(next);
  delete (next as HistoryItem & { __timeWatchedDeltaMs?: number | null }).__timeWatchedDeltaMs;
  for (const key of TELEMETRY_KEYS) {
    if (next[key] === undefined) (next as Record<string, unknown>)[key] = null;
  }
  if (!next.first_watched_at) next.first_watched_at = next.last_watched_at ?? next.updated_at;
  applyWatchStatus(next);
  return next;
}

export function upsertHistory(db: Database, incoming: HistoryItem[]): number {
  let synced = 0;
  for (const item of incoming) {
    const idx = db.history.findIndex(
      (h) => h.user_profile_id.toUpperCase() === item.user_profile_id.toUpperCase() && h.item_id === item.item_id,
    );
    if (idx === -1) {
      db.history.push(normalizeNewHistory(item));
      synced++;
      continue;
    }
    const current = db.history[idx];
    const incomingTime = Date.parse(item.updated_at);
    const currentTime = Date.parse(current.updated_at);
    if (!Number.isFinite(currentTime) || !Number.isFinite(incomingTime) || incomingTime >= currentTime) {
      db.history[idx] = mergeTelemetry(current, item);
      synced++;
    } else {
      // Older partial sync must not rewind progress, but can fill telemetry that is still empty.
      const filled = { ...current };
      for (const key of TELEMETRY_KEYS) {
        const value = item[key];
        const existing = filled[key];
        if ((existing === undefined || existing === null || existing === "") && value !== undefined && value !== null && value !== "") {
          (filled as Record<string, unknown>)[key] = value;
        }
      }
      filled.time_watched_ms = accumulateTimeWatched(current, item, filled);
      db.history[idx] = filled;
    }
  }
  return synced;
}

export function sqlLiteral(value: unknown): string {
  if (value === null || value === undefined) return "NULL";
  if (typeof value === "boolean") return value ? "1" : "0";
  if (typeof value === "number") return Number.isFinite(value) ? String(value) : "NULL";
  const text = typeof value === "string" ? value : JSON.stringify(value);
  return "'" + text.replace(/'/g, "''") + "'";
}

export function dumpSql(db: Database): string {
  const lines: string[] = [];
  lines.push("-- MovieTime SQL dump");
  lines.push("-- TorBox API keys are intentionally omitted from exports.");
  lines.push("-- Portable to PostgreSQL and SQLite");
  lines.push("BEGIN;");
  lines.push("DELETE FROM watch_history;");
  lines.push("DELETE FROM profile_plugins;");
  lines.push("DELETE FROM profile_settings;");
  lines.push("DELETE FROM profiles;");

  for (const p of db.profiles) {
    lines.push(
      "INSERT INTO profiles (user_profile_id, display_name, avatar, is_active, allow_user_plugin_edits, notes, created_at, updated_at, last_seen_at, torbox_addon_token) VALUES (" +
        [
          sqlLiteral(p.user_profile_id),
          sqlLiteral(p.display_name),
          sqlLiteral(p.avatar ? JSON.stringify(p.avatar) : null),
          sqlLiteral(p.is_active),
          sqlLiteral(p.allow_user_plugin_edits),
          sqlLiteral(p.notes),
          sqlLiteral(p.created_at),
          sqlLiteral(p.updated_at),
          sqlLiteral(p.last_seen_at),
          sqlLiteral(p.torbox_addon_token ?? null),
        ].join(", ") +
        ");",
    );
  }
  for (const s of db.settings) {
    lines.push(
      "INSERT INTO profile_settings (user_profile_id, interface_language, preferred_subtitle_languages, only_preferred_subtitles, continuous_subtitle_autosync, default_audio_language, subtitles_size, subtitles_offset, subtitles_text_color, subtitles_background_color, subtitles_outline_color, subtitles_bold, subtitles_background_enabled, subtitles_background_style, subtitles_background_opacity, autoplay_next, binge_watching, hardware_decoding, rating_sources, extra_settings, updated_at) VALUES (" +
        [
          sqlLiteral(s.user_profile_id),
          sqlLiteral(s.interface_language),
          sqlLiteral(JSON.stringify(s.preferred_subtitle_languages ?? [])),
          sqlLiteral(s.only_preferred_subtitles),
          sqlLiteral(s.continuous_subtitle_autosync),
          sqlLiteral(s.default_audio_language),
          sqlLiteral(s.subtitles_size),
          sqlLiteral(s.subtitles_offset),
          sqlLiteral(s.subtitles_text_color),
          sqlLiteral(s.subtitles_background_color),
          sqlLiteral(s.subtitles_outline_color),
          sqlLiteral(s.subtitles_bold ?? null),
          sqlLiteral(s.subtitles_background_enabled ?? null),
          sqlLiteral(s.subtitles_background_style ?? null),
          sqlLiteral(s.subtitles_background_opacity ?? null),
          sqlLiteral(s.autoplay_next),
          sqlLiteral(s.binge_watching),
          sqlLiteral(s.hardware_decoding),
          sqlLiteral(JSON.stringify(publicRatingSources(s.rating_sources))),
          sqlLiteral(JSON.stringify(s.extra_settings ?? {})),
          sqlLiteral(s.updated_at),
        ].join(", ") +
        ");",
    );
  }
  for (const p of db.plugins) {
    lines.push(
      "INSERT INTO profile_plugins (id, user_profile_id, manifest_url, name, enabled, sort_order, created_at, updated_at) VALUES (" +
        [
          sqlLiteral(p.id),
          sqlLiteral(p.user_profile_id),
          sqlLiteral(p.manifest_url),
          sqlLiteral(p.name),
          sqlLiteral(p.enabled),
          sqlLiteral(p.sort_order),
          sqlLiteral(p.created_at),
          sqlLiteral(p.updated_at),
        ].join(", ") +
        ");",
    );
  }
  for (const h of db.history) {
    lines.push(
      "INSERT INTO watch_history (user_profile_id, item_id, item_type, name, poster, video_id, time_offset, duration, watched, in_library, last_watched_at, updated_at, season, episode, subtitle_lang, subtitle_label, subtitle_source, subtitle_delay, subtitle_sync_mode, audio_lang, audio_track, source_name, source_addon, source_quality, source_host, device_platform, device_name, app_version, watch_count, first_watched_at, extra_telemetry, watch_status, completed, times_watched, flagged_watched, explicit_unwatched, time_watched_ms) VALUES (" +
        [
          sqlLiteral(h.user_profile_id),
          sqlLiteral(h.item_id),
          sqlLiteral(h.item_type),
          sqlLiteral(h.name),
          sqlLiteral(h.poster),
          sqlLiteral(h.video_id),
          sqlLiteral(h.time_offset),
          sqlLiteral(h.duration),
          sqlLiteral(h.watched === null || h.watched === undefined ? null : typeof h.watched === "boolean" ? (h.watched ? "1" : "0") : h.watched),
          sqlLiteral(h.in_library),
          sqlLiteral(h.last_watched_at),
          sqlLiteral(h.updated_at),
          sqlLiteral(h.season ?? null),
          sqlLiteral(h.episode ?? null),
          sqlLiteral(h.subtitle_lang ?? null),
          sqlLiteral(h.subtitle_label ?? null),
          sqlLiteral(h.subtitle_source ?? null),
          sqlLiteral(h.subtitle_delay ?? null),
          sqlLiteral(h.subtitle_sync_mode ?? null),
          sqlLiteral(h.audio_lang ?? null),
          sqlLiteral(h.audio_track ?? null),
          sqlLiteral(h.source_name ?? null),
          sqlLiteral(h.source_addon ?? null),
          sqlLiteral(h.source_quality ?? null),
          sqlLiteral(h.source_host ?? null),
          sqlLiteral(h.device_platform ?? null),
          sqlLiteral(h.device_name ?? null),
          sqlLiteral(h.app_version ?? null),
          sqlLiteral(h.watch_count ?? null),
          sqlLiteral(h.first_watched_at ?? null),
          sqlLiteral(h.extra_telemetry ? JSON.stringify(h.extra_telemetry) : null),
          sqlLiteral(h.watch_status ?? null),
          sqlLiteral(h.completed ?? null),
          sqlLiteral(h.times_watched ?? h.watch_count ?? null),
          sqlLiteral(h.flagged_watched ?? null),
          sqlLiteral(h.explicit_unwatched ?? null),
          sqlLiteral(h.time_watched_ms ?? 0),
        ].join(", ") +
        ");",
    );
  }
  lines.push("DELETE FROM missing_subtitle_events;");
  for (const e of db.missing_subtitle_events ?? []) {
    lines.push(
      "INSERT INTO missing_subtitle_events (id, user_profile_id, item_id, video_id, item_type, title, preferred_languages, available_languages, total_subtitles_returned, subtitle_addons_queried, source_addon, source_name, reason, action, device_platform, device_name, app_version, created_at) VALUES (" +
        [
          sqlLiteral(e.id),
          sqlLiteral(e.user_profile_id),
          sqlLiteral(e.item_id),
          sqlLiteral(e.video_id ?? null),
          sqlLiteral(e.item_type),
          sqlLiteral(e.title),
          sqlLiteral(JSON.stringify(e.preferred_languages ?? [])),
          sqlLiteral(JSON.stringify(e.available_languages ?? [])),
          sqlLiteral(e.total_subtitles_returned ?? 0),
          sqlLiteral(JSON.stringify(e.subtitle_addons_queried ?? [])),
          sqlLiteral(e.source_addon ?? null),
          sqlLiteral(sanitizeUrlField(e.source_name ?? null)),
          sqlLiteral(e.reason),
          sqlLiteral(e.action),
          sqlLiteral(e.device_platform),
          sqlLiteral(e.device_name ?? null),
          sqlLiteral(e.app_version ?? null),
          sqlLiteral(e.created_at),
        ].join(", ") +
        ");",
    );
  }
  lines.push("COMMIT;");
  return lines.join("\n") + "\n";
}

/** Parse #RGB, #RGBA, #RRGGBB, #RRGGBBAA (RGBA order) or rgb()/rgba() and derive background settings from alpha. */
export function deriveBackgroundFromColor(color: string): { enabled: boolean; style: string; opacity: number } | null {
  const text = color.trim();
  let alpha: number | null = null;
  const hex = /^#([0-9a-f]{3,8})$/i.exec(text);
  if (hex) {
    const h = hex[1];
    if (h.length === 3 || h.length === 6) alpha = 255;
    else if (h.length === 4) alpha = parseInt(h[3] + h[3], 16);
    else if (h.length === 8) alpha = parseInt(h.slice(6, 8), 16);
  } else {
    const fn = /^rgba?\(([^)]+)\)$/i.exec(text);
    if (fn) {
      const parts = fn[1].split(/[,\s/]+/).filter(Boolean);
      if (parts.length >= 4) {
        const a = parts[3];
        alpha = a.endsWith("%") ? (Number(a.slice(0, -1)) / 100) * 255 : Number(a) <= 1 ? Number(a) * 255 : Number(a);
      } else alpha = 255;
    }
  }
  if (alpha === null || !Number.isFinite(alpha)) return null;
  if (alpha <= 0) return { enabled: false, style: "none", opacity: 0 };
  if (alpha < 245) return { enabled: true, style: "semi-transparent", opacity: Math.round((alpha / 255) * 100) };
  return { enabled: true, style: "solid", opacity: 100 };
}
