export type ProfileAvatar = { kind: "preset"; id: string } | { kind: "image"; data_url: string };

export type Profile = {
  user_profile_id: string;
  display_name: string;
  avatar?: ProfileAvatar | null;
  is_active: boolean;
  allow_user_plugin_edits: boolean;
  notes: string;
  created_at: string;
  updated_at: string;
  last_seen_at: string | null;
  /** TorBox API key for the read-only torbox-fallback addon. Never serialized in profile data. Provider redirects may contain it. */
  torbox_api_key?: string | null;
  /** Opaque per-profile token used in the torbox-fallback addon URL (not the API key). */
  torbox_library_enabled?: boolean;
  /** Admin opt-in only. Rotated on save, never included in public profile data. */
  torbox_sessions?: Array<{ hash: string; until: number }>;
  torbox_redirect_secret?: string | null;
  torbox_addon_token?: string | null;
  /** Refract auto-sync toggle. Undefined/null = default (on when a Refract key is saved). */
  refract_sync_enabled?: boolean | null;
};

export type Settings = {
  user_profile_id: string;
  interface_language: string;
  preferred_subtitle_languages: string[];
  only_preferred_subtitles: boolean;
  continuous_subtitle_autosync: boolean;
  default_audio_language: string;
  subtitles_size: number | null;
  subtitles_offset: number | null;
  subtitles_text_color: string | null;
  subtitles_background_color: string | null;
  subtitles_outline_color: string | null;
  subtitles_bold?: boolean | null;
  subtitles_background_enabled?: boolean | null;
  subtitles_background_style?: string | null;
  subtitles_background_opacity?: number | null;
  autoplay_next: boolean;
  binge_watching: boolean;
  hardware_decoding: boolean;
  rating_sources?: string[];
  extra_settings: Record<string, unknown>;
  updated_at: string;
};

export type Plugin = {
  id: string;
  user_profile_id: string;
  manifest_url: string;
  manifest?: Record<string, unknown> | null;
  name: string;
  enabled: boolean;
  sort_order: number;
  created_at: string;
  updated_at: string;
};

export type HistoryItem = {
  user_profile_id: string;
  item_id: string;
  item_type: string;
  name: string;
  poster: string;
  video_id: string | null;
  time_offset: number;
  duration: number;
  watched: string | boolean | null;
  in_library: boolean;
  last_watched_at: string | null;
  updated_at: string;
  season?: number | null;
  episode?: number | null;
  subtitle_lang?: string | null;
  subtitle_label?: string | null;
  subtitle_source?: string | null;
  subtitle_delay?: number | null;
  subtitle_sync_mode?: string | null;
  audio_lang?: string | null;
  audio_track?: string | null;
  source_name?: string | null;
  source_addon?: string | null;
  source_quality?: string | null;
  source_host?: string | null;
  device_platform?: string | null;
  device_name?: string | null;
  app_version?: string | null;
  watch_count?: number | null;
  first_watched_at?: string | null;
  extra_telemetry?: Record<string, unknown> | null;
  watch_status?: "completed" | "in_progress" | "not_started" | null;
  completed?: boolean | null;
  times_watched?: number | null;
  flagged_watched?: boolean | null;
  /** True when the user explicitly marked the item unwatched. */
  explicit_unwatched?: boolean | null;
  /** Cumulative watched playback time in ms (monotonic). */
  time_watched_ms?: number | null;
};

export type MissingSubtitleEvent = {
  id: string;
  user_profile_id: string;
  item_id: string;
  video_id: string | null;
  item_type: string;
  title: string;
  preferred_languages: string[];
  available_languages: string[];
  total_subtitles_returned: number;
  subtitle_addons_queried: string[];
  source_addon: string | null;
  source_name: string | null;
  reason: string;
  action: string;
  device_platform: string;
  device_name: string | null;
  app_version: string | null;
  created_at: string;
};

export type ProfileSecret = {
  profile_id: string;
  provider: import("./secret-providers").SecretProvider;
  ciphertext: string;
  iv: string;
  tag: string;
  updated_at: string;
};

export type Database = {
  profile_secrets?: ProfileSecret[];
  version: 1;
  profiles: Profile[];
  settings: Settings[];
  plugins: Plugin[];
  history: HistoryItem[];
  missing_subtitle_events: MissingSubtitleEvent[];
  /** IMDb -> Refract id cache (shared; public catalogue ids, no secrets). */
  refract_id_map?: Record<string, { refract_id: string | null; at: string }>;
  /** Per-profile Refract sync state, keyed by upper-case profile id. */
  refract_sync?: Record<string, RefractProfileState>;
};

export type RefractTitleState = {
  completed_marker?: string;
  series_pending?: boolean;
  synced_at?: string;
  last_progress_at?: string;
  last_progress_offset?: number;
};

export type RefractBackfillSummary = {
  candidates: number;
  sent: number;
  already_present: number;
  unresolved: number;
  failed: number;
  unresolved_titles: string[];
  pending?: number;
};

export type RefractSyncStatus = {
  last_run_at: string | null;
  last_success_at: string | null;
  last_error_at: string | null;
  last_error_code: string | null;
  movies_logged: number;
  movies_duplicate: number;
  episodes_marked: number;
  progress_sent: number;
  unresolved: number;
  failed: number;
  last_backfill_at: string | null;
  last_backfill: RefractBackfillSummary | null;
};

export type RefractProfileState = {
  status: RefractSyncStatus;
  titles: Record<string, RefractTitleState>;
  bulk_lease?: { owner: string; until: number };
};
