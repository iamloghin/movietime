/* Sources filter: All / Toate first and default, combined list order, addon tags, episode keep. */
#ifndef SB_SRCFILT_H
#define SB_SRCFILT_H
#include <stddef.h>

#define SRCFILT_ALL 0

int  srcfilt_fallback(const char *name, const char *id);
/* Stable order: primary addons keep their place, then every torbox-fallback. order[i] is the original index at place i. */
void srcfilt_order(const char *const *names, const char *const *ids, int n, int *order);
int  srcfilt_default_tab(void); /* 0 = All / Toate */
int  srcfilt_nchips(int naddons); /* All first, then each addon */
int  srcfilt_total(const int *counts, int n);
int  srcfilt_show_tag(int tab); /* 1 when All is selected: each stream row names its addon */
/* Combined list in addon order. per: streams taken from each addon; cap: rows at most. Returns how many rows. */
int  srcfilt_combine(const int *counts, int n, int per, int cap, int *out_g, int *out_i);
void srcfilt_keep_tab(char *keep, size_t cap, int tab, const char *const *names, int n);
int  srcfilt_restore_tab(const char *keep, const char *const *names, int n);
int  srcfilt_vid_changed(const char *oldvid, const char *newvid);
#endif
