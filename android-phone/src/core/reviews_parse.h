/* MovieTime reviews payload: TMDB reviews, Trakt rating and spread, Trakt comments. */
#ifndef SB_REVIEWS_PARSE_H
#define SB_REVIEWS_PARSE_H
#include <stddef.h>
#define RP_MAXC 30
#define RP_TEXT 600
typedef struct { char from[8], user[40], text[RP_TEXT], date[40]; int score, likes, spoiler; } RpComment;
typedef struct {
  int ok, trakt, votes, hasDist, dist[10], nc;
  float rating;
  RpComment c[RP_MAXC];
} RpPack;
/* 1 when the JSON is a reviews answer. trakt is 1 when a Trakt rating is present. */
int reviews_parse_backend(const char *json, size_t len, RpPack *out);
#endif
