/* Combined All / Toate Sources view on Details and the in-player Sources drawer.
   All is the first chip and the default. The list is every addon's streams in addon order,
   including torbox-fallback after the primary addons, and the playing stream stays visible.
   An episode switch keeps All, or the addon that was chosen. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "phone/srcfilter.h"
#include "screens/srcrows.h"

static int n;
static void ok(int cond, const char *msg) { if (!cond) { fprintf(stderr, "FAIL %s\n", msg); assert(0); } n++; }

typedef struct { const char *addon; const char *url; int playing; int best; } Row;

static const char *row_addon(int i, void *ud) { return ((const Row *)ud)[i].addon; }

/* Details sheet: streams arrive as addons answer, then All reorders them by addon. */
static int details_list(int filter, const Row *rows, int nr, const char *const *addons, int na, int *out) {
  if (filter == SRC_FILTER_ALL) return src_filter_order(nr, row_addon, (void *)rows, addons, na, out, 32);
  int n = 0;
  for (int i = 0; i < nr; i++) if (!strcmp(rows[i].addon, addons[filter])) out[n++] = i;
  return n;
}

/* Player drawer rows are already grouped by addon. All shows every stream card. */
static int player_list(int filter, const Row *rows, int nr, const char *const *addons, int na, int *out) {
  int n = 0, group = -1;
  for (int i = 0; i < nr; i++) {
    if (i == 0 || strcmp(rows[i].addon, rows[i - 1].addon)) group++;
    (void)addons; (void)na;
    if (!src_filter_shows(filter, group)) continue;
    if (!src_group_skips(1, 1, rows[i].playing, rows[i].best)) out[n++] = i;
  }
  return n;
}

static int chip_count(int filter, const Row *rows, int nr, const char *addon) {
  int c = 0;
  for (int i = 0; i < nr; i++) if (filter == SRC_FILTER_ALL || !strcmp(rows[i].addon, addon)) c++;
  return c;
}

int main(void) {
  const char *addons[] = { "AIOStreams", "torbox-fallback" };
  /* torbox answered first; AIOStreams answered after */
  Row ep3[] = {
    { "torbox-fallback", "https://cdn.test/e3-tb.mkv", 1, 1 },
    { "AIOStreams", "https://cdn.test/e3-aio-a.mkv", 0, 0 },
    { "AIOStreams", "https://cdn.test/e3-aio-b.mkv", 0, 0 },
  };
  int order[8];

  ok(src_filter_default() == SRC_FILTER_ALL, "Sources opens on All");
  ok(src_filter_badge(src_filter_default()), "the default All view shows addon badges");
  ok(!src_filter_badge(0) && !src_filter_badge(1), "a single addon chip hides the addon badge");

  /* Details */
  int nd = details_list(src_filter_default(), ep3, 3, addons, 2, order);
  ok(nd == 3, "Details All lists every addon's streams");
  ok(!strcmp(ep3[order[0]].addon, "AIOStreams") && !strcmp(ep3[order[1]].addon, "AIOStreams") && !strcmp(ep3[order[2]].addon, "torbox-fallback"),
     "Details All lists primary addons first and torbox-fallback after them");
  ok(ep3[order[2]].playing && ep3[order[2]].best, "Details All keeps the playing torbox-fallback stream");
  ok(chip_count(SRC_FILTER_ALL, ep3, 3, NULL) == 3, "Details All chip count is the combined total");
  ok(details_list(0, ep3, 3, addons, 2, order) == 2 && !strcmp(ep3[order[0]].addon, "AIOStreams"),
     "Details AIOStreams chip still filters to that addon");
  ok(details_list(1, ep3, 3, addons, 2, order) == 1 && !strcmp(ep3[order[0]].url, "https://cdn.test/e3-tb.mkv"),
     "Details torbox-fallback chip still shows that addon's stream");

  /* in-player Sources drawer: rows already in addon order */
  Row drawer[] = {
    { "AIOStreams", "https://cdn.test/e3-aio-a.mkv", 0, 0 },
    { "AIOStreams", "https://cdn.test/e3-aio-b.mkv", 0, 0 },
    { "torbox-fallback", "https://cdn.test/e3-tb.mkv", 1, 1 },
  };
  int np = player_list(src_filter_default(), drawer, 3, addons, 2, order);
  ok(np == 3, "player Sources All lists every addon's streams");
  ok(!strcmp(drawer[order[0]].addon, "AIOStreams") && !strcmp(drawer[order[2]].addon, "torbox-fallback"),
     "player Sources All keeps addon order, torbox-fallback last");
  ok(drawer[order[2]].playing, "player Sources All keeps the stream now playing");
  ok(player_list(1, drawer, 3, addons, 2, order) == 1 && drawer[order[0]].playing,
     "player torbox-fallback chip still shows the playing stream");
  ok(src_all_pins(1) == 0 && src_group_skips(1, 1, 1, 1) == 0,
     "phone All view still does not hide the playing or best-fit stream");

  /* episode switch: previous streams are gone, the new episode is queried, the filter stays */
  int filter = src_filter_default();
  const char *keep = "";
  ok(filter == SRC_FILTER_ALL, "player Sources opens on All");
  filter = 1; keep = "torbox-fallback"; /* user tapped torbox-fallback */
  Row ep4[] = {
    { "AIOStreams", "https://cdn.test/e4-aio.mkv", 0, 0 },
    { "torbox-fallback", "https://cdn.test/e4-tb.mkv", 0, 1 },
  };
  filter = src_filter_keep(0, keep, addons, 2);
  ok(filter == 1, "switching episode keeps the chosen torbox-fallback filter");
  ok(player_list(filter, ep4, 2, addons, 2, order) == 1 && !strcmp(ep4[order[0]].url, "https://cdn.test/e4-tb.mkv"),
     "after the episode switch, torbox-fallback shows the new episode's stream");
  ok(strcmp(ep4[order[0]].url, "https://cdn.test/e3-tb.mkv") != 0, "the previous episode's stream is not kept");

  filter = src_filter_default(); keep = "";
  filter = src_filter_keep(!keep[0], keep, addons, 2);
  ok(filter == SRC_FILTER_ALL, "switching episode keeps All when All was selected");
  np = player_list(filter, ep4, 2, addons, 2, order);
  ok(np == 2 && !strcmp(ep4[order[0]].url, "https://cdn.test/e4-aio.mkv") && !strcmp(ep4[order[1]].url, "https://cdn.test/e4-tb.mkv"),
     "All after the episode switch lists the new episode from every addon");
  ok(chip_count(SRC_FILTER_ALL, ep4, 2, NULL) == 2, "All chip count updates to the new episode's combined total");
  ok(ep4[order[1]].best, "All after the episode switch keeps the new best-fit stream");

  /* Details uses the same keep rule when its sheet is opened again for another episode */
  ok(src_filter_keep(1, "", addons, 2) == SRC_FILTER_ALL, "Details reopening keeps All as the default");
  ok(details_list(SRC_FILTER_ALL, ep4, 2, addons, 2, order) == 2, "Details All lists the new episode from every addon");

  fprintf(stderr, "playersrc all: %d checks passed\n", n);
  return 0;
}
