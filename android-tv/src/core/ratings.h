/* Shared title ratings for poster bars and the Details badges.
   Keyed by IMDb id, kept in memory and on disk, filled in batches from the MovieTime backend.
   Separate from reviews_get and from the slim catalog cache. */
#ifndef SB_RATINGS_H
#define SB_RATINGS_H
#include <stddef.h>

#define RT_SRC_MAX 10
#define RT_PREF_MAX 10

typedef struct {
  char source[20];
  float value;
  float scale;
  int votes;
} RtScore;

typedef struct {
  char id[24];
  RtScore score[RT_SRC_MAX];
  int n;
} RtItem;

void ratings_init(void);
void ratings_want(const char *id);
void ratings_scroll(void);
void ratings_tick(void);
const RtItem *ratings_get(const char *id);
const RtScore *ratings_score(const RtItem *it, const char *source);
unsigned ratings_gen(void);

int ratings_source_count(void);
const char *ratings_source_id(int i);
const char *ratings_source_label(const char *source);
void ratings_format(const RtScore *s, char *out, size_t cap);

int ratings_pref_count(void);
const char *ratings_pref_at(int i);
int ratings_pref_has(const char *source);
void ratings_pref_apply(const char *csv);
void ratings_pref_save(const char *csv);
const char *ratings_pref_csv(void);
void ratings_pref_toggle(const char *source);
void ratings_pref_move(const char *source, int dir);

int ratings_rated_poster(const char *url);
int ratings_parse(const char *json, RtItem *out, int max);
void ratings_store(const RtItem *it);
void ratings_bar_draw(const char *id, float x, float y, float w);

#endif
