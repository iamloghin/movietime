#include "core/mtratings.h"
#include "core/movietime.h"
#include "core/net.h"
#include "core/store.h"
#include "core/json.h"
#include "core/stremio.h"
#include "core/app.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define RATE_KEEP 400
#define RATE_TTL 86400
#define RATE_BATCH 50
#define FALL_N 48

static const char *const SRC_ALL[] = {
  "imdb", "tomatoes", "tomatoesAudience", "metacritic", "metacriticUser",
  "letterboxd", "tmdb", "trakt", "rogerebert", "myanimelist"
};
static const char *const SRC_DEF[] = { "imdb", "tomatoes", "metacritic", "letterboxd" };

typedef struct {
  char id[16];
  MtRating r[MT_RATE_MAX];
  int n;
  long at;
  int have;
} RateEnt;

static RateEnt kept[RATE_KEEP];
static int keptN;
static unsigned gen;
static char want[80][16];
static int nWant;
static char asked[RATE_BATCH][16];
static int nAsked;
static int busy;
static double scrollAt;
static int loaded;
static char fallShown[FALL_N][512], fallOrig[FALL_N][512];
static int fallN;

int mt_rating_source_ok(const char *id) {
  if (!id) return 0;
  for (int i = 0; i < 10; i++) if (!strcmp(SRC_ALL[i], id)) return 1;
  return !strcmp(id, "popcorn");
}

static const char *canon_src(const char *id) {
  if (id && !strcmp(id, "popcorn")) return "tomatoesAudience";
  return id;
}

void mt_rating_sources_set_local(const char *const *ids, int n) {
  char buf[240]; size_t o = 0; buf[0] = 0;
  for (int i = 0; i < n && ids && ids[i]; i++) {
    const char *s = canon_src(ids[i]);
    if (!mt_rating_source_ok(s)) continue;
    if (o && o + 1 < sizeof buf) buf[o++] = ',';
    size_t l = strlen(s);
    if (o + l >= sizeof buf) break;
    memcpy(buf + o, s, l); o += l; buf[o] = 0;
  }
  store_root_set("mtRatingSources", buf[0] ? buf : "imdb,tomatoes,metacritic,letterboxd");
  gen++;
}

int mt_rating_sources(char out[][20], int max) {
  const char *raw = store_root_get("mtRatingSources", "");
  int n = 0;
  if (raw && *raw) {
    char tmp[240]; snprintf(tmp, sizeof tmp, "%s", raw);
    char *sv = NULL;
    for (char *t = strtok_r(tmp, ",", &sv); t && n < max; t = strtok_r(NULL, ",", &sv)) {
      while (*t == ' ') t++;
      const char *s = canon_src(t);
      if (!mt_rating_source_ok(s) || !strcmp(s, "popcorn")) continue;
      int dup = 0; for (int i = 0; i < n; i++) if (!strcmp(out[i], s)) dup = 1;
      if (dup) continue;
      snprintf(out[n++], 20, "%s", s);
    }
  }
  if (!n) for (int i = 0; i < 4 && n < max; i++) snprintf(out[n++], 20, "%s", SRC_DEF[i]);
  return n;
}

void mt_rating_short(const char *source, char *out, size_t cap) {
  const char *s = canon_src(source);
  const char *lb = !strcmp(s, "imdb") ? "IMDb" : !strcmp(s, "tomatoes") ? "RT" : !strcmp(s, "tomatoesAudience") ? "Aud"
    : !strcmp(s, "metacritic") ? "MC" : !strcmp(s, "metacriticUser") ? "MCU" : !strcmp(s, "letterboxd") ? "LB"
    : !strcmp(s, "tmdb") ? "TMDB" : !strcmp(s, "trakt") ? "Trakt" : !strcmp(s, "rogerebert") ? "RE" : !strcmp(s, "myanimelist") ? "MAL" : s;
  snprintf(out, cap, "%s", lb ? lb : "");
}

void mt_rating_label(const char *source, double value, int scale, char *out, size_t cap) {
  const char *s = canon_src(source);
  if (!scale) scale = !strcmp(s, "tomatoes") || !strcmp(s, "tomatoesAudience") || !strcmp(s, "metacritic") || !strcmp(s, "metacriticUser") || !strcmp(s, "trakt") ? 100
    : !strcmp(s, "letterboxd") ? 5 : !strcmp(s, "rogerebert") ? 4 : 10;
  if (scale == 100) snprintf(out, cap, "%d%%", (int)(value + 0.5));
  else if (scale == 5 || scale == 4) snprintf(out, cap, "%.1f", value);
  else snprintf(out, cap, "%.1f", value);
}

int mt_poster_rated_url(const char *url) {
  return url && (strstr(url, "ratingposterdb.com") || strstr(url, "top-posters.com"));
}

void mt_poster_remember(const char *shown, const char *original) {
  if (!shown || !*shown || !original || !*original) return;
  for (int i = 0; i < fallN; i++) if (!strcmp(fallShown[i], shown)) { snprintf(fallOrig[i], sizeof fallOrig[i], "%s", original); return; }
  int i = fallN < FALL_N ? fallN++ : (fallN++ % FALL_N);
  snprintf(fallShown[i], sizeof fallShown[i], "%s", shown);
  snprintf(fallOrig[i], sizeof fallOrig[i], "%s", original);
}

const char *mt_poster_fallback(const char *shown, char *buf, size_t cap) {
  if (!shown || !buf || cap < 2) return NULL;
  for (int i = 0; i < fallN && i < FALL_N; i++) if (!strcmp(fallShown[i], shown)) { snprintf(buf, cap, "%s", fallOrig[i]); return buf; }
  return NULL;
}

static RateEnt *find_ent(const char *id) {
  for (int i = 0; i < keptN; i++) if (!strcmp(kept[i].id, id)) return &kept[i];
  return NULL;
}

static RateEnt *slot_ent(const char *id) {
  RateEnt *e = find_ent(id);
  if (e) return e;
  if (keptN < RATE_KEEP) e = &kept[keptN++];
  else { e = &kept[0]; long oldest = kept[0].at; for (int i = 1; i < keptN; i++) if (kept[i].at < oldest) { oldest = kept[i].at; e = &kept[i]; } }
  memset(e, 0, sizeof *e);
  snprintf(e->id, sizeof e->id, "%s", id);
  return e;
}

static void disk_load(void) {
  if (loaded) return;
  loaded = 1;
  size_t n = 0;
  unsigned char *b = cache_read("mtratings", RATE_TTL, &n);
  if (!b) return;
  cJSON *j = cJSON_Parse((char *)b);
  free(b);
  if (!j) return;
  long now = (long)time(NULL);
  const cJSON *it = NULL;
  cJSON_ArrayForEach(it, j) {
    if (!it->string || strncmp(it->string, "tt", 2)) continue;
    long at = (long)js_num(it, "at", 0);
    if (at && now - at > RATE_TTL) continue;
    RateEnt *e = slot_ent(it->string);
    e->at = at; e->have = 1; e->n = 0;
    const cJSON *r;
    cJSON_ArrayForEach(r, js_arr(it, "ratings")) {
      if (e->n >= MT_RATE_MAX) break;
      const char *src = canon_src(js_str(r, "source", ""));
      if (!mt_rating_source_ok(src)) continue;
      MtRating *o = &e->r[e->n++];
      snprintf(o->source, sizeof o->source, "%s", src);
      o->value = js_numstr(r, "value", 0);
      o->scale = (int)js_num(r, "scale", 0);
      o->votes = (int)js_num(r, "votes", 0);
    }
  }
  cJSON_Delete(j);
}

static void disk_save(void) {
  cJSON *j = cJSON_CreateObject();
  if (!j) return;
  for (int i = 0; i < keptN; i++) {
    if (!kept[i].have) continue;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "at", (double)kept[i].at);
    cJSON *arr = cJSON_CreateArray();
    for (int k = 0; k < kept[i].n; k++) {
      cJSON *r = cJSON_CreateObject();
      cJSON_AddStringToObject(r, "source", kept[i].r[k].source);
      cJSON_AddNumberToObject(r, "value", kept[i].r[k].value);
      cJSON_AddNumberToObject(r, "scale", kept[i].r[k].scale);
      if (kept[i].r[k].votes) cJSON_AddNumberToObject(r, "votes", kept[i].r[k].votes);
      cJSON_AddItemToArray(arr, r);
    }
    cJSON_AddItemToObject(o, "ratings", arr);
    cJSON_AddItemToObject(j, kept[i].id, o);
  }
  char *s = cJSON_PrintUnformatted(j);
  cJSON_Delete(j);
  if (s) { cache_write("mtratings", (unsigned char *)s, strlen(s)); free(s); }
}

int mt_ratings_parse(const cJSON *root, char ids[][16], MtRating rows[][MT_RATE_MAX], int counts[], int max) {
  const cJSON *items = root ? js_arr(root, "items") : NULL;
  if (!items && root && cJSON_IsArray(root)) items = root;
  int n = 0;
  const cJSON *it;
  cJSON_ArrayForEach(it, items) {
    if (n >= max) break;
    const char *id = js_str(it, "id", "");
    if (strncmp(id, "tt", 2)) continue;
    snprintf(ids[n], 16, "%s", id);
    counts[n] = 0;
    const cJSON *r;
    cJSON_ArrayForEach(r, js_arr(it, "ratings")) {
      if (counts[n] >= MT_RATE_MAX) break;
      const char *src = canon_src(js_str(r, "source", ""));
      if (!src || !mt_rating_source_ok(src)) continue;
      double v = js_numstr(r, "value", -1);
      if (v < 0) continue;
      MtRating *o = &rows[n][counts[n]++];
      snprintf(o->source, sizeof o->source, "%s", src);
      o->value = v;
      o->scale = (int)js_num(r, "scale", 0);
      o->votes = (int)js_num(r, "votes", 0);
    }
    n++;
  }
  return n;
}

static void on_rates(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; (void)ud;
  busy = 0;
  if (st != 200 || !body) { fprintf(stderr, "[ratings] no answer (%d)\n", st); nAsked = 0; return; }
  cJSON *j = net_json(body);
  char ids[RATE_BATCH][16];
  MtRating rows[RATE_BATCH][MT_RATE_MAX];
  int counts[RATE_BATCH];
  int n = mt_ratings_parse(j, ids, rows, counts, RATE_BATCH);
  long now = (long)time(NULL);
  for (int i = 0; i < n; i++) {
    RateEnt *e = slot_ent(ids[i]);
    e->n = counts[i]; e->have = 1; e->at = now;
    memcpy(e->r, rows[i], sizeof e->r);
  }
  if (j) net_json_free(j);
  for (int i = 0; i < nAsked; i++) {
    RateEnt *e = find_ent(asked[i]);
    if (e && e->have) continue;
    e = slot_ent(asked[i]);
    e->have = 1; e->n = 0; e->at = now;
  }
  nAsked = 0;
  disk_save(); gen++;
}

static int queued(const char *id) {
  for (int i = 0; i < nWant; i++) if (!strcmp(want[i], id)) return 1;
  return 0;
}

void mt_ratings_note(const char *id) {
  if (!id || strncmp(id, "tt", 2) || !sb_is_imdb(id)) return;
  disk_load();
  RateEnt *e = find_ent(id);
  long now = (long)time(NULL);
  if (e && e->have && now - e->at < RATE_TTL) return;
  if (queued(id) || nWant >= 80) return;
  snprintf(want[nWant++], 16, "%s", id);
}

void mt_ratings_scroll(void) { scrollAt = app_now(); }

void mt_ratings_tick(void) {
  disk_load();
  if (busy || !nWant || !mt_connected()) return;
  if (app_now() - scrollAt < 0.28) return;
  char ids[900]; size_t o = 0; int n = 0;
  ids[0] = 0; nAsked = 0;
  while (nWant && n < RATE_BATCH) {
    const char *id = want[0];
    RateEnt *e = find_ent(id);
    long now = (long)time(NULL);
    int fresh = e && e->have && now - e->at < RATE_TTL;
    memmove(want[0], want[1], sizeof want[0] * (size_t)(nWant - 1));
    nWant--;
    if (fresh) continue;
    if (o) ids[o++] = ',';
    size_t l = strlen(id);
    if (o + l >= sizeof ids) break;
    memcpy(ids + o, id, l); o += l; ids[o] = 0;
    snprintf(asked[nAsked++], 16, "%s", id); n++;
  }
  if (!n) return;
  char url[1100], hdr[80];
  snprintf(url, sizeof url, MT_BASE "/api/v1/ratings?ids=%s", ids);
  mt_profile_hdr(hdr, sizeof hdr);
  busy = 1;
  if (hdr[0]) net_get_hdr(url, hdr, on_rates, NULL);
  else net_get(url, on_rates, NULL);
}

int mt_ratings_get(const char *id, MtRating *out, int max) {
  disk_load();
  RateEnt *e = id ? find_ent(id) : NULL;
  if (!e || !e->have) return 0;
  int n = 0;
  for (int i = 0; i < e->n && n < max; i++) out[n++] = e->r[i];
  return n;
}

unsigned mt_ratings_gen(void) { return gen; }

static const MtRating *find_src(const MtRating *r, int n, const char *src) {
  for (int i = 0; i < n; i++) if (!strcmp(r[i].source, src)) return &r[i];
  return NULL;
}

void mt_ratings_draw_bar(const char *id, float x, float y, float w, float h) {
  if (!id || w < 80 || h < 80) return;
  MtRating got[MT_RATE_MAX];
  int n = mt_ratings_get(id, got, MT_RATE_MAX);
  if (!n) return;
  char order[MT_RATE_MAX][20];
  int no = mt_rating_sources(order, MT_RATE_MAX);
  float bh = h < 280 ? 36 : 44;
  float by = y + h - bh;
  gfx_rrect_v(x, by - 18, w, bh + 18, 0, BLACK_A(0), BLACK_A(210));
  float cx = x + 8, cy = by + (bh - text_line_height(h < 280 ? 16 : 20)) / 2;
  int px = h < 280 ? 16 : 20;
  int drawn = 0;
  for (int i = 0; i < no && drawn < 4; i++) {
    const MtRating *r = find_src(got, n, order[i]);
    if (!r) continue;
    char sh[12], val[16], cell[32];
    mt_rating_short(r->source, sh, sizeof sh);
    mt_rating_label(r->source, r->value, r->scale, val, sizeof val);
    snprintf(cell, sizeof cell, "%s %s", sh, val);
    float tw = text_width(cell, px, 700, 0);
    if (cx + tw > x + w - 8) break;
    text_draw(cell, cx, cy, px, 700, WHITE_A(245), 0, 0, ALIGN_LEFT);
    cx += tw + 12;
    drawn++;
  }
}

float mt_ratings_draw_tiles(const char *id, float x, float y, float maxW, int rtl) {
  MtRating got[MT_RATE_MAX];
  int n = mt_ratings_get(id, got, MT_RATE_MAX);
  if (!n) return 0;
  char order[MT_RATE_MAX][20];
  int no = mt_rating_sources(order, MT_RATE_MAX);
  float cx = x, h = 64;
  int drawn = 0;
  for (int i = 0; i < no; i++) {
    const MtRating *r = find_src(got, n, order[i]);
    if (!r) continue;
    char sh[12], val[16];
    mt_rating_short(r->source, sh, sizeof sh);
    mt_rating_label(r->source, r->value, r->scale, val, sizeof val);
    float tw = 108;
    if (!rtl && cx + tw > x + maxW) break;
    if (rtl && x - cx + tw > maxW) break;
    float bx = rtl ? cx - tw : cx;
    gfx_rrect(bx, y, tw, h, 14, WHITE_A(18));
    text_draw(val, bx + tw / 2, y + 8, 26, 800, WHITE_A(255), 0, tw - 8, ALIGN_CENTER);
    text_draw(sh, bx + tw / 2, y + 36, 16, 600, WHITE_A(180), 0, tw - 8, ALIGN_CENTER);
    cx += (rtl ? -1 : 1) * (tw + 10);
    drawn++;
  }
  return drawn ? h : 0;
}
