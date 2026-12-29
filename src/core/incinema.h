/* MovieTime "În cinema" catalog and the Details label for those films. */
#ifndef SB_INCINEMA_H
#define SB_INCINEMA_H
#include "core/stremio.h"

void incinema_refresh(void);                 /* GET /api/v1/catalog/in-cinema, kept until the next refresh */
int  incinema_ready(void);                   /* 1 once a catalog answer is in (even if empty) */
int  incinema_count(void);
int  incinema_copy(ItemList *out);           /* copies the current films; 0 when there are none */
int  incinema_has(const char *imdb);         /* 1 when the catalog lists this id */
void incinema_lookup(const char *imdb);      /* GET .../in-cinema/{id}; 404 hides the label */
/* 1 and the label written when this film is in cinema. The text stays put across meta refreshes. */
int  incinema_label(const char *imdb, char *out, size_t cap);
unsigned incinema_gen(void);                 /* bumps when the Home catalog answer changes */
/* Test helpers: no network. */
void incinema_test_reset(void);
int  incinema_test_catalog(const char *json);
int  incinema_test_movie(const char *imdb, int http, const char *json);
void incinema_format_label(const char *status, const char *isoDate, const char *lang, char *out, size_t cap);
#endif
