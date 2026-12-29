/* Preferred subtitle languages (1 to 3) and the "only preferred languages" filter. */
#ifndef SB_SUBPREF_H
#define SB_SUBPREF_H
#include <stddef.h>
#include "core/stremio.h"

#define SUBPREF_MAX 3

/* the kept list, made valid (1 to 3 codes) before it is read */
void subpref_ensure(void);
int  subpref_only(void);                 /* the filter is on */
int  subpref_count(void);
const char *subpref_code(int i);         /* canonical code, or "" */
int  subpref_has(const char *code);
/* 1 added or removed, 0 refused (the last language, or a fourth) */
int  subpref_toggle(const char *code);
/* a track's language, after codes and common names are normalised */
int  subpref_lang_ok(const char *lang);
int  subpref_lang_in(const char *lang, const char *const *codes, int n);
int  subpref_list_toggle(char codes[][8], int *n, const char *code);
/* the names shown for the kept languages, joined with ", " */
void subpref_names(char *out, size_t cap, int romanian);
/* "No subtitles found in …" / "Nu s-au găsit subtitrări în limba …" */
void subpref_missing_fmt(char *out, size_t cap, const char *const *names, int n, int romanian);
void subpref_missing_msg(char *out, size_t cap);

/* pure rules, for the tests and the screens */
int  subpref_source_ok(int filterOn, int lookupDone, int itemHas, int streamHas);
int  subpref_all_blocked(int filterOn, int lookupDone, int streamsDone, int anyOk);

/* look up this video's subtitles and streams; safe to call every frame */
void subpref_watch(const char *type, const char *vid);
void subpref_tick(void);
void subpref_note_stream(const char *vid, const Stream *s);
void subpref_streams_done(const char *vid);
int  subpref_stream_ok(const char *vid, const Stream *s);
int  subpref_blocked(const char *vid);   /* lookup finished and nothing playable, unless this title was allowed */
void subpref_refuse(void);               /* the missing-language message */
/* Titles the viewer agreed to watch without a preferred-language subtitle. Keyed by the title id
   (tt1234567), kept in app storage across restarts. */
void subpref_title_key(const char *idOrVid, char *out, size_t cap);
/* Season and episode from a video id (tt…:2:5, tmdb:9:2:5). 0 when the id is a movie. */
void subpref_video_episode(const char *vid, int *season, int *episode);
int  subpref_nosub_allowed(const char *titleId);
void subpref_nosub_allow(const char *titleId);
int  subpref_missing(const char *vid);   /* lookup finished and no preferred-language subtitle, allowlist ignored */
int  subpref_needs_ask(const char *vid); /* missing preferred subs, and this title is not yet allowed */
/* 0 play, 1 play because this title was remembered, 2 ask first */
int  subpref_play_choice(int missing, int allowed);
/* In-player settle: 1 when the subtitle lists are in, or the settle timer has run out. */
int  subpref_settle_ready(int listsDone, double elapsed, double settle);
/* 1 when preferred languages are required and none of the found languages match. */
int  subpref_playback_missing(int filterOn, int preferredHit);
/* Facts from the last finished lookup, for the missing-subtitle log. */
int  subpref_lookup_total(const char *vid);
int  subpref_lookup_failed(const char *vid);
int  subpref_lookup_langs(const char *vid, char out[][8], int max);
int  subpref_lookup_addons(const char *vid, char out[][64], int max);
#endif
