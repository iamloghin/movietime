/* Preferred subtitle languages (1 to 3) and the "only preferred languages" filter. */
#ifndef SB_PREFSUBS_H
#define SB_PREFSUBS_H
#include "core/stremio.h"

int  prefsubs_only(void);                         /* the filter is on */
int  prefsubs_count(void);                        /* 1..3 */
const char *prefsubs_at(int i);                   /* canonical code, or "" */
int  prefsubs_ok(const char *lang);               /* 1 when the filter is off, or lang matches one preferred */
void prefsubs_ensure(void);                       /* keep min 1 / max 3, default from subsLang */
int  prefsubs_set_slot(int i, const char *code);  /* 0 refused (would drop below 1 or above 3) */
void prefsubs_set_only(int on);
/* a stream carries a preferred-language subtitle of its own */
int  prefsubs_stream_ok(const Stream *s);
/* title-level: any listed subtitle in a preferred language */
int  prefsubs_list_ok(const SubEntry *subs, int n);
void prefsubs_missing_text(char *out, size_t cap); /* RO/EN notice with the language names */
#endif
