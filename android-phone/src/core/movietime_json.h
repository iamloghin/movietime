/* MovieTime sync payloads: bootstrap, settings, plugins and watch history.
   Pure JSON helpers so the phone client and the tests share one parser. */
#ifndef SB_MOVIETIME_JSON_H
#define SB_MOVIETIME_JSON_H
#include "cJSON.h"
#include <stddef.h>

#define MT_DEFAULT_URL "https://movietime-sync.vercel.app"
#define MT_LEGACY_URL "https://movietime-sync.apps.grok.bot"
/* 1 when in is the previous default host (with or without a trailing slash). out gets the current default. */
int mt_migrate_base(const char *in, char *out, size_t cap);

int mt_profile_id_ok(const char *id);
int mt_base_url_ok(const char *url);
void mt_normalize_base(const char *in, char *out, size_t cap);
/* path is "/bootstrap", "/settings", "/plugins" or "/history/sync" */
void mt_api_url(const char *base, const char *id, const char *path, char *out, size_t cap);

/* 404 / 403 / other. English source strings; the UI translates them. */
const char *mt_status_message(int status);

typedef struct {
  char id[80];
  char name[120];
  int allow_plugin_edits; /* 0 unless the profile says otherwise */
  int disabled;
  int avatar_present;     /* the profile object included avatar, even when it was null */
  char avatar_kind[12];   /* "", "preset", "image" */
  char avatar_id[24];     /* preset id */
} MtProfile;

/* Display name: trimmed, 1 to 32 characters, no control characters. out receives the trimmed name. */
int mt_display_name_ok(const char *in, char *out, size_t cap);
int mt_avatar_preset_ok(const char *id);
int mt_avatar_preset_count(void);
const char *mt_avatar_preset_id(int i);
/* The profile's avatar object, or NULL when the key is absent. A JSON null is returned as a null item. */
const cJSON *mt_profile_avatar(const cJSON *body);
/* PATCH error text. Prefers the server's JSON error. 405 without one means the route is unavailable. */
void mt_patch_message(int status, const unsigned char *body, size_t n, char *out, size_t cap);
/* PATCH bodies. The caller owns the returned object. */
cJSON *mt_patch_name_body(const char *name);
cJSON *mt_patch_avatar_preset_body(const char *id);
cJSON *mt_patch_avatar_image_body(const char *data_url);
cJSON *mt_patch_avatar_clear_body(void);
cJSON *mt_patch_rating_sources_body(const char *csv);
/* rating_sources from a profile or bootstrap. 1 when the key was present. out is a csv of known source ids. */
int mt_rating_sources_csv(const cJSON *body, char *out, size_t cap);
/* Image avatar data URL from a profile or PATCH reply, snake_case or camelCase. "" when absent. */
const char *mt_avatar_data_url_of(const cJSON *body);
/* Standard base64, with padding. Returns the written length, or 0. */
size_t mt_b64_encode(const unsigned char *in, size_t n, char *out, size_t cap);
size_t mt_b64_decode(const char *in, unsigned char *out, size_t cap);
/* data:image/jpeg;base64,... for a JPEG that is already within the avatar limit. */
int mt_avatar_data_url(const unsigned char *jpeg, size_t n, char *out, size_t cap);
#define MT_AVATAR_MAX 153600 /* 150 KB */

/* 1 when the body is a bootstrap object. profile, settings, plugins and history may be absent. */
int mt_parse_bootstrap(const cJSON *body, MtProfile *profile, const cJSON **settings, const cJSON **plugins, const cJSON **history);

/* Local preference keys the phone keeps, written into the settings object the server stores. */
cJSON *mt_settings_from_prefs(const cJSON *prefs);
/* Apply a settings object onto prefs (a mutable object of local keys). Returns how many keys changed. */
int mt_settings_apply(cJSON *prefs, const cJSON *settings);
/* Write the subtitle appearance fields the sync server stores onto a settings object. */
void mt_subs_appearance_write(cJSON *settings, const cJSON *prefs);

/* Plugins in sort_order. Accepts a bare array or { "plugins": [...] }. Result is a new addon array. */
cJSON *mt_plugins_to_addons(const cJSON *plugins);
cJSON *mt_addons_to_plugins(const cJSON *addons);
int mt_plugins_locked(const MtProfile *profile);

/* History last-write-wins. local and incoming are library objects keyed by title id, or arrays of items.
   Returns a new library object. Items carry updatedAt (or _mtime). */
cJSON *mt_history_merge(const cJSON *local, const cJSON *incoming);
cJSON *mt_history_payload(const cJSON *lib);
double mt_item_time(const cJSON *item);

/* Playback telemetry helpers. source_host is the hostname only: scheme, userinfo, port, path, query and
   fragment are dropped, so a debrid token in the address never leaves the device. */
void mt_source_host(const char *url, char *out, size_t cap);
void mt_source_quality(const char *text, char *out, size_t cap);
void mt_clean_label(const char *in, char *out, size_t cap);
void mt_public_url(const char *in, char *out, size_t cap);
/* Device facts stamped onto history items that do not already carry them. */
void mt_history_device(const char *platform, const char *name, const char *app_version);

/* Missing preferred-language subtitle log. reason is chosen from the lookup facts.
   source_name is cleaned so a stream address or token never leaves the device. */
const char *mt_submiss_reason(int total, int failed);
cJSON *mt_submiss_payload(const char *item_id, const char *video_id, const char *item_type, const char *title,
                          const char *const *preferred, int npreferred,
                          const char *const *available, int navailable,
                          int total, const char *const *addons, int naddons,
                          const char *source_addon, const char *source_name,
                          const char *reason, const char *action,
                          const char *device_platform, const char *device_name, const char *app_version,
                          int season, int episode);
/* Active playback milliseconds accumulated since the previous successful history sync. */
void mt_watch_add(const char *id, double ms);
double mt_watch_delta(const char *id);
void mt_watch_stamp(cJSON *payload);
void mt_watch_take(void);    /* the stamped amounts are in flight */
void mt_watch_commit(void);  /* sync succeeded: drop the in-flight amounts */
void mt_watch_rollback(void); /* sync failed: put the in-flight amounts back */
/* Home catalog helpers. A For you / Pentru dvs. / Recommended for you title is hidden. */
int mt_foryou_title(const char *title);
const cJSON *mt_cinema_metas(const cJSON *body);

#endif
