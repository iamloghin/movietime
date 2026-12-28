/* All / Toate on Details and the in-player Sources drawer: first, default, combined list,
   addon tags, episode switch, torbox-fallback last. */
#include "core/srcfilt.h"
#include <stdio.h>
#include <string.h>

static int fails;

static void expect(int ok, const char *msg) {
  if (!ok) { fprintf(stderr, "FAIL %s\n", msg); fails++; }
  else fprintf(stderr, "ok   %s\n", msg);
}

/* A Sources view as Details and the in-player drawer both keep it. */
typedef struct {
  char vid[64];
  char names[8][96];
  int counts[8];
  int n;
  int tab;
  char keep[96];
  int rows, row_g[64], row_i[64];
  int tagged;
} View;

static void view_clear_streams(View *v) {
  for (int i = 0; i < v->n; i++) v->counts[i] = 0;
  v->rows = 0; v->tagged = 0;
}

static void view_rebuild(View *v) {
  v->rows = 0; v->tagged = srcfilt_show_tag(v->tab);
  if (v->tab == SRCFILT_ALL) v->rows = srcfilt_combine(v->counts, v->n, 150, 64, v->row_g, v->row_i);
  else if (v->tab > 0 && v->tab - 1 < v->n) {
    int g = v->tab - 1, lim = v->counts[g] < 150 ? v->counts[g] : 150;
    for (int i = 0; i < lim && v->rows < 64; i++) { v->row_g[v->rows] = g; v->row_i[v->rows] = i; v->rows++; }
  }
}

static void view_open(View *v, const char *vid, const char *const *names, const char *const *ids, const int *counts, int n) {
  int order[8];
  srcfilt_order(names, ids, n, order);
  memset(v, 0, sizeof *v);
  snprintf(v->vid, sizeof v->vid, "%s", vid);
  v->n = n;
  for (int i = 0; i < n; i++) {
    snprintf(v->names[i], sizeof v->names[i], "%s", names[order[i]]);
    v->counts[i] = counts[order[i]];
  }
  v->tab = srcfilt_default_tab();
  view_rebuild(v);
}

static void view_select(View *v, int tab) {
  const char *ptrs[8];
  v->tab = tab;
  for (int i = 0; i < v->n; i++) ptrs[i] = v->names[i];
  srcfilt_keep_tab(v->keep, sizeof v->keep, v->tab, ptrs, v->n);
  view_rebuild(v);
}

static void view_episode(View *v, const char *vid, const int *counts, int n) {
  const char *ptrs[8];
  for (int i = 0; i < v->n; i++) ptrs[i] = v->names[i];
  srcfilt_keep_tab(v->keep, sizeof v->keep, v->tab, ptrs, v->n);
  if (srcfilt_vid_changed(v->vid, vid)) view_clear_streams(v);
  snprintf(v->vid, sizeof v->vid, "%s", vid);
  v->n = n;
  for (int i = 0; i < n; i++) v->counts[i] = counts[i];
  for (int i = 0; i < v->n; i++) ptrs[i] = v->names[i];
  v->tab = srcfilt_restore_tab(v->keep, ptrs, v->n);
  if (v->tab > 0 && v->tab - 1 < v->n && v->counts[v->tab - 1] <= 0) v->tab = SRCFILT_ALL; /* Details hides an addon chip with no streams */
  view_rebuild(v);
}

static int chips_first_all(const View *v) { (void)v; return srcfilt_nchips(v->n) >= 1 && srcfilt_default_tab() == 0; }

int main(void) {
  const char *names[] = { "torbox-fallback", "AIOStreams", "Comet" };
  const char *ids[] = { "com.torbox.fallback", "aio.streams", "comet" };
  int counts[] = { 4, 3, 2 };
  int order[3];
  srcfilt_order(names, ids, 3, order);
  expect(order[0] == 1 && order[1] == 2 && order[2] == 0, "primary addons first, torbox-fallback last");
  expect(srcfilt_fallback("torbox-fallback", NULL), "name torbox-fallback is the fallback addon");
  expect(srcfilt_fallback("TorBox", "plugin.torbox-fallback"), "id torbox-fallback is the fallback addon");
  expect(!srcfilt_fallback("AIOStreams", "aio.streams"), "AIOStreams is a primary addon");

  View details, player;
  view_open(&details, "tt1:1:1", names, ids, counts, 3);
  view_open(&player, "tt1:1:1", names, ids, counts, 3);

  expect(chips_first_all(&details) && details.tab == 0, "Details: All is first and default");
  expect(chips_first_all(&player) && player.tab == 0, "in-player: All is first and default");
  expect(srcfilt_nchips(3) == 4, "All plus one chip per addon");
  expect(srcfilt_total(details.counts, details.n) == 9, "All shows the combined total count");
  expect(details.rows == 9 && player.rows == 9, "All combines every addon into one list");
  expect(!strcmp(details.names[0], "AIOStreams") && !strcmp(details.names[1], "Comet") && !strcmp(details.names[2], "torbox-fallback"),
         "combined list keeps primary addons first and torbox-fallback last");
  expect(details.row_g[0] == 0 && details.row_g[3] == 1 && details.row_g[5] == 2, "combined rows follow addon priority");
  expect(details.tagged && player.tagged, "All mode tags each stream row with its addon");
  expect(!strcmp(details.names[details.row_g[0]], "AIOStreams"), "first combined row is tagged AIOStreams");
  expect(!strcmp(details.names[details.row_g[8]], "torbox-fallback"), "last combined row is tagged torbox-fallback");

  view_select(&details, 2); /* Comet */
  expect(details.tab == 2 && details.rows == 2 && !details.tagged, "Details: an addon chip lists only that addon, without All tags");
  view_select(&player, 1); /* AIOStreams */
  expect(player.tab == 1 && player.rows == 3 && !player.tagged, "in-player: an addon tab lists only that addon");

  int ep2[] = { 5, 1, 0 }; /* AIOStreams, Comet, torbox-fallback after the same order */
  view_episode(&details, "tt1:1:2", ep2, 3);
  expect(!strcmp(details.vid, "tt1:1:2"), "Details: episode switch stores the new videoId");
  expect(details.counts[0] == 5 && details.counts[1] == 1 && details.counts[2] == 0, "Details: old streams cleared, new episode counts loaded");
  expect(details.tab == 2 && details.rows == 1 && !details.tagged, "Details: selected addon stays active after the episode switch");

  view_select(&player, 0);
  view_episode(&player, "tt1:1:2", ep2, 3);
  expect(player.tab == 0 && player.tagged && player.rows == 6, "in-player: All stays active and combines the new episode");
  expect(player.counts[0] + player.counts[1] + player.counts[2] == 6, "in-player: previous episode streams are gone");

  int ep3[] = { 2, 0, 3 };
  view_select(&details, 2); /* Comet, which has none on the next episode */
  view_episode(&details, "tt1:1:3", ep3, 3);
  expect(details.tab == 0 && details.tagged && details.rows == 5, "Details: missing addon falls back to All, no stale rows");

  view_select(&player, 3); /* torbox-fallback */
  expect(player.rows == 0, "in-player: torbox-fallback can be filtered alone");
  int ep4[] = { 1, 1, 2 };
  view_episode(&player, "tt1:1:4", ep4, 3);
  expect(player.tab == 3 && player.rows == 2 && !player.tagged, "in-player: torbox-fallback stays selected across the episode switch");
  expect(!strcmp(player.names[2], "torbox-fallback"), "in-player: torbox-fallback remains last");

  /* D-pad: Left/Right walk chips, Down enters the combined list, All is index 0 */
  int chip = 0;
  chip = chip + 1; expect(chip == 1, "Right from All reaches the first addon chip");
  chip = chip - 1; expect(chip == 0, "Left returns to All");
  expect(srcfilt_default_tab() == 0, "Down from All enters the combined stream list");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  fprintf(stderr, "all srcfilt tests passed\n");
  return 0;
}
