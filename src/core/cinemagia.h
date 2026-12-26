/* Cinemagia Romanian trailers: desktop pages only (a Chrome User-Agent, m. rewritten to www.),
   autocomplete by title, every trailer_holder on the movie page, then the iframe MP4.
   Answers come back on the main thread from cine_tick(). Active only when the app language is ro. */
#ifndef SB_CINEMAGIA_H
#define SB_CINEMAGIA_H
#include <stddef.h>

#define CINE_MAX 16
#define CINE_UA "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/124.0.0.0 Safari/537.36"

typedef struct {
  char page[512];     /* the trailer page on www.cinemagia.ro */
  char iframe[256];   /* https://video.cinemagia.ro/if/<id> */
  char mp4[1024];     /* preferred https MP4 */
  char mp4lo[1024];   /* 360p fallback, or "" */
  char dur[16];       /* 2m39s / 1m / 30s, or "" */
  int  sec;           /* duration in seconds, 0 unknown */
} CineTrailer;

typedef struct {
  CineTrailer t[CINE_MAX];
  int n;
  char movie[512];
  char err[64];
} CineList;

typedef void (*CineListCb)(const CineList *list, void *ud);
typedef void (*CinePlayCb)(const CineTrailer *t, const char *err, void *ud);

/* parse helpers (tests feed fixtures; the TV uses the same) */
void cine_www(char *url, size_t cap);                         /* m.cinemagia.ro -> www., strip ?&q= */
int  cine_parse_autocomplete(const char *json, const char *title, const char *year, const char *imdb,
                             char *urlOut, size_t cap);       /* 1 when a movie URL was chosen */
int  cine_parse_holders(const char *html, CineTrailer *out, int max); /* all holders, page order, URL-deduped */
int  cine_parse_iframe_id(const char *html, char *out, size_t cap);    /* /if/<id> without ? or & */
int  cine_parse_mp4(const char *html, char *hi, size_t hic, char *lo, size_t loc); /* any https mp4, 720p over 360p */
void cine_fmt_dur(int mm, int ss, char *out, size_t cap);
int  cine_year_of(const char *s);                              /* "2026", "2026–", or 0 */
int  cine_ro(void);                                           /* resolved app language is Romanian */

/* prefetch the list for a title page (no-op unless Romanian). cine_cancel on leave. */
unsigned cine_prefetch(const char *title, const char *year, const char *imdb, CineListCb cb, void *ud);
unsigned cine_resolve(const char *pageUrl, CinePlayCb cb, void *ud); /* one trailer page -> MP4 */
void     cine_cancel(unsigned tok);
void     cine_tick(void);
int      cine_list_count(void);     /* last delivered prefetch count, -1 while loading / none */
int      cine_list_ready(void);
const CineList *cine_list_cached(void);
#endif
