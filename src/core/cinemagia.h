/* Cinemagia Romanian trailers: autocomplete, title+year match, every trailer_holder
   on the desktop movie page, duration labels, iframe MP4s. Active only when the
   resolved app language is Romanian. Answers come back on the main thread;
   cine_tick() must run once a frame. c_finish holds a job ref until cine_tick
   delivers. */
#ifndef SB_CINEMAGIA_H
#define SB_CINEMAGIA_H
#include <stddef.h>

#define CINE_UA "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/124.0.0.0 Safari/537.36"
#define CINE_MAX 16

typedef struct {
  char page[512];     /* trailer page URL */
  char dur[16];       /* 2m39s / 1m / 30s */
  int  sec;           /* duration in seconds, 0 unknown */
} CineTrailer;

typedef struct {
  char url[2048];     /* preferred MP4 */
  char alt[2048];     /* 360p fallback, or "" */
  char name[128];
} CinePlay;

typedef void (*CineListCb)(const CineTrailer *list, int n, const char *err, void *ud);
typedef void (*CinePlayCb)(const CinePlay *p, const char *err, void *ud);

int  cine_ro(void);                         /* resolved UI language is Romanian */
void cine_rewrite_url(const char *in, char *out, size_t cap); /* m. -> www. */
void cine_unescape_url(char *url);          /* \/ -> /, strip ?&q= */
int  cine_year_of(const char *s);           /* "2026" / 2026 / missing -> 0 */
int  cine_parse_autocomplete(const char *json, const char *title, int year, const char *imdb,
                             char *pageUrl, size_t cap);
int  cine_parse_movie(const char *html, const char *imdb, CineTrailer *out, int max);
void cine_format_dur(const char *mmss, char *out, size_t cap, int *sec);
int  cine_iframe_id(const char *html_or_url, char *out, size_t cap); /* /if/<id> stripped */
int  cine_pick_mp4(const char *html, char *best, size_t bcap, char *alt, size_t acap);

/* prefetch / list for a title; token for cine_cancel. 0 when not Romanian. */
unsigned cine_list(const char *title, int year, const char *imdb, CineListCb cb, void *ud);
unsigned cine_play(const char *trailerPage, CinePlayCb cb, void *ud);
void     cine_cancel(unsigned tok);
void     cine_tick(void);
int      cine_cached(const char *title, int year, const char *imdb, CineTrailer *out, int max); /* -1 unknown, else count */
#endif
