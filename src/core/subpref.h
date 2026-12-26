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
int  subpref_blocked(const char *vid);   /* lookup finished and nothing playable */
void subpref_refuse(void);               /* the missing-language message */
#endif
