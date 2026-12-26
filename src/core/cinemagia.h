/* Cinemagia.ro trailers: autocomplete by title and year, confirm the IMDb id on the
   title page, pick a clip of normal length, then the iframe's direct MP4.
   Parsers are independent of the network so tests can feed saved pages. */
#ifndef SB_CINEMAGIA_H
#define SB_CINEMAGIA_H
#include "core/trailer.h"

/* 1 when the UI language is Romanian (explicit or Auto) */
int  cine_lang_wants(const char *lang);
int  cine_wanted(void);

/* Autocomplete JSON -> the best /filme/ URL (query stripped). year 0 = unknown.
   Returns 1 on a title (and year, when known) match. */
int  cine_match_search(const char *json, const char *title, int year, char *url, size_t cap);

/* Ranked candidate URLs, best first. Returns how many were written (at most max). */
int  cine_match_search_n(const char *json, const char *title, int year, char urls[][512], int max);

/* First IMDb title id on a Cinemagia page ("tt" + digits). */
int  cine_page_imdb(const char *html, char *out, size_t cap);
/* 1 when want is empty, the page carries that same id, or the page has no IMDb id yet */
int  cine_imdb_matches(const char *html, const char *want);

/* trailer_holder list: the latest clip, the highest numeric -<id>/. Falls back to the first holder.
   Duration in seconds (0 unknown). */
int  cine_pick_trailer(const char *html, char *url, size_t cap, int *duration, char *name, size_t ncap);

#define CINE_MAX 16
typedef struct { char url[512]; int duration; } CineClip; /* duration seconds, 0 unknown */
/* Every trailer_holder on the movie page, including trailer_hide rows. Page order, deduped by URL.
   Returns how many were written (at most max). */
int  cine_list_trailers(const char *html, CineClip *out, int max);
/* 159 -> "2m39s", 65 -> "1m05s", 60 -> "1m", 30 -> "30s". 0 or negative writes "". */
void cine_format_dur(int seconds, char *out, size_t cap);

/* Trailer page iframe: https://video.cinemagia.ro/if/<id>  (&_ref=... and ?query stripped) */
int  cine_iframe_url(const char *html, char *url, size_t cap);

/* iframe MP4s, including timestamped names. lowQuality prefers 360p; otherwise the sharpest
   (720p, then 360p, then any https .mp4). alt gets the other cut when there is one. */
int  cine_pick_mp4(const char *html, int lowQuality, char *url, size_t cap, char *alt, size_t acap);

/* 1 Cinemagia, 2 classic IMDb/YouTube, 0 neither */
int  cine_choose(int cineOk, int classicOk);

typedef void (*CineCb)(const Trailer *t, const char *err, void *ud);
/* n is the trailer count. err is set only when the lookup itself failed; a page with no trailers is n 0 and err NULL. */
typedef void (*CineListCb)(int n, const CineClip *clips, const char *err, void *ud);
unsigned cine_find(const char *name, int year, const char *imdb, int lowQuality, CineCb cb, void *ud);
unsigned cine_list(const char *name, int year, const char *imdb, CineListCb cb, void *ud);
unsigned cine_play_url(const char *trailerUrl, int duration, int lowQuality, CineCb cb, void *ud);
void     cine_cancel(unsigned tok);
void     cine_tick(void);
#endif
