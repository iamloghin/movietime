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
  /** TorBox API key for the read-only torbox-fallback addon. Never serialized to clients. */
  torbox_api_key?: string | null;
  /** Opaque per-profile token used in the torbox-fallback addon URL (not the API key). */
  torbox_addon_token?: string | null;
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

export type Database = {
  version: 1;
  profiles: Profile[];
  settings: Settings[];
  plugins: Plugin[];
  history: HistoryItem[];
  missing_subtitle_events: MissingSubtitleEvent[];
};
