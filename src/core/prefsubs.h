/* Preferred subtitle languages (1 to 3) and the "Only preferred subtitle languages" filter. */
#ifndef SB_PREFSUBS_H
#define SB_PREFSUBS_H
#include "core/stremio.h"

#define PREFSUBS_MAX 3

int  prefsubs_only(void);
void prefsubs_set_only(int on);
int  prefsubs_count(void);
const char *prefsubs_at(int i);                 /* canonical code, or "" */
int  prefsubs_set_slot(int slot, const char *code); /* slot 0..2; "" clears 1 and 2; slot 0 cannot clear */
void prefsubs_ensure(void);                     /* at least one language (from subsLang / rum) */
int  prefsubs_lang_ok(const char *code);        /* 1 if the filter is off or the language is preferred */
int  prefsubs_list_has(const SubEntry *e, int n);
int  prefsubs_stream_ok(const Stream *s, const SubEntry *titleSubs, int nTitle, int titleKnown);
void prefsubs_missing_msg(char *out, size_t cap); /* RO/EN notice naming the preferred languages */
void prefsubs_title_reset(void);
void prefsubs_title_got(const SubEntry *e, int n);
int  prefsubs_title_known(void);
int  prefsubs_title_ok(void);
const SubEntry *prefsubs_title_subs(int *n);
#endif
