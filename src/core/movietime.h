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
int  mt_apply_bootstrap(const cJSON *j);                /* plugins, settings, history; 1 ok */
int  mt_parse_cinema(const cJSON *j, ItemList *out);

#endif
