/* MovieTime profile session: the saved User Profile ID, bootstrap, and live sync. */
#ifndef SB_MOVIETIME_H
#define SB_MOVIETIME_H
#include <stddef.h>

void mt_init(void);
int  mt_active(void);                 /* a User Profile ID is saved */
const char *mt_profile_id(void);
const char *mt_display_name(void);
const char *mt_avatar_kind(void);   /* "", "preset", "image" */
const char *mt_avatar_id(void);
const char *mt_avatar_file(void);   /* local JPEG path when the avatar is an image, else "" */
const char *mt_base_url(void);
typedef void (*MtCb)(int ok, const char *err, void *ud);
void mt_set_display_name(const char *name, MtCb cb, void *ud);
void mt_set_rating_sources(const char *csv, MtCb cb, void *ud);
void mt_set_avatar_preset(const char *id, MtCb cb, void *ud);
void mt_set_avatar_jpeg(const unsigned char *jpeg, size_t n, MtCb cb, void *ud);
void mt_clear_avatar(MtCb cb, void *ud);
void mt_set_base_url(const char *url);
int  mt_plugins_editable(void);
/* GET bootstrap for id. On 200 the profile, settings, plugins and history are applied and the id is saved. */
void mt_connect(const char *id, MtCb cb, void *ud);
void mt_refresh(MtCb cb, void *ud);   /* launch / resume / Sync Now */
void mt_sign_out(void);
void mt_tick(void);                   /* debounced settings, history and plugin pushes */
void mt_note_pref(const char *key);   /* a local preference changed */
void mt_note_history(void);           /* watch progress, watched marks or the library changed */
void mt_sync_history_now(void);       /* Mark as Watched / Unwatched: POST /history/sync immediately */
void mt_note_plugins(void);           /* the addon list changed */
int  mt_session_lost_take(void);      /* 403 on refresh: the UI returns to the ID screen */
/* Fire-and-forget missing-subtitle log. Never blocks playback; a 5 s timeout, and a failure is ignored. */
void mt_log_subtitle_missing(const char *type, const char *id, const char *vid, const char *title,
                             const char *source_addon, const char *source_name, const char *action);
/* The player reports languages it actually found, including embedded tracks. */
void mt_log_subtitle_missing_found(const char *type, const char *id, const char *vid, const char *title,
                                   const char *source_addon, const char *source_name, const char *action,
                                   const char *const *langs, int nlangs, int total, int failed);

#endif
