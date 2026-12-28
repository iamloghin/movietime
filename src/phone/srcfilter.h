/* Sources addon filter shared by the Details stream sheet and the in-player Sources drawer.
   -1 is the combined All / Toate view, and it is the default whenever a Sources view opens.
   An episode switch keeps that choice: All stays All, and a chosen addon is found again by name. */
#ifndef PH_SRCFILTER_H
#define PH_SRCFILTER_H
#include <string.h>

#define SRC_FILTER_ALL (-1)

static inline int src_filter_default(void) { return SRC_FILTER_ALL; }

/* keepAll: the All chip was selected. keepName: the addon chip last chosen, or "" for All.
   names: addon chip names in addon order. A name that is gone falls back to All. */
static inline int src_filter_keep(int keepAll, const char *keepName, const char *const *names, int n) {
  if (keepAll || !keepName || !keepName[0]) return SRC_FILTER_ALL;
  for (int i = 0; i < n; i++) if (names[i] && !strcmp(names[i], keepName)) return i;
  return SRC_FILTER_ALL;
}

/* 1: this addon's streams belong in the list for the current filter */
static inline int src_filter_shows(int filter, int group) {
  return filter == SRC_FILTER_ALL || filter == group;
}

/* 1: All is showing, so each stream carries its addon badge */
static inline int src_filter_badge(int filter) { return filter == SRC_FILTER_ALL; }

/* Combined list order: every stream, addon by addon, in the addon list's order.
   addonOf(i) is stream i's addon name. out receives stream indexes. Returns how many were written. */
static inline int src_filter_order(int nstream, const char *(*addonOf)(int, void *), void *ud,
                                   const char *const *addons, int naddons, int *out, int max) {
  int n = 0;
  for (int k = 0; k < naddons && n < max; k++) {
    if (!addons[k]) continue;
    for (int i = 0; i < nstream && n < max; i++) {
      const char *a = addonOf(i, ud);
      if (a && !strcmp(a, addons[k])) out[n++] = i;
    }
  }
  /* a stream whose addon is past the chip list still belongs in All */
  for (int i = 0; i < nstream && n < max; i++) {
    const char *a = addonOf(i, ud); int known = 0;
    for (int k = 0; k < naddons && !known; k++) if (addons[k] && a && !strcmp(a, addons[k])) known = 1;
    if (!known) out[n++] = i;
  }
  return n;
}

#endif
