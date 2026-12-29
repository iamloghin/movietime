/* Titles the viewer allowed to play without a preferred-language subtitle, and the
   missing-subtitle snapshot used by the confirmation popup and telemetry. */
#ifndef SB_NOSUBOK_H
#define SB_NOSUBOK_H
#include "core/stremio.h"
#include <stddef.h>

#define NOSUB_LANG_MAX 24
#define NOSUB_ADDON_MAX 16

typedef struct {
  char item_id[SB_ID], video_id[SB_VID], item_type[16], title[256];
  int season, episode; /* 0 when the title is not an episode */
  char preferred[3][24]; int npref;
  char available[NOSUB_LANG_MAX][24]; int navail;
  int total_subtitles;
  char addons[NOSUB_ADDON_MAX][96]; int naddons;
  char source_addon[96], source_name[256];
  int lookup_failed; /* stream / subtitle lookup failed or timed out */
} NosubSnap;

#define NOSUB_SETTLE_S 3.8

typedef struct {
  int armed, decided;
  double t0;
  char item_id[SB_ID], video_id[SB_VID];
} NosubPlay;

void nosubok_norm(const char *id, char *out, size_t cap); /* title id: tt123:1:2 -> tt123, tmdb:9:1:2 -> tmdb:9 */
void nosub_season_episode(const char *video_id, int *season, int *episode);
int  nosubok_has(const char *id);
void nosubok_add(const char *id);
int  nosubok_count(void);

/* 1 when the preferred-language filter is on, streams have arrived, and none of them
   carries a preferred-language subtitle (every stream listed its own subtitles). */
int  nosub_title_missing(const Stream *ss, int n, int streams_done);
int  nosub_stream_missing(const Stream *s);

const char *nosub_reason(int lookup_failed, int total_subtitles);
void nosub_safe_name(const char *in, const char *fallback, char *out, size_t cap);
void nosub_snap_clear(NosubSnap *s);
void nosub_snap_add_lang(NosubSnap *s, const char *lang);
void nosub_snap_add_addon(NosubSnap *s, const char *name);
void nosub_snap_from_streams(NosubSnap *s, const Stream *ss, int n, int streams_done);
void nosub_snap_from_stream(NosubSnap *s, const Stream *st);
void nosub_snap_prefs(NosubSnap *s);
void nosub_play_reset(NosubPlay *p);
void nosub_play_arm(NosubPlay *p, const char *item_id, const char *video_id, double now);
int  nosub_lists_settled(int ext_loading, int adx_loading, int emb_known, double elapsed);
void nosub_lang_canon(const char *in, char *out, size_t cap); /* ro/ron -> rum, en -> eng */
int  nosub_lang_preferred(const char *lang);
int  nosub_any_preferred(const char *const *langs, int n);
/* 0 still waiting, 1 a preferred subtitle is present, 2 missing once lists settle or the 3.8 s timer fires */
int  nosub_play_decide(NosubPlay *p, int pref_hit, int lists_done, double now);
#endif
