/* MovieTime profile sync: userProfileId bootstrap, settings, plugins, watch history and playback telemetry. */
#ifndef SB_MTSYNC_H
#define SB_MTSYNC_H
#include "cJSON.h"
#include <stddef.h>

#define MT_SYNC_DEFAULT "https://movietime-sync.vercel.app"
#define MT_ID_MAX 64
#define MT_URL_MAX 256

typedef struct {
  char item_id[128], item_type[16], name[256], poster[512], video_id[160];
  double time_offset, duration;
  int watched, in_library;
  int times_watched, flagged_watched, completed;
  double time_watched_delta_ms; /* active playback ms since the previous successful sync */
  char watch_status[16]; /* completed | in_progress | not_started */
  char updated_at[40];
  char subtitle_lang[24], subtitle_label[96], subtitle_source[16];
  double subtitle_delay;
  char subtitle_sync_mode[16]; /* "Ref sub" | "Audio" | "Manual" | "" for null */
  char audio_lang[24], audio_track[96];
  char source_name[256], source_addon[96], source_quality[64], source_host[128];
  char device_platform[24], device_name[80], app_version[32];
} MtHist;

int  mtsync_norm_id(const char *in, char *out, size_t cap);          /* 1 when alphanumeric and non-empty after trim */
void mtsync_source_host(const char *url, char *out, size_t cap);     /* hostname only */
void mtsync_strip_query(const char *url, char *out, size_t cap);
const char *mtsync_status_msg(int http);                             /* 404 / 403 messages, else NULL */
const char *mtsync_boot_err(int http, int parsed);                   /* 404 only for a real missing profile */
int  mtsync_signed_in(void);
const char *mtsync_profile_id(void);
const char *mtsync_display_name(void);
int  mtsync_norm_name(const char *in, char *out, size_t cap); /* trim; 1 when 1..32 characters */
const char *mtsync_avatar_kind(void);   /* "preset", "image", or "" */
const char *mtsync_avatar_id(void);
const char *mtsync_avatar_path(void);   /* local file for an image avatar, else "" */
void mtsync_apply_public_profile(const cJSON *p); /* bootstrap profile or PATCH response */
const char *mtsync_sync_url(void);
void mtsync_set_sync_url(const char *url);
int  mtsync_plugin_edits_allowed(void);
int  mtsync_parse_bootstrap(const cJSON *j, cJSON **pluginsOut, cJSON **historyOut); /* 1 ok; plugins/history owned by caller if non-NULL */
cJSON *mtsync_plugins_to_addons(const cJSON *plugins);               /* addon array with transportUrl + manifest, sort_order */
cJSON *mtsync_history_to_lib_item(const cJSON *h);                   /* one Stremio-shaped library item */
int  mtsync_lww_remote_wins(const char *remoteAt, const char *localAt);
cJSON *mtsync_settings_put_body(void);                               /* caller frees */
cJSON *mtsync_history_item_json(const MtHist *h);                    /* caller frees */
const char *mtsync_watch_status(const MtHist *h);                    /* completed / in_progress / not_started */
int  mtsync_watch_completed(const MtHist *h);
int  mtsync_times_watched(const MtHist *h);                          /* >= 1 when marked watched */
void mtsync_apply_settings(const cJSON *settings);
void mtsync_apply_plugins(const cJSON *plugins);
void mtsync_apply_history(const cJSON *history, int replace);
typedef void (*MtCb)(int ok, const char *err, void *ud);
void mtsync_connect(const char *profileId, MtCb cb, void *ud);       /* initial sign-in: replace library */
void mtsync_sync(int replaceHistory, MtCb cb, void *ud);             /* launch / resume / Sync Now */
void mtsync_sync_force(void);                                       /* the next sync asks the server even if the kept bootstrap is fresh */
void mtsync_set_display_name(const char *name, MtCb cb, void *ud);
void mtsync_set_rating_sources(const char *csv, MtCb cb, void *ud);
void mtsync_profile_header(char *out, size_t cap); /* "X-MovieTime-Profile: id", or empty when signed out */
void mtsync_set_avatar_preset(const char *id, MtCb cb, void *ud);
void mtsync_clear_avatar(MtCb cb, void *ud);
void mtsync_push_settings(void);
void mtsync_note_play(const MtHist *h);                              /* latest playback snapshot */
void mtsync_history_soon(int force);                                 /* debounce unless force */
void mtsync_tick(void);
void mtsync_sign_out(void);
int  mtsync_disabled_take(void);                                     /* 1 once after a 403 while signed in */
void mtsync_fill_device(MtHist *h);
void mtsync_watch_add(double ms);          /* active playback only */
double mtsync_watch_ms(void);
void mtsync_watch_reset(void);

typedef struct {
  char item_id[128], video_id[160], item_type[16], title[256];
  int season, episode;
  char preferred[3][24]; int npref;
  char available[24][24]; int navail;
  int total_subtitles;
  char addons[16][96]; int naddons;
  char source_addon[96], source_name[256];
  char reason[40], action[40];
  char device_platform[24], device_name[80], app_version[32];
} MtSubMiss;
void mtsync_safe_source_name(const char *in, const char *fallback, char *out, size_t cap);
cJSON *mtsync_subtitle_missing_json(const MtSubMiss *e); /* caller frees */
void mtsync_subtitle_missing(const MtSubMiss *e);         /* fire-and-forget POST, 5 s timeout */
#endif
