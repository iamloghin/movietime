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
  char preferred[3][24]; int npref;
  char available[NOSUB_LANG_MAX][24]; int navail;
  int total_subtitles;
  char addons[NOSUB_ADDON_MAX][96]; int naddons;
  char source_addon[96], source_name[256];
  int lookup_failed; /* stream / subtitle lookup failed or timed out */
} NosubSnap;

void nosubok_norm(const char *id, char *out, size_t cap); /* title id: tt123:1:2 -> tt123 */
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
#endif
