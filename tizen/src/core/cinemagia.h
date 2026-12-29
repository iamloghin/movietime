/* Cinemagia Romanian trailers: autocomplete, title+year match, every trailer_holder
   (including hidden), durations, trailer page /if/<id>, iframe MP4. Active only when
   the resolved UI language is Romanian. Answers come back on the main thread;
   cine_tick() must run once a frame. A finished job keeps a ref until the tick
   delivers it (c_finish / cine_tick). */
#ifndef SB_CINEMAGIA_H
#define SB_CINEMAGIA_H
#include <stddef.h>

#define CINE_UA "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/124.0.0.0 Safari/537.36"
#define CINE_MAX 16

typedef struct {
  char url[512];     /* https://www.cinemagia.ro/trailer/... */
  char dur[16];      /* 2m39s / 1m / 30s, "" when unknown */
  int  sec;          /* seconds, 0 unknown */
} CineTrailer;

typedef struct {
  CineTrailer t[CINE_MAX];
  int n;
  char page[512];
  char err[32];      /* "" on success */
} CineList;

typedef struct {
  char url[2048];    /* preferred MP4 */
  char alt[2048];    /* 360p fallback, "" when none */
  char err[32];
} CinePlay;

typedef void (*CineListCb)(const CineList *list, void *ud);
typedef void (*CinePlayCb)(const CinePlay *play, void *ud);

int  cine_ro(void);                          /* resolved app language is Romanian */
void cine_www(const char *in, char *out, size_t cap); /* m.cinemagia.ro -> www, keep the rest */
void cine_unescape_url(char *url);           /* \/ -> /, strip ?&q=... */
void cine_fmt_dur(int mm, int ss, char *out, size_t cap);
int  cine_parse_dur(const char *mmss, int *sec, char *fmt, size_t cap);
int  cine_parse_autocomplete(const char *json, const char *title, const char *year, const char *imdb,
                             char *page, size_t cap);
int  cine_page_imdb_ok(const char *html, const char *imdb); /* 0 only when a different tt... is present */
int  cine_parse_holders(const char *html, CineTrailer *out, int max);
int  cine_parse_iframe_id(const char *html, char *id, size_t cap); /* /if/<id> stripped of & and ? */
int  cine_parse_mp4(const char *html, char *best, size_t bcap, char *alt, size_t acap);
int  cine_year_of(const char *s, char *out, size_t cap);

unsigned cine_prefetch(const char *title, const char *year, const char *imdb, CineListCb cb, void *ud);
unsigned cine_resolve(const char *trailerUrl, CinePlayCb cb, void *ud);
void     cine_cancel(unsigned tok);
void     cine_tick(void);
int      cine_cached(const char *title, const char *year, const char *imdb, CineList *out);
void     cine_forget(void);                   /* navigation: drop the prefetch */

/* test helpers: job lifetime without the network */
unsigned cine_test_hold(void);
void     cine_test_finish(unsigned tok);
int      cine_test_refs(unsigned tok);
int      cine_test_delivered(unsigned tok);
#endif
