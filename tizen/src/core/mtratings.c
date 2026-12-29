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

static float rt_mark(const char *src, float x, float cy, float h) {
  float y = cy - h / 2;
  if (!strcmp(src, "imdb")) { float w = h * 1.55f; gfx_rrect(x, y, w, h, 3, RGB(0xf5, 0xc5, 0x18)); text_draw("IMDb", x + w / 2, cy - text_line_height((int)(h * 0.72f)) / 2.0f, (int)(h * 0.62f), 900, RGB(0, 0, 0), -0.4f, 0, ALIGN_CENTER); return w; }
  if (!strcmp(src, "tomatoes") || !strcmp(src, "tomatoesAudience")) { gfx_circle(x + h / 2, cy + 0.5f, h * 0.46f, !strcmp(src, "tomatoes") ? RGB(0xfa, 0x32, 0x0a) : RGB(0xf5, 0xc5, 0x18)); return h; }
  if (!strcmp(src, "metacritic") || !strcmp(src, "metacriticUser")) { gfx_rrect(x, y, h, h, 3, !strcmp(src, "metacritic") ? RGB(0x66, 0xcc, 0x33) : RGB(0x2a, 0x2a, 0x2a)); text_draw("M", x + h / 2, cy - text_line_height((int)(h * 0.7f)) / 2.0f, (int)(h * 0.7f), 900, !strcmp(src, "metacritic") ? RGB(0, 0, 0) : RGB(0xff, 0xcc, 0x34), 0, 0, ALIGN_CENTER); return h; }
  if (!strcmp(src, "letterboxd")) { gfx_circle(x + h * 0.28f, cy, h * 0.22f, RGB(0xff, 0x80, 0x00)); gfx_circle(x + h * 0.55f, cy, h * 0.22f, RGB(0x00, 0xe0, 0x54)); gfx_circle(x + h * 0.82f, cy, h * 0.22f, RGB(0x40, 0xbc, 0xf4)); return h; }
  if (!strcmp(src, "tmdb")) { float w = h * 1.7f; gfx_rrect(x, y, w, h, h / 2, RGB(0x01, 0xb4, 0xe4)); text_draw("TM", x + w / 2, cy - text_line_height((int)(h * 0.62f)) / 2.0f, (int)(h * 0.58f), 900, RGB(0x0d, 0x25, 0x3f), 0, 0, ALIGN_CENTER); return w; }
  if (!strcmp(src, "trakt")) { gfx_circle(x + h / 2, cy, h * 0.46f, RGB(0xed, 0x1c, 0x24)); return h; }
  if (!strcmp(src, "rogerebert")) { gfx_circle(x + h / 2, cy, h * 0.46f, RGB(0xc4, 0xa3, 0x5a)); text_draw("E", x + h / 2, cy - text_line_height((int)(h * 0.7f)) / 2.0f, (int)(h * 0.66f), 800, RGB(20, 16, 10), 0, 0, ALIGN_CENTER); return h; }
  if (!strcmp(src, "myanimelist")) { float w = h * 1.45f; gfx_rrect(x, y, w, h, 3, RGB(0x2e, 0x51, 0xa2)); text_draw("MAL", x + w / 2, cy - text_line_height((int)(h * 0.62f)) / 2.0f, (int)(h * 0.52f), 800, WHITE_A(255), 0, 0, ALIGN_CENTER); return w; }
  gfx_circle(x + h / 2, cy, h * 0.4f, ACC2); return h;
}

static void score_strip(float x,float y,float w,float h,int n,const char **src,char val[][16]) {
  if (!n) return;
  if (w < 170 && n > 2) n = 2;
  if (w < 230 && n > 3) n = 3;
  float slot = w/n, cy = y+h/2;
  gfx_rrect_v(x,y-10,w,h+10,0,BLACK_A(0),BLACK_A(210));
  gfx_rect(x,y,w,h,RGBA(10,12,16,200));
  gfx_rect(x,y,w,2,col_alpha(ACC,0.85f));
  for (int i=0;i<n;i++) {
    int fs = h < 32 ? 15 : 18;
    while (fs > 11 && text_width(val[i],fs,800,0)+fs*1.7f+8 > slot) fs--;
    float tw = text_width(val[i],fs,800,0);
    float mh = (slot-tw-8)/1.7f;
    if (mh > h-10) mh = h-10;
    if (mh < 6) continue;
    float left = x+slot*i+3;
    float used = rt_mark(src[i],left,cy,mh);
    text_draw(val[i],left+used+3,cy-text_line_height(fs)/2.0f,fs,800,WHITE_A(245),0,slot-used-6,ALIGN_LEFT);
  }
}
static uint32_t src_col(const char *s) { if (strstr(s, "IMDb")) return RGB(0xf5, 0xc5, 0x18); if (strstr(s, "audience") || strstr(s, "Audience")) return RGB(0xf5, 0xc5, 0x18); if (strstr(s, "Rotten") || strstr(s, "RT")) return RGB(0xfa, 0x32, 0x0a); if (strstr(s, "Meta")) return RGB(0x66, 0xcc, 0x33); if (strstr(s, "Letterboxd")) return RGB(0x00, 0xe0, 0x54); if (strstr(s, "Ebert") || strstr(s, "Roger")) return RGB(0xc4, 0xa3, 0x5a); if (strstr(s, "Anime") || !strcmp(s, "MAL")) return RGB(0x2e, 0x51, 0xa2); if (strstr(s, "Trakt")) return RGB(0xed, 0x1c, 0x24); if (strstr(s, "TMDB")) return RGB(0x01, 0xb4, 0xe4); return ACC2; }
/* a source's mark, drawn in its own colours (no pictures to fetch): the IMDb yellow plate, TMDB's teal-to-blue pill,
   Trakt's red disc with its ring, the tomato, Metacritic's dark disc. Returns its width at height h */
static float src_logo(const char *s, float x, float cy, float h) {
  float y = cy - h / 2; int ts = (int)(h * 0.58f);
  if (strstr(s, "IMDb")) { float w = h * 1.9f; gfx_rrect(x, y, w, h, h * 0.18f, RGB(0xf5, 0xc5, 0x18)); text_draw("IMDb", x + w / 2, cy - text_line_height(ts) / 2.0f, ts, 900, RGB(0, 0, 0), -0.6f, 0, ALIGN_CENTER); return w; }
  if (strstr(s, "TMDB") || strstr(s, "TMDb")) { float w = h * 2.2f; gfx_rrect_h(x, y, w, h, h / 2, RGB(0x90, 0xce, 0xa1), RGB(0x01, 0xb4, 0xe4)); text_draw("TMDB", x + w / 2, cy - text_line_height(ts) / 2.0f, ts, 900, RGB(0x0d, 0x25, 0x3f), 0, 0, ALIGN_CENTER); return w; }
  if (strstr(s, "Trakt")) { float r = h / 2; gfx_circle(x + r, cy, r, RGB(0xed, 0x1c, 0x24)); gfx_ring(x + r * 0.35f, cy - r * 0.65f, r * 1.3f, r * 1.3f, r * 0.65f, h * 0.07f, WHITE_A(255));
    text_draw("trakt", x + h + 8, cy - text_line_height(ts) / 2.0f, ts, 800, WHITE_A(240), -0.3f, 0, ALIGN_LEFT); return h + 8 + text_width("trakt", ts, 800, -0.3f); }
  if (strstr(s, "Rotten") || !strcmp(s, "RT")) { float r = h / 2; gfx_circle(x + r, cy + r * 0.08f, r * 0.92f, RGB(0xfa, 0x32, 0x0a)); gfx_rrect(x + r * 0.62f, y, r * 0.76f, r * 0.42f, r * 0.2f, RGB(0x2e, 0xb8, 0x4b));
    text_draw("Tomatometer", x + h + 8, cy - text_line_height(ts) / 2.0f, ts, 800, WHITE_A(240), 0, 0, ALIGN_LEFT); return h + 8 + text_width("Tomatometer", ts, 800, 0); }
  if (strstr(s, "Meta")) { float r = h / 2; gfx_circle(x + r, cy, r, RGB(0x14, 0x14, 0x14)); gfx_ring(x + 1, y + 1, h - 2, h - 2, r - 1, h * 0.08f, RGB(0xff, 0xcc, 0x34)); text_draw("m", x + r, cy - text_line_height(ts) / 2.0f, ts, 900, WHITE_A(255), 0, 0, ALIGN_CENTER);
    const char *ml = strstr(s, "user") || strstr(s, "User") ? "Metacritic users" : "Metacritic";
    text_draw(ml, x + h + 8, cy - text_line_height(ts) / 2.0f, ts, 800, WHITE_A(240), 0, 0, ALIGN_LEFT); return h + 8 + text_width(ml, ts, 800, 0); }
  if (strstr(s, "Letterboxd")) { float r = h / 2; gfx_circle(x + r * 0.55f, cy, r * 0.42f, RGB(0xff, 0x80, 0x00)); gfx_circle(x + r * 1.15f, cy, r * 0.42f, RGB(0x00, 0xe0, 0x54)); gfx_circle(x + r * 1.75f, cy, r * 0.42f, RGB(0x40, 0xbc, 0xf4));
    text_draw("Letterboxd", x + h * 2.2f, cy - text_line_height(ts) / 2.0f, ts, 800, WHITE_A(240), 0, 0, ALIGN_LEFT); return h * 2.2f + text_width("Letterboxd", ts, 800, 0); }
  if (strstr(s, "Ebert") || strstr(s, "Roger")) { float r = h / 2; gfx_circle(x + r, cy, r, RGB(0xc4, 0xa3, 0x5a)); text_draw("E", x + r, cy - text_line_height(ts) / 2.0f, ts, 800, RGB(20, 16, 10), 0, 0, ALIGN_CENTER);
    text_draw("Roger Ebert", x + h + 8, cy - text_line_height(ts) / 2.0f, ts, 800, WHITE_A(240), 0, 0, ALIGN_LEFT); return h + 8 + text_width("Roger Ebert", ts, 800, 0); }
  if (strstr(s, "Anime") || !strcmp(s, "MAL")) { float w = h * 2.1f; gfx_rrect(x, y, w, h, 6, RGB(0x2e, 0x51, 0xa2)); text_draw("MAL", x + w / 2, cy - text_line_height(ts) / 2.0f, ts, 800, WHITE_A(255), 0, 0, ALIGN_CENTER);
    text_draw("MyAnimeList", x + w + 8, cy - text_line_height(ts) / 2.0f, ts, 800, WHITE_A(240), 0, 0, ALIGN_LEFT); return w + 8 + text_width("MyAnimeList", ts, 800, 0); }
  if (strstr(s, "audience") || strstr(s, "Audience")) { float r = h / 2; gfx_circle(x + r, cy + r * 0.08f, r * 0.92f, RGB(0xf5, 0xc5, 0x18));
    text_draw("RT audience", x + h + 8, cy - text_line_height(ts) / 2.0f, ts, 800, WHITE_A(240), 0, 0, ALIGN_LEFT); return h + 8 + text_width("RT audience", ts, 800, 0); }
  uint32_t c = src_col(s); gfx_circle(x + h * 0.3f, cy, h * 0.3f, c); text_draw(s, x + h * 0.7f, cy - text_line_height(ts) / 2.0f, ts, 700, WHITE_A(220), 0, 0, ALIGN_LEFT); return h * 0.7f + text_width(s, ts, 700, 0);
}

static void score_tile(const char *name,const char *val,float x,float y,float w) {
  uint32_t c = src_col(name);
  gfx_rrect(x,y,w,64,14,RGB(0x1f,0x1c,0x28));
  gfx_rrect_v(x,y,w,64,14,col_alpha(c,0.16f),col_alpha(c,0.02f));
  gfx_ring(x,y,w,64,14,1,col_alpha(c,0.35f));
  gfx_clip_push(x,y,w,32);
  src_logo(name,x+10,y+17,22);
  gfx_clip_pop();
  text_draw(val,x+10,y+30,26,800,WHITE_A(255),-0.4f,w-20,ALIGN_LEFT);
}
void mt_ratings_draw_bar(const char *id, float x, float y, float w, float h) {
  if (!id || w < 80 || h < 80) return;
  MtRating got[MT_RATE_MAX];
  int n = mt_ratings_get(id, got, MT_RATE_MAX);
  if (!n) return;
  char order[MT_RATE_MAX][20];
  int no = mt_rating_sources(order, MT_RATE_MAX);
  const char *src[4]; char val[4][16]; int count=0;
  for (int i=0;i<no && count<4;i++) {
    const MtRating *r=find_src(got,n,order[i]);
    if (!r) continue;
    mt_rating_label(r->source,r->value,r->scale,val[count],16);
    if (val[count][0]) src[count++]=r->source;
  }
  float bh=h<280?36:40;
  score_strip(x,y+h-bh,w,bh,count,src,val);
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
    char val[16];
    static const char *names[] = {
  "IMDb", "Rotten Tomatoes", "RT audience", "Metacritic", "Metacritic users",
  "Letterboxd", "TMDB", "Trakt", "Roger Ebert", "MyAnimeList", NULL
};
    const char *name=r->source;
    for (int j=0;j<10;j++) if (!strcmp(SRC_ALL[j],name)) { name=names[j]; break; }
    mt_rating_label(r->source, r->value, r->scale, val, sizeof val);
    float tw=184;
    if (!rtl && cx + tw > x + maxW) break;
    if (rtl && x - cx + tw > maxW) break;
    float bx = rtl ? cx - tw : cx;
    score_tile(name,val,bx,y,tw);
    cx += (rtl ? -1 : 1) * (tw + 10);
    drawn++;
  }
  return drawn ? h : 0;
}
