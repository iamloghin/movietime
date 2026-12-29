/* Shared critic ratings for posters and Details. Memory plus a disk cache of about a day.
   Fetches wait until scrolling stops, then ask for the visible titles and one screen ahead. */
#ifndef SB_MTRATINGS_H
#define SB_MTRATINGS_H
#include <stddef.h>

#define MT_RATE_MAX 10

typedef struct {
  char source[20];
  double value;
  int scale;
  int votes;
} MtRating;

int  mt_rating_source_ok(const char *id);
int  mt_rating_sources(char out[][20], int max); /* profile order, default imdb, tomatoes, metacritic, letterboxd */
void mt_rating_sources_set_local(const char *const *ids, int n);
void mt_rating_label(const char *source, double value, int scale, char *out, size_t cap);
void mt_rating_short(const char *source, char *out, size_t cap);

void mt_ratings_note(const char *id);
void mt_ratings_scroll(void);
void mt_ratings_tick(void);
int  mt_ratings_get(const char *id, MtRating *out, int max); /* sources present for this title; 0 if none yet */
unsigned mt_ratings_gen(void);
void mt_ratings_draw_bar(const char *id, float x, float y, float w, float h);
float mt_ratings_draw_tiles(const char *id, float x, float y, float maxW, int rtl);

int  mt_poster_rated_url(const char *url);
void mt_poster_remember(const char *shown, const char *original);
const char *mt_poster_fallback(const char *shown, char *buf, size_t cap);

/* Parser used by the store and the unit test. Returns the number of titles written. */
struct cJSON;
int  mt_ratings_parse(const struct cJSON *root, char ids[][16], MtRating rows[][MT_RATE_MAX], int counts[], int max);
#endif
