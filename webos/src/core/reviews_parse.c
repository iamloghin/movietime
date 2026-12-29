#include "core/reviews_parse.h"
#include "core/json.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

static void copy(char *out, size_t cap, const char *s) { snprintf(out, cap, "%s", s ? s : ""); }
static void add(RpPack *o, const char *from, const char *user, const char *text, int score, int likes, int spoiler, const char *date) {
  if (!text || !*text || o->nc >= RP_MAXC) return;
  RpComment *c = &o->c[o->nc++];
  copy(c->from, sizeof c->from, from); copy(c->user, sizeof c->user, user && *user ? user : "");
  copy(c->text, sizeof c->text, text); copy(c->date, sizeof c->date, date);
  c->score = score < 0 ? 0 : score > 10 ? 10 : score; c->likes = likes; c->spoiler = spoiler;
}
int reviews_parse_backend(const char *json, size_t len, RpPack *out) {
  memset(out, 0, sizeof *out); if (!json || !len) return 0;
  cJSON *j = cJSON_ParseWithLength(json, len); if (!j) return 0;
  const cJSON *tr = js_obj(j, "trakt"), *rt = tr ? js_obj(tr, "ratings") : NULL;
  if (rt) {
    out->rating = (float)js_num(rt, "rating", 0); out->votes = (int)js_num(rt, "votes", 0);
    const cJSON *d = js_obj(rt, "distribution");
    if (d) for (int i = 0; i < 10; i++) { char k[4]; snprintf(k, sizeof k, "%d", i + 1); out->dist[i] = (int)js_num(d, k, 0); if (out->dist[i] > 0) out->hasDist = 1; }
    if (out->rating > 0) out->trakt = 1;
  }
  const cJSON *c;
  if (tr) cJSON_ArrayForEach(c, js_arr(tr, "comments"))
    add(out, "Trakt", js_str(c, "author", js_str(c, "username", "")), js_str(c, "content", js_str(c, "comment", "")), (int)js_num(c, "rating", 0), (int)js_num(c, "likes", 0), js_bool(c, "spoiler", 0), js_str(c, "date", js_str(c, "created_at", NULL)));
  const cJSON *tm = js_obj(j, "tmdb");
  if (tm) cJSON_ArrayForEach(c, js_arr(tm, "reviews"))
    add(out, "TMDB", js_str(c, "author", ""), js_str(c, "content", ""), (int)(js_num(c, "rating", 0) + 0.5), 0, 0, js_str(c, "date", NULL));
  out->ok = 1; cJSON_Delete(j); return 1;
}
