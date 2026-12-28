#include "core/srcfilt.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

static int ci_has(const char *h, const char *n) {
  if (!h || !n || !*n) return 0;
  size_t k = strlen(n);
  for (; *h; h++) {
    size_t i = 0;
    while (i < k && h[i] && tolower((unsigned char)h[i]) == tolower((unsigned char)n[i])) i++;
    if (i == k) return 1;
  }
  return 0;
}

int srcfilt_fallback(const char *name, const char *id) {
  return ci_has(name, "torbox-fallback") || ci_has(name, "torbox_fallback") || ci_has(name, "torbox fallback")
      || ci_has(id, "torbox-fallback") || ci_has(id, "torbox_fallback") || ci_has(id, "torbox fallback");
}

void srcfilt_order(const char *const *names, const char *const *ids, int n, int *order) {
  if (!order || n <= 0) return;
  int k = 0;
  for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < n; i++) {
      const char *nm = names ? names[i] : NULL, *id = ids ? ids[i] : NULL;
      int fb = srcfilt_fallback(nm, id);
      if (pass ? fb : !fb) order[k++] = i;
    }
  while (k < n) order[k] = k, k++;
}

int srcfilt_default_tab(void) { return SRCFILT_ALL; }
int srcfilt_nchips(int naddons) { return 1 + (naddons > 0 ? naddons : 0); }
int srcfilt_total(const int *counts, int n) {
  int t = 0; if (!counts || n <= 0) return 0;
  for (int i = 0; i < n; i++) if (counts[i] > 0) t += counts[i];
  return t;
}
int srcfilt_show_tag(int tab) { return tab == SRCFILT_ALL; }

int srcfilt_combine(const int *counts, int n, int per, int cap, int *out_g, int *out_i) {
  int rows = 0; if (!counts || n <= 0 || cap <= 0) return 0;
  if (per < 1) per = 1;
  for (int g = 0; g < n && rows < cap; g++) {
    int lim = counts[g] < per ? counts[g] : per; if (lim < 0) lim = 0;
    for (int i = 0; i < lim && rows < cap; i++) {
      if (out_g) out_g[rows] = g;
      if (out_i) out_i[rows] = i;
      rows++;
    }
  }
  return rows;
}

void srcfilt_keep_tab(char *keep, size_t cap, int tab, const char *const *names, int n) {
  if (!keep || !cap) return;
  keep[0] = 0;
  if (tab <= SRCFILT_ALL || !names || tab - 1 >= n) return;
  const char *nm = names[tab - 1]; if (!nm) return;
  snprintf(keep, cap, "%s", nm);
}

int srcfilt_restore_tab(const char *keep, const char *const *names, int n) {
  if (!keep || !keep[0] || !names || n <= 0) return SRCFILT_ALL;
  for (int i = 0; i < n; i++) if (names[i] && !strcmp(names[i], keep)) return i + 1;
  return SRCFILT_ALL;
}

int srcfilt_vid_changed(const char *oldvid, const char *newvid) {
  if (!newvid) newvid = "";
  if (!oldvid) oldvid = "";
  return strcmp(oldvid, newvid) != 0;
}
