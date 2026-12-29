/* MovieTime cloud sync: profile-id connect, bootstrap, settings, history,
   missing-subtitle reports, and the In cinema catalog. */
#ifndef SB_MOVIETIME_H
#define SB_MOVIETIME_H
#include "core/stremio.h"
#include "cJSON.h"
#include <stddef.h>

#define MT_BASE "https://movietime-sync.vercel.app"
#define MT_PLATFORM "samsung_tizen"

int  mt_canon_id(const char *raw, char *out, size_t cap); /* uppercase A-Z0-9, 2..32; 0 if invalid */
int  mt_connected(void);
const char *mt_profile_id(void);
int  mt_allow_plugin_edits(void);
void mt_disconnect(void);

/* Pure helpers used by the player and covered by unit tests. */
void mt_sanitize_source(const char *in, char *out, size_t cap);
int  mt_lang_match(const char *a, const char *b); /* ro/ron/rum, en/eng, and the usual aliases */
int  mt_missing_preferred(const char *const *pref, int np, const char *const *have, int nh);
const char *mt_ui_lang(const char *iface); /* ron/ro -> ro, eng/en -> en, else the code */
int  mt_size_index(int percent);           /* subtitle size percent -> the player's size step */
void mt_parse_season_episode(const char *videoId, int *season, int *episode);

typedef void (*MtCb)(int ok, const char *err, void *ud);
void mt_bootstrap(const char *profileId, MtCb cb, void *ud); /* connect or refresh; applies on success */
void mt_refresh(void);                                      /* bootstrap the stored profile, no UI callback */
void mt_tick(void);                                         /* debounced settings push */
void mt_note_setting(const char *key);                      /* a local setting changed */
void mt_push_settings(void);
int  mt_session_bad(void);                                  /* 1 profile gone, 2 disabled; clears the flag */
void mt_note_playback(const char *subLang, const char *subLabel, const char *addon, const char *source, const char *quality);

/* Watch history. deltaMs is active playback since the last successful sync. */
void mt_watch_add(double dtSec, int playing);
long mt_watch_delta(void);
void mt_history_push(const cJSON *libItem, int completed, long deltaMs);
void mt_history_mark(const char *id, const char *type, const char *name, const char *poster,
                     const char *videoId, int season, int episode);

void mt_subtitle_missing(const char *itemId, const char *videoId, const char *itemType, const char *title,
                         int season, int episode, const char *reason,
                         const char *const *available, int nAvailable,
                         const char *sourceAddon, const char *sourceName);
int  mt_sub_remembered(const char *itemId);
void mt_sub_remember(const char *itemId);

/* In cinema row. Returns items copied into out (caller frees out->items). 0 while empty or offline. */
int  mt_cinema_items(ItemList *out);
void mt_cinema_ensure(void);
unsigned mt_cinema_gen(void);
/* 1 when this title is in the cached În cinema catalog. status/date may be empty. */
int  mt_cinema_cached(const char *imdbId, char *status, size_t statusCap, char *date, size_t dateCap);
/* Ask GET /api/v1/catalog/in-cinema/{imdbId}. found 1 = in the catalog, 0 = 404 (hide), -1 = no answer. */
typedef void (*MtCinemaCb)(int found, const char *status, const char *date, void *ud);
void mt_cinema_ask(const char *imdbId, MtCinemaCb cb, void *ud);

/* Connected profile, from bootstrap and from PATCH /api/v1/profiles/{id}. */
const char *mt_display_name(void);
const char *mt_avatar_kind(void);   /* "", "preset", or "image" */
const char *mt_avatar_id(void);     /* preset id */
const char *mt_avatar_file(void);   /* file:// path of a phone image avatar, or "" */
unsigned mt_profile_gen(void);
int  mt_display_name_ok(const char *raw, char *out, size_t cap); /* trim, 1..32 characters, no controls */
void mt_cinema_label(const char *status, const char *date, char *out, size_t cap);
int  mt_avatar_preset_count(void);
const char *mt_avatar_preset_id(int i);
int  mt_avatar_face(const char *id); /* face kind for a preset, or -1 */
void mt_set_display_name(const char *name, MtCb cb, void *ud);
void mt_set_avatar_preset(const char *id, MtCb cb, void *ud);
void mt_clear_avatar(MtCb cb, void *ud);
void mt_profile_hdr(char *out, size_t cap); /* "X-MovieTime-Profile: …", or "" when there is no profile */
void mt_set_rating_sources(const char *const *ids, int n, MtCb cb, void *ud);
const char *mt_avatar_preset_url(int i); /* image URL for a preset, or "" when the picker draws its face */
int  mt_avatar_preset_known(const char *id);
void mt_meta_manifest(char *out, size_t cap); /* per-profile MovieTime Meta manifest, or "" */
int  mt_is_meta_addon(const cJSON *addon);
void mt_meta_ensure(void); /* keep MovieTime Meta first in the stored addon list */
int  mt_release_cmp(const char *a, const char *b); /* vYYYY.MM.DD-N: >0 when a is newer */
#endif
