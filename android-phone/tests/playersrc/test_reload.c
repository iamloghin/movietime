/* In-player Sources and episode switching: the stream loader asks every serving addon,
   including torbox-fallback with idPrefixes tt and tmdb:, for the episode video id. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include "core/stremio.h"
#include "core/json.h"
#include "core/addons.h"

typedef uint32_t Uint32;
static Uint32 ticks = 1;
static Uint32 SDL_GetTicks(void) { return ticks; }

typedef void (*NetCb)(int, const unsigned char *, size_t, void *);
typedef struct { NetCb cb; void *ud; char url[SB_ADDON_REQ]; int file; } Pending;
static Pending pend[32]; static int np;
static cJSON *addons;

static unsigned net_get_timeout(const char *url, int timeoutMs, NetCb cb, void *ud) {
  (void)timeoutMs; assert(np < 32); pend[np].cb = cb; pend[np].ud = ud; pend[np].file = 0;
  snprintf(pend[np].url, sizeof pend[np].url, "%s", url); np++; return (unsigned)np;
}
static unsigned net_file(const char *path, NetCb cb, void *ud) {
  (void)path; assert(np < 32); pend[np].cb = cb; pend[np].ud = ud; pend[np].file = 1; pend[np].url[0] = 0; np++; return (unsigned)np;
}
static cJSON *net_json(const unsigned char *b) { return b ? cJSON_Parse((const char *)b) : NULL; }
static void net_json_free(cJSON *j) { cJSON_Delete(j); }

static unsigned addon_gen(void) { return 3; }
cJSON *sb_addons(void) { return addons; }
int sb_addon_on(const cJSON *a) { (void)a; return 1; }
static const char *T(const char *s) { return s; }
static int forcedsubs_entry(const cJSON *e, const char *label) { (void)e; (void)label; return 0; }
static void copy_str(char *dst, size_t cap, const char *s) { if (!cap) return; if (!s) { dst[0] = 0; return; } snprintf(dst, cap, "%s", s); }
static void urlenc(const char *s, char *out, size_t cap) {
  size_t o = 0; static const char *hex = "0123456789ABCDEF";
  for (; *s && o + 4 < cap; s++) { unsigned char c = (unsigned char)*s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') out[o++] = (char)c;
    else { out[o++] = '%'; out[o++] = hex[c >> 4]; out[o++] = hex[c & 15]; } }
  out[o] = 0;
}
typedef struct { char key[SB_ID + 32]; cJSON *meta; unsigned use, gen; } MetaEnt;
static MetaEnt metaMem[40];
static cJSON *store_node(const char *k) { (void)k; return NULL; }
const char *sb_user_id(void) { return "u"; }
static void store_set_node(const char *k, cJSON *v) { (void)k; cJSON_Delete(v); }

#include "streams-section.inc"

static int checks;
static void ok(int cond, const char *msg) { if (!cond) { fprintf(stderr, "FAIL %s\n", msg); assert(0); } checks++; }

static char lastName[96], lastUrl[SB_URL_MAX]; static int parts, dones, lastN;
static void on_part(StreamGroup *g, int gi, void *ud) {
  (void)gi; (void)ud; parts++; lastN = g->n;
  snprintf(lastName, sizeof lastName, "%s", g->name);
  if (g->n) snprintf(lastUrl, sizeof lastUrl, "%s", g->items[0].url);
  free(g->items);
}
static void on_done(int total, void *ud) { (void)total; (void)ud; dones++; }

static void pump_files(void) {
  for (int i = 0; i < np; i++) if (pend[i].file && pend[i].cb) { NetCb cb = pend[i].cb; void *ud = pend[i].ud; pend[i].cb = NULL; cb(200, NULL, 0, ud); }
}
static int waiting_url(const char *needle) {
  int n = 0; for (int i = 0; i < np; i++) if (!pend[i].file && pend[i].cb && strstr(pend[i].url, needle)) n++; return n;
}
static const char *waiting_one(const char *needle) {
  for (int i = 0; i < np; i++) if (!pend[i].file && pend[i].cb && strstr(pend[i].url, needle)) return pend[i].url;
  return NULL;
}
static void reply_url(const char *needle, int st, const char *body) {
  for (int i = 0; i < np; i++) if (!pend[i].file && pend[i].cb && strstr(pend[i].url, needle)) {
    NetCb cb = pend[i].cb; void *ud = pend[i].ud; pend[i].cb = NULL;
    cb(st, (const unsigned char *)body, body ? strlen(body) : 0, ud); return;
  }
  fprintf(stderr, "no waiting request containing %s\n", needle); abort();
}
static void reset_net(void) { np = 0; parts = dones = lastN = 0; lastName[0] = lastUrl[0] = 0; memset(pend, 0, sizeof pend); }

static void install(const char *json) { cJSON_Delete(addons); addons = cJSON_Parse(json); assert(addons); }

#define ADDONS \
  "[{\"transportUrl\":\"https://other.test/manifest.json\",\"manifest\":{\"id\":\"other\",\"name\":\"Other\",\"types\":[\"series\"],\"idPrefixes\":[\"tt\"],\"resources\":[\"stream\"]}}," \
  "{\"transportUrl\":\"https://movietime-sync.vercel.app/api/addons/torbox-fallback/tok/manifest.json\",\"manifest\":{\"id\":\"app.movietime.torbox-fallback\",\"name\":\"torbox-fallback\",\"types\":[\"movie\",\"series\"],\"idPrefixes\":[\"tt\",\"tmdb:\"],\"resources\":[\"stream\"]}}," \
  "{\"transportUrl\":\"https://kitsu.test/manifest.json\",\"manifest\":{\"id\":\"kitsu\",\"name\":\"Kitsu\",\"types\":[\"series\"],\"idPrefixes\":[\"kitsu:\"],\"resources\":[\"stream\"]}}]"

static int torbox_index(const char *type, const char *vid) {
  char names[8][96]; int n = sb_stream_addons(type, vid, names, 8);
  for (int i = 0; i < n; i++) if (!strcmp(names[i], "torbox-fallback")) return i;
  return -1;
}

int main(void) {
  install(ADDONS);

  ok(torbox_index("series", "tt4499106:2:3") == 1, "player addon list includes torbox-fallback for a tt episode");
  ok(torbox_index("series", "tmdb:66683:2:3") == 0, "player addon list includes torbox-fallback for a tmdb: episode");
  { char names[8][96]; int n = sb_stream_addons("series", "tt4499106:2:3", names, 8);
    ok(n == 2 && !strcmp(names[0], "Other") && !strcmp(names[1], "torbox-fallback"), "kitsu-only addon is not asked for a tt episode"); }

  /* Details path and player path ask the same episode id */
  reset_net();
  sb_streams_ex("series", "tt4499106:2:3", on_part, on_done, NULL, NULL);
  ok(waiting_url("/stream/series/tt4499106%3A2%3A3.json") == 2, "Details asks every serving addon for the episode id");
  ok(waiting_url("torbox-fallback") && strstr(waiting_one("torbox-fallback"), "tt4499106%3A2%3A3"), "Details asks torbox-fallback with the episode id");

  reset_net();
  int ix = torbox_index("series", "tt4499106:2:3");
  sb_streams_one("series", "tt4499106:2:3", ix, on_part, on_done, NULL);
  ok(np == 1 && strstr(pend[0].url, "torbox-fallback") && strstr(pend[0].url, "tt4499106%3A2%3A3"),
     "player Sources asks torbox-fallback alone for the episode now playing");
  reply_url("torbox-fallback", 200, "{\"streams\":[{\"name\":\"TB\",\"title\":\"Episode 3\",\"url\":\"https://cdn.test/e3.mkv\"}]}");
  ok(parts == 1 && dones == 1 && lastN == 1 && !strcmp(lastName, "torbox-fallback") && !strcmp(lastUrl, "https://cdn.test/e3.mkv"),
     "player Sources receives torbox-fallback's stream for the episode now playing");

  /* switching episode asks the new video id and returns that episode's stream */
  reset_net();
  ix = torbox_index("series", "tt4499106:2:4");
  sb_streams_one("series", "tt4499106:2:4", ix, on_part, on_done, NULL);
  ok(waiting_url("tt4499106%3A2%3A4") == 1 && !waiting_url("tt4499106%3A2%3A3"),
     "switching episode asks torbox-fallback for the new video id");
  reply_url("tt4499106%3A2%3A4", 200, "{\"streams\":[{\"name\":\"TB\",\"title\":\"Episode 4\",\"url\":\"https://cdn.test/e4.mkv\"}]}");
  ok(parts == 1 && !strcmp(lastUrl, "https://cdn.test/e4.mkv"), "switched episode gets torbox-fallback's updated stream");

  /* tmdb: episode id, multi-prefix addon */
  reset_net();
  ix = torbox_index("series", "tmdb:66683:2:3");
  ok(ix == 0, "tmdb: episode is served by torbox-fallback only");
  sb_streams_one("series", "tmdb:66683:2:3", ix, on_part, on_done, NULL);
  ok(waiting_url("tmdb%3A66683%3A2%3A3") == 1, "player Sources asks torbox-fallback with the tmdb: episode id");
  reply_url("tmdb%3A66683", 200, "{\"streams\":[{\"name\":\"TB\",\"url\":\"https://cdn.test/tmdb.mkv\"}]}");
  ok(parts == 1 && !strcmp(lastUrl, "https://cdn.test/tmdb.mkv"), "tmdb: episode receives torbox-fallback's stream");

  /* an empty answer is not kept: the next open asks again */
  reset_net();
  sb_streams_one("series", "tt4499106:3:1", torbox_index("series", "tt4499106:3:1"), on_part, on_done, NULL);
  reply_url("tt4499106%3A3%3A1", 200, "{\"streams\":[]}");
  ok(parts == 0 && dones == 1, "an empty torbox answer reports no streams");
  reset_net();
  sb_streams_one("series", "tt4499106:3:1", torbox_index("series", "tt4499106:3:1"), on_part, on_done, NULL);
  ok(waiting_url("tt4499106%3A3%3A1") == 1, "an empty answer is not cached, so Sources asks torbox-fallback again");
  reply_url("tt4499106%3A3%3A1", 200, "{\"streams\":[{\"url\":\"https://cdn.test/later.mkv\"}]}");
  ok(parts == 1 && !strcmp(lastUrl, "https://cdn.test/later.mkv"), "the later answer is shown");

  /* a found stream is reused for the same episode URL */
  reset_net();
  sb_streams_one("series", "tt4499106:2:3", torbox_index("series", "tt4499106:2:3"), on_part, on_done, NULL);
  pump_files();
  ok(parts == 1 && !strcmp(lastUrl, "https://cdn.test/e3.mkv") && waiting_url("torbox-fallback") == 0,
     "reopening Sources for the same episode reuses the cached torbox-fallback stream");

  /* a request URL longer than the old 900-byte cache key still hits on the second ask */
  { char cfg[1200]; memset(cfg, 'a', 1100); cfg[1100] = 0;
    char json[1800]; snprintf(json, sizeof json,
      "[{\"transportUrl\":\"https://long.test/%s/manifest.json\",\"manifest\":{\"id\":\"long\",\"name\":\"Long\",\"types\":[\"series\"],\"idPrefixes\":[\"tt\"],\"resources\":[\"stream\"]}}]", cfg);
    install(json); }
  reset_net();
  sb_streams_one("series", "tt1:1:1", 0, on_part, on_done, NULL);
  ok(np == 1 && strlen(pend[0].url) > 900, "a long addon request URL is kept whole");
  reply_url("long.test", 200, "{\"streams\":[{\"url\":\"https://cdn.test/long.mkv\"}]}");
  ok(parts == 1, "the long addon answer is kept");
  reset_net();
  sb_streams_one("series", "tt1:1:1", 0, on_part, on_done, NULL);
  pump_files();
  ok(parts == 1 && !strcmp(lastUrl, "https://cdn.test/long.mkv") && waiting_url("long.test") == 0,
     "the long request URL hits the stream cache");

  cJSON_Delete(addons);
  fprintf(stderr, "playersrc reload: %d checks passed\n", checks);
  return 0;
}
