#include "core/ratings.h"
#include "core/mtsync.h"
#include "core/store.h"
#include "core/net.h"
#include "core/json.h"
#include "core/stremio.h"
#include "core/app.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define RT_MEM 384
#define RT_WANT 192
#define RT_TTL 86400
#define RT_MISS 120
#define RT_BATCH 50

static const char *const SRC[] = {
  "imdb", "tomatoes", "tomatoesAudience", "metacritic", "metacriticUser",
  "letterboxd", "tmdb", "trakt", "rogerebert", "myanimelist", NULL
};
static const char *const SRC_LB[] = {
  "IMDb", "Rotten Tomatoes", "RT audience", "Metacritic", "Metacritic users",
  "Letterboxd", "TMDB", "Trakt", "Roger Ebert", "MyAnimeList", NULL
};
static const char *const PREF_DEF[] = { "imdb", "tomatoes", "metacritic", "letterboxd", NULL };

typedef struct { RtItem it; long at; int empty; } Slot;
static Slot mem[RT_MEM];
static char want[RT_WANT][24];
static int nWant;
static char flight[RT_BATCH][24];
static int nFlight;
static unsigned req;
static unsigned gen;
static double scrollAt;
static int inited;
static char prefCsv[200];
static char prefId[RT_PREF_MAX][20];
static int nPref;

static int src_ok(const char *s) {
  if (!s) return 0;
  for (int i = 0; SRC[i]; i++) if (!strcmp(SRC[i], s)) return 1;
  return 0;
}
static unsigned hash_id(const char *id) {
  unsigned h = 2166136261u;
  for (; id && *id; id++) h = (h ^ (unsigned char)*id) * 16777619u;
  return h;
}
static Slot *slot_find(const char *id) {
  if (!id || !id[0]) return NULL;
  unsigned h = hash_id(id) % RT_MEM;
  for (int n = 0; n < RT_MEM; n++) {
    Slot *s = &mem[(h + n) % RT_MEM];
    if (!s->it.id[0]) return NULL;
    if (!strcmp(s->it.id, id)) return s;
  }
  return NULL;
}
static Slot *slot_put(const char *id) {
  Slot *s = slot_find(id);
  if (s) return s;
  unsigned h = hash_id(id) % RT_MEM;
  for (int n = 0; n < RT_MEM; n++) {
    s = &mem[(h + n) % RT_MEM];
    if (!s->it.id[0]) { memset(s, 0, sizeof *s); snprintf(s->it.id, sizeof s->it.id, "%s", id); return s; }
  }
  s = &mem[h];
  memset(s, 0, sizeof *s);
  snprintf(s->it.id, sizeof s->it.id, "%s", id);
  return s;
}
static void disk_key(const char *id, char *out, size_t cap) { snprintf(out, cap, "rt:%s", id); }
static void disk_save(const Slot *s) {
  cJSON *o = cJSON_CreateObject();
  if (!o) return;
  cJSON_AddStringToObject(o, "id", s->it.id);
  cJSON *arr = cJSON_AddArrayToObject(o, "ratings");
  for (int i = 0; i < s->it.n; i++) {
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "source", s->it.score[i].source);
    cJSON_AddNumberToObject(r, "value", s->it.score[i].value);
    cJSON_AddNumberToObject(r, "scale", s->it.score[i].scale);
    if (s->it.score[i].votes > 0) cJSON_AddNumberToObject(r, "votes", s->it.score[i].votes);
    cJSON_AddItemToArray(arr, r);
  }
  char *txt = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  if (!txt) return;
  char key[40]; disk_key(s->it.id, key, sizeof key);
  cache_write(key, (const unsigned char *)txt, strlen(txt));
  free(txt);
}
static int disk_load(const char *id, Slot *dst) {
  char key[40]; disk_key(id, key, sizeof key);
  size_t n = 0;
  unsigned char *b = cache_read(key, RT_TTL, &n);
  if (!b) return 0;
  char wrap[2400];
  if (n + 16 >= sizeof wrap) { free(b); return 0; }
  snprintf(wrap, sizeof wrap, "{\"items\":[%s]}", (char *)b);
  free(b);
  RtItem one;
  if (ratings_parse(wrap, &one, 1) < 1) return 0;
  memset(dst, 0, sizeof *dst);
  dst->it = one;
  dst->at = time(NULL);
  dst->empty = one.n == 0;
  return 1;
}
static void pref_join(void) {
  prefCsv[0] = 0;
  for (int i = 0; i < nPref; i++) {
    size_t u = strlen(prefCsv);
    snprintf(prefCsv + u, sizeof prefCsv - u, "%s%s", i ? "," : "", prefId[i]);
  }
}
static void pref_split(const char *csv) {
  nPref = 0;
  char buf[200];
  snprintf(buf, sizeof buf, "%s", csv && csv[0] ? csv : "");
  for (char *p = buf; *p && nPref < RT_PREF_MAX; ) {
    char *c = strchr(p, ',');
    if (c) *c = 0;
    if (src_ok(p)) {
      int dup = 0;
      for (int i = 0; i < nPref; i++) if (!strcmp(prefId[i], p)) dup = 1;
      if (!dup) snprintf(prefId[nPref++], sizeof prefId[0], "%s", p);
    }
    if (!c) break;
    p = c + 1;
  }
  if (!nPref) for (int i = 0; PREF_DEF[i]; i++) snprintf(prefId[nPref++], sizeof prefId[0], "%s", PREF_DEF[i]);
  pref_join();
}
void ratings_init(void) {
  if (inited) return;
  inited = 1;
  pref_split(store_get("ratingSources", ""));
}
int ratings_source_count(void) { int n = 0; while (SRC[n]) n++; return n; }
const char *ratings_source_id(int i) { return i >= 0 && i < ratings_source_count() ? SRC[i] : ""; }
const char *ratings_source_label(const char *source) {
  for (int i = 0; SRC[i]; i++) if (source && !strcmp(SRC[i], source)) return SRC_LB[i];
  return source ? source : "";
}
void ratings_format(const RtScore *s, char *out, size_t cap) {
  if (!out || !cap) return;
  out[0] = 0;
  if (!s) return;
  if (s->scale >= 99.0f) snprintf(out, cap, "%.0f%%", s->value);
  else snprintf(out, cap, "%.1f", s->value);
}
int ratings_pref_count(void) { ratings_init(); return nPref; }
const char *ratings_pref_at(int i) { ratings_init(); return i >= 0 && i < nPref ? prefId[i] : ""; }
int ratings_pref_has(const char *source) {
  ratings_init();
  for (int i = 0; i < nPref; i++) if (source && !strcmp(prefId[i], source)) return 1;
  return 0;
}
const char *ratings_pref_csv(void) { ratings_init(); return prefCsv; }
void ratings_pref_apply(const char *csv) {
  ratings_init();
  pref_split(csv);
  store_set("ratingSources", prefCsv);
  gen++;
}
void ratings_pref_save(const char *csv) {
  ratings_pref_apply(csv);
  store_flush();
  if (mtsync_signed_in()) mtsync_set_rating_sources(prefCsv, NULL, NULL);
}
void ratings_pref_toggle(const char *source) {
  ratings_init();
  if (!src_ok(source)) return;
  char next[200]; next[0] = 0;
  int had = ratings_pref_has(source);
  if (had && nPref <= 1) return;
  for (int i = 0; i < nPref; i++) {
    if (had && !strcmp(prefId[i], source)) continue;
    size_t u = strlen(next);
    snprintf(next + u, sizeof next - u, "%s%s", u ? "," : "", prefId[i]);
  }
  if (!had) {
    size_t u = strlen(next);
    snprintf(next + u, sizeof next - u, "%s%s", u ? "," : "", source);
  }
  ratings_pref_save(next);
}
void ratings_pref_move(const char *source, int dir) {
  ratings_init();
  int at = -1;
  for (int i = 0; i < nPref; i++) if (source && !strcmp(prefId[i], source)) at = i;
  int to = at + dir;
  if (at < 0 || to < 0 || to >= nPref) return;
  char tmp[20];
  snprintf(tmp, sizeof tmp, "%s", prefId[at]);
  snprintf(prefId[at], sizeof prefId[0], "%s", prefId[to]);
  snprintf(prefId[to], sizeof prefId[0], "%s", tmp);
  pref_join();
  ratings_pref_save(prefCsv);
}
int ratings_rated_poster(const char *url) {
  if (!url) return 0;
  return strstr(url, "ratingposterdb.com") || strstr(url, "top-posters.com") ? 1 : 0;
}
unsigned ratings_gen(void) { return gen; }

int ratings_parse(const char *json, RtItem *out, int max) {
  if (!json || !out || max <= 0) return 0;
  cJSON *j = cJSON_Parse(json);
  if (!j) return 0;
  const cJSON *items = js_arr(j, "items");
  int n = 0;
  const cJSON *it;
  if (items) cJSON_ArrayForEach(it, items) {
    if (n >= max) break;
    const char *id = js_str(it, "id", "");
    if (!sb_is_imdb(id)) continue;
    RtItem *d = &out[n];
    memset(d, 0, sizeof *d);
    snprintf(d->id, sizeof d->id, "%s", id);
    const cJSON *r;
    cJSON_ArrayForEach(r, js_arr(it, "ratings")) {
      if (d->n >= RT_SRC_MAX) break;
      const char *src = js_str(r, "source", "");
      if (!src_ok(src)) continue;
      double v = js_numstr(r, "value", 0);
      double sc = js_numstr(r, "scale", 0);
      if (sc <= 0) {
        if (!strcmp(src, "letterboxd")) sc = 5;
        else if (!strcmp(src, "rogerebert")) sc = 4;
        else if (!strcmp(src, "tomatoes") || !strcmp(src, "tomatoesAudience") || !strcmp(src, "metacritic") || !strcmp(src, "metacriticUser")) sc = 100;
        else sc = 10;
      }
      if (v <= 0) continue;
      RtScore *s = &d->score[d->n++];
      snprintf(s->source, sizeof s->source, "%s", src);
      s->value = (float)v;
      s->scale = (float)sc;
      s->votes = (int)js_numstr(r, "votes", 0);
    }
    n++;
  }
  cJSON_Delete(j);
  return n;
}

void ratings_store(const RtItem *it) {
  if (!it || !sb_is_imdb(it->id)) return;
  Slot *s = slot_put(it->id);
  s->it = *it;
  s->at = time(NULL);
  s->empty = it->n == 0;
  disk_save(s);
  gen++;
}

static int in_flight(const char *id) {
  for (int i = 0; i < nFlight; i++) if (!strcmp(flight[i], id)) return 1;
  return 0;
}
static int queued(const char *id) {
  for (int i = 0; i < nWant; i++) if (!strcmp(want[i], id)) return 1;
  return in_flight(id);
}
void ratings_want(const char *id) {
  ratings_init();
  if (!sb_is_imdb(id) || strlen(id) >= sizeof want[0]) return;
  if (ratings_get(id)) return;
  Slot *s = slot_find(id);
  if (s && s->empty && time(NULL) - s->at < RT_MISS) return;
  if (queued(id) || nWant >= RT_WANT) return;
  snprintf(want[nWant++], sizeof want[0], "%s", id);
}
void ratings_scroll(void) { scrollAt = app_now(); }
const RtItem *ratings_get(const char *id) {
  ratings_init();
  if (!sb_is_imdb(id)) return NULL;
  Slot *s = slot_find(id);
  if (!s) {
    Slot tmp;
    if (!disk_load(id, &tmp)) return NULL;
    s = slot_put(id);
    *s = tmp;
  }
  if (s->empty || s->it.n <= 0) return NULL;
  if (time(NULL) - s->at > RT_TTL) return NULL;
  return &s->it;
}
const RtScore *ratings_score(const RtItem *it, const char *source) {
  if (!it || !source) return NULL;
  for (int i = 0; i < it->n; i++) if (!strcmp(it->score[i].source, source)) return &it->score[i];
  return NULL;
}

static void on_ratings(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; (void)ud;
  req = 0;
  long now = time(NULL);
  if (st == 200 && body) {
    RtItem got[RT_BATCH];
    int n = ratings_parse((const char *)body, got, RT_BATCH);
    for (int i = 0; i < n; i++) {
      Slot *s = slot_put(got[i].id);
      s->it = got[i];
      s->at = now;
      s->empty = got[i].n == 0;
      disk_save(s);
    }
    for (int i = 0; i < nFlight; i++) {
      int hit = 0;
      for (int k = 0; k < n; k++) if (!strcmp(got[k].id, flight[i])) hit = 1;
      if (!hit) { Slot *s = slot_put(flight[i]); s->at = now; s->empty = 1; s->it.n = 0; }
    }
    gen++;
  } else {
    for (int i = 0; i < nFlight; i++) {
      Slot *s = slot_put(flight[i]);
      if (!s->it.n) { s->at = now; s->empty = 1; }
    }
    fprintf(stderr, "[ratings] batch status %d\n", st);
  }
  nFlight = 0;
}

void ratings_tick(void) {
  ratings_init();
  if (req || nWant <= 0) return;
  if (app_now() - scrollAt < 0.18) return;
  nFlight = 0;
  char ids[RT_BATCH * 16];
  ids[0] = 0;
  while (nWant > 0 && nFlight < RT_BATCH) {
    char id[24];
    snprintf(id, sizeof id, "%s", want[0]);
    memmove(want[0], want[1], (size_t)(nWant - 1) * sizeof want[0]);
    nWant--;
    if (ratings_get(id) || in_flight(id)) continue;
    snprintf(flight[nFlight++], sizeof flight[0], "%s", id);
    size_t u = strlen(ids);
    snprintf(ids + u, sizeof ids - u, "%s%s", u ? "," : "", id);
  }
  if (!nFlight) return;
  const char *pid = mtsync_profile_id();
  if (!mtsync_signed_in() || !pid || !pid[0]) { nFlight = 0; return; }
  char url[980], hdr[120];
  snprintf(url, sizeof url, "%s/api/v1/ratings?ids=%s", mtsync_sync_url(), ids);
  snprintf(hdr, sizeof hdr, "X-MovieTime-Profile: %s", pid);
  req = net_get_hdr(url, hdr, on_ratings, NULL);
  if (!req) {
    for (int i = 0; i < nFlight && nWant < RT_WANT; i++) snprintf(want[nWant++], sizeof want[0], "%s", flight[i]);
    nFlight = 0;
  }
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
void ratings_bar_draw(const char *id, float x, float y, float w) {
  if (!id || w < 80) return;
  ratings_want(id);
  const RtItem *it = ratings_get(id);
  if (!it) return;
  int n = 0; const char *sc[4]; char txt[4][16];
  for (int i = 0; i < ratings_pref_count() && n < 4; i++) {
    const RtScore *s = ratings_score(it, ratings_pref_at(i)); if (!s) continue;
    ratings_format(s, txt[n], sizeof txt[n]); if (!txt[n][0]) continue; sc[n++] = s->source;
  }
  score_strip(x,y,w,28,n,sc,txt);
}
