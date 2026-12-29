-- MovieTime portable schema (PostgreSQL and SQLite compatible)
-- Export SQL from the Admin Panel produces INSERT statements matching these tables.

CREATE TABLE IF NOT EXISTS profiles (
  user_profile_id TEXT PRIMARY KEY,
  display_name TEXT NOT NULL DEFAULT '',
  avatar TEXT DEFAULT NULL,
  is_active INTEGER NOT NULL DEFAULT 1,
  allow_user_plugin_edits INTEGER NOT NULL DEFAULT 0,
  notes TEXT NOT NULL DEFAULT '',
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL,
  last_seen_at TEXT,
  torbox_api_key TEXT,
  torbox_addon_token TEXT,
  refract_sync_enabled INTEGER DEFAULT NULL
);

CREATE TABLE IF NOT EXISTS profile_settings (
  user_profile_id TEXT PRIMARY KEY REFERENCES profiles(user_profile_id) ON DELETE CASCADE,
  interface_language TEXT NOT NULL DEFAULT 'ron',
  preferred_subtitle_languages TEXT NOT NULL DEFAULT '["ron","eng"]',
  only_preferred_subtitles INTEGER NOT NULL DEFAULT 0,
  continuous_subtitle_autosync INTEGER NOT NULL DEFAULT 0,
  default_audio_language TEXT NOT NULL DEFAULT 'eng',
  subtitles_size INTEGER,
  subtitles_offset INTEGER,
  subtitles_text_color TEXT,
  subtitles_background_color TEXT,
  subtitles_outline_color TEXT,
  subtitles_bold INTEGER,
  subtitles_background_enabled INTEGER,
  subtitles_background_style TEXT,
  subtitles_background_opacity INTEGER,
  autoplay_next INTEGER NOT NULL DEFAULT 1,
  binge_watching INTEGER NOT NULL DEFAULT 1,
  hardware_decoding INTEGER NOT NULL DEFAULT 1,
  rating_sources TEXT,
  extra_settings TEXT NOT NULL DEFAULT '{}',
  updated_at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS profile_plugins (
  id TEXT PRIMARY KEY,
  user_profile_id TEXT NOT NULL REFERENCES profiles(user_profile_id) ON DELETE CASCADE,
  manifest_url TEXT NOT NULL,
  name TEXT NOT NULL DEFAULT '',
  enabled INTEGER NOT NULL DEFAULT 1,
  sort_order INTEGER NOT NULL DEFAULT 0,
  created_at TEXT NOT NULL,
  updated_at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS missing_subtitle_events (
  id TEXT PRIMARY KEY,
  user_profile_id TEXT NOT NULL,
  item_id TEXT NOT NULL DEFAULT '',
  video_id TEXT,
  item_type TEXT NOT NULL DEFAULT 'movie',
  title TEXT NOT NULL DEFAULT '',
  preferred_languages TEXT NOT NULL DEFAULT '[]',
  available_languages TEXT NOT NULL DEFAULT '[]',
  total_subtitles_returned INTEGER NOT NULL DEFAULT 0,
  subtitle_addons_queried TEXT NOT NULL DEFAULT '[]',
  source_addon TEXT,
  source_name TEXT,
  reason TEXT NOT NULL DEFAULT 'unknown',
  action TEXT NOT NULL DEFAULT 'prompted',
  device_platform TEXT NOT NULL DEFAULT 'unknown',
  device_name TEXT,
  app_version TEXT,
  created_at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS watch_history (
  user_profile_id TEXT NOT NULL REFERENCES profiles(user_profile_id) ON DELETE CASCADE,
  item_id TEXT NOT NULL,
  item_type TEXT NOT NULL DEFAULT 'movie',
  name TEXT NOT NULL DEFAULT '',
  poster TEXT NOT NULL DEFAULT '',
  video_id TEXT,
  time_offset INTEGER NOT NULL DEFAULT 0,
  duration INTEGER NOT NULL DEFAULT 0,
  watched TEXT,
  in_library INTEGER NOT NULL DEFAULT 0,
  last_watched_at TEXT,
  updated_at TEXT NOT NULL,
  season INTEGER,
  episode INTEGER,
  subtitle_lang TEXT,
  subtitle_label TEXT,
  subtitle_source TEXT,
  subtitle_delay REAL,
  subtitle_sync_mode TEXT,
  audio_lang TEXT,
  audio_track TEXT,
  source_name TEXT,
  source_addon TEXT,
  source_quality TEXT,
  source_host TEXT,
  device_platform TEXT,
  device_name TEXT,
  app_version TEXT,
  watch_count INTEGER,
  first_watched_at TEXT,
  extra_telemetry TEXT,
  watch_status TEXT,
  completed INTEGER,
  times_watched INTEGER,
  flagged_watched INTEGER,
  explicit_unwatched INTEGER,
  time_watched_ms INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY (user_profile_id, item_id)
);

CREATE TABLE IF NOT EXISTS profile_secrets (
  profile_id TEXT NOT NULL REFERENCES profiles(user_profile_id) ON DELETE CASCADE,
  provider TEXT NOT NULL,
  ciphertext TEXT NOT NULL,
  iv TEXT NOT NULL,
  tag TEXT NOT NULL,
  updated_at TEXT NOT NULL,
  PRIMARY KEY (profile_id, provider)
);

CREATE TABLE IF NOT EXISTS refract_id_map (
  map_key TEXT PRIMARY KEY,
  refract_id TEXT,
  at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS refract_sync_status (
  user_profile_id TEXT PRIMARY KEY REFERENCES profiles(user_profile_id) ON DELETE CASCADE,
  last_run_at TEXT,
  last_success_at TEXT,
  last_error_at TEXT,
  last_error_code TEXT,
  movies_logged INTEGER NOT NULL DEFAULT 0,
  movies_duplicate INTEGER NOT NULL DEFAULT 0,
  episodes_marked INTEGER NOT NULL DEFAULT 0,
  progress_sent INTEGER NOT NULL DEFAULT 0,
  unresolved INTEGER NOT NULL DEFAULT 0,
  failed INTEGER NOT NULL DEFAULT 0,
  last_backfill_at TEXT,
  last_backfill TEXT,
  titles TEXT NOT NULL DEFAULT '{}'
);
