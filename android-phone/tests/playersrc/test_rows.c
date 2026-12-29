/* Phone Sources list: the stream playing, and the best fit, stay under their addon.
   torbox-fallback often returns that one stream; hiding it made the chip show 0. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "screens/srcrows.h"
#include "core/addons.h"
#include "core/json.h"

static int n;
static void ok(int cond, const char *msg) { if (!cond) { fprintf(stderr, "FAIL %s\n", msg); assert(0); } n++; }

int sb_addon_on(const cJSON *a) { (void)a; return 1; }
cJSON *sb_addons(void) { return NULL; }

static cJSON *torbox_addon(void) {
  cJSON *ad = cJSON_Parse(
    "{\"transportUrl\":\"https://movietime-sync.vercel.app/api/addons/torbox-fallback/tok/manifest.json\","
    "\"manifest\":{\"id\":\"app.movietime.torbox-fallback\",\"name\":\"torbox-fallback\","
    "\"types\":[\"movie\",\"series\"],\"idPrefixes\":[\"tt\",\"tmdb:\"],"
    "\"resources\":[\"stream\"]}}");
  assert(ad); return ad;
}

/* streams the phone lists under one addon on the All tab */
static int listed(int phone, int playing, int best) {
  int n = 0;
  /* one stream, and it is both the one playing and the best fit: the case that showed 0 */
  if (!src_group_skips(phone, 1, playing, best)) n++;
  return n;
}

int main(void) {
  ok(src_all_pins(0) == 1, "TV All tab still pins the playing stream and the best fit");
  ok(src_all_pins(1) == 0, "phone All tab does not pin those streams above the chips");
  ok(src_group_skips(0, 1, 1, 0) == 1, "TV leaves the playing stream out of its addon group");
  ok(src_group_skips(0, 1, 0, 1) == 1, "TV leaves the best fit out of its addon group");
  ok(src_group_skips(1, 1, 1, 1) == 0, "phone keeps the playing best stream in its addon group");
  ok(listed(1, 1, 1) == 1, "phone Sources shows torbox-fallback's stream for the episode now playing");
  ok(listed(0, 1, 1) == 0, "TV group omits that stream because the pinned row already shows it");
  ok(src_all_shows_empty(1) == 1, "phone keeps an addon that answered with 0 streams");
  ok(src_all_shows_empty(0) == 0, "TV All tab still hides an addon that answered empty");

  /* episode switch: the next episode's only stream is the best fit, not yet playing */
  ok(listed(1, 0, 1) == 1, "phone Sources shows torbox-fallback's stream after switching episode");
  ok(src_group_skips(1, 1, 0, 1) == 0, "phone does not drop the new episode's best stream");

  cJSON *tb = torbox_addon();
  ok(addon_serves(tb, "stream", "series", "tt4499106:2:3"), "torbox-fallback serves a tt episode id");
  ok(addon_serves(tb, "stream", "series", "tmdb:66683:2:3"), "torbox-fallback serves a tmdb: episode id");
  ok(addon_serves(tb, "stream", "movie", "tt4499106"), "torbox-fallback serves a tt movie id");
  ok(addon_serves(tb, "stream", "movie", "tmdb:550"), "torbox-fallback serves a tmdb: movie id");
  ok(!addon_serves(tb, "stream", "series", "kitsu:123:1"), "torbox-fallback skips an id outside tt and tmdb:");
  ok(!addon_serves(tb, "stream", "series", "tmdb%3A66683%3A2%3A3"), "prefix check uses the raw id, not the encoded one");

  char base[SB_ADDON_BASE], url[SB_ADDON_REQ];
  addon_base(tb, base, sizeof base);
  addon_url(url, sizeof url, base, "stream", "series", "tt4499106:2:3", NULL);
  ok(!strcmp(url, "https://movietime-sync.vercel.app/api/addons/torbox-fallback/tok/stream/series/tt4499106%3A2%3A3.json"),
     "player stream URL encodes the episode colon and keeps the raw tt prefix check");
  addon_url(url, sizeof url, base, "stream", "series", "tmdb:66683:2:3", NULL);
  ok(!strcmp(url, "https://movietime-sync.vercel.app/api/addons/torbox-fallback/tok/stream/series/tmdb%3A66683%3A2%3A3.json"),
     "player stream URL encodes a tmdb: episode id");
  cJSON_Delete(tb);

  fprintf(stderr, "playersrc rows: %d checks passed\n", n);
  return 0;
}
