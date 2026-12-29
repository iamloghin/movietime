/* MovieTime cloud: profile-ID session, bootstrap, settings, watch history, missing-subtitle
   log, and the Home "În cinema" catalog. Talks to https://movietime-sync.vercel.app. */
#ifndef SB_MOVIETIME_H
#define SB_MOVIETIME_H
#include "core/stremio.h"
#include "cJSON.h"
#include <stddef.h>

#define MT_BASE "https://movietime-sync.vercel.app"
#define MT_PLATFORM "lg_webos"

int  mt_norm_id(const char *in, char *out, size_t cap); /* uppercase alphanumeric; 0 if empty/invalid */
int  mt_connected(void);
const char *mt_profile_id(void);
const char *mt_display_name(void);
int  mt_allow_plugin_edits(void);

typedef void (*MtCb)(int ok, const char *err, void *ud);

enum { MT_AV_NONE = 0, MT_AV_PRESET = 1, MT_AV_IMAGE = 2 };
int  mt_name_ok(const char *in, char *out, size_t cap); /* trim; 1–32 characters */
int  mt_avatar_kind(void);
const char *mt_avatar_id(void);
const char *mt_avatar_data_url(void);
unsigned mt_avatar_serial(void);
int  mt_preset_count(void);
const char *mt_preset_id(int i);
const char *mt_preset_label(int i);                    /* English key: Fox, Owl, … */
const char *mt_preset_url(int i);                      /* optional picture; empty while the drawn face is used */
int  mt_preset_kind(const char *id);                   /* face kind, or -1 when the id is unknown */
int  mt_preset_known(const char *id);                  /* 1 when the id is in the current preset list */
int  mt_apply_public_profile(const cJSON *j);           /* PATCH 200: display_name, avatar */
void mt_patch_name(const char *name, MtCb cb, void *ud);
void mt_patch_avatar_preset(const char *id, MtCb cb, void *ud);
void mt_patch_avatar_clear(MtCb cb, void *ud);
void mt_patch_rating_sources(const char *csv, MtCb cb, void *ud);
int  mt_rating_sources_csv(const cJSON *body, char *out, size_t cap);
void mt_profile_hdr(char *out, size_t cap);

void mt_connect(const char *id, MtCb cb, void *ud);     /* bootstrap, apply, remember the id */
void mt_bootstrap(MtCb cb, void *ud);                   /* refresh from the stored id */
void mt_disconnect(void);
void mt_tick(void);
void mt_remember_id(void);

void mt_settings_touch(const char *key);                /* a local setting changed: PUT soon */
int  mt_settings_key(const char *key);

void mt_history_progress(const char *id, const char *type, const char *name, const char *poster,
                         const char *vid, int season, int episode, double offsetMs, double durationMs,
                         int completed, int timesWatched);
void mt_history_watch_tick(int playing, float dt);      /* accumulate time_watched_delta_ms while playing */
void mt_history_flush(void);
void mt_play_telemetry(const char *subLang, const char *subLabel, const char *addon, const char *source, const char *quality);

void mt_sanitize_source(const char *in, char *out, size_t cap);
int  mt_lang_match(const char *a, const char *b);       /* ro/ron/rum, en/eng */

int  mt_missing_remembered(const char *titleId);
void mt_missing_remember(const char *titleId);
void mt_subtitle_missing(const char *itemId, const char *videoId, const char *itemType, const char *title,
                         const char *reason, const char *action, const char *const *avail, int nAvail,
                         int totalSubs, const char *sourceAddon, const char *sourceName);

int  mt_cinema_items(ItemList *out);                   /* cached În cinema row; 0 if empty/offline */
void mt_cinema_refresh(void);
void mt_cinema_lookup(const char *id);                 /* GET in-cinema/{id}; 404 hides the label */
int  mt_cinema_label(const char *id, int romanian, char *out, int cap); /* 1 when the Details label is shown */
void mt_cinema_note(const cJSON *movie);               /* remember digital_status / digital_release_date */
void mt_cinema_mark_missing(const char *id);           /* 404: hide */
int  mt_apply_bootstrap(const cJSON *j);                /* plugins, settings, history; 1 ok */
int  mt_parse_cinema(const cJSON *j, ItemList *out);

#endif
