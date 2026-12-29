/* Preferred subtitle languages (1 to 3) and the "Only preferred languages" filter. */
#ifndef SB_PREFLANG_H
#define SB_PREFLANG_H
#include "core/stremio.h"

#define PREF_MAX 3

int  preflang_only(void);
int  preflang_count(void);
const char *preflang_at(int i);                 /* canonical code, "" past the end */
int  preflang_has(const char *lang);            /* lang matches any preferred */
int  preflang_set_slot(int slot, const char *code); /* slot 0..2; slot 0 cannot be cleared */
int  preflang_set_only(int on);
void preflang_ensure(void);                     /* min 1: fill from Default subtitles */
int  preflang_stream_ok(const Stream *s);       /* 1 when the filter is off or the source has a preferred language */
int  preflang_list_ok(const SubEntry *e, int n);
void preflang_missing_text(char *out, size_t cap); /* RO/EN notice */
#endif
