#include "core/reviews.h"
#include "core/trakt.h"
#include "core/i18n.h"
#include "core/tmdb.h"
#include "core/net.h"
#include "core/stremio.h"
#include "core/json.h"
#include "core/movietime.h"
#include "core/reviews_parse.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>

#define KEEP 12
enum { SRC_META, SRC_WIKI, SRC_TRATE, SRC_TCOMM, SRC_FIND, SRC_MVOTE, SRC_MREV, SRC_MT };
enum { RK_TRAKT = 0, RK_TMDB, RK_IMDB, RK_RT, RK_MC }; /* the sources' order in the tiles, and who gives the main score */
static Reviews kept[KEEP]; static int keptNext; static unsigned gen;
typedef struct { char key[192]; int src; } Ask; /* a request on its way: which entry it is for (the entry may be gone by then) */
typedef struct { char type[16], id[24]; int s, e; } Who;

static Reviews *find(const char *key) { for (int i = 0; i < KEEP; i++) if (kept[i].key[0] && !strcmp(kept[i].key, key)) return &kept[i]; return NULL; }
static void who_of(const Reviews *r, Who *w) { memset(w, 0, sizeof *w); sscanf(r->key, "%15[^|]|%23[^|]|%d|%d", w->type, w->id, &w->s, &w->e); }
static void touched(Reviews *r) { r->ver++; gen++; }
static Ask *ask_new(const Reviews *r, int src) { Ask *a = calloc(1, sizeof *a); snprintf(a->key, sizeof a->key, "%s", r->key); a->src = src; return a; }
/* a request that was sent counts as pending until its answer lands */
static void sent(Reviews *r, unsigned id, Ask *a) { if (id) r->pending++; else free(a); }

/* ---- what came ---- */
static void tile(Reviews *r, int rank, const char *src, const char *val) {
  for (int i = 0; i < r->ntiles; i++) if (r->tiles[i].rank == rank) { snprintf(r->tiles[i].val, sizeof r->tiles[i].val, "%s", val); return; }
  if (r->ntiles >= 6) return; int at = r->ntiles; while (at > 0 && r->tiles[at - 1].rank > rank) { r->tiles[at] = r->tiles[at - 1]; at--; } /* in the sources' fixed order */
  RevTile *t = &r->tiles[at]; t->rank = rank; snprintf(t->src, sizeof t->src, "%s", src); snprintf(t->val, sizeof t->val, "%s", val); r->ntiles++;
}
static void score(Reviews *r, int rank, float v, int votes, const char *src) {
  if (v <= 0) return; if (r->scoreSrc[0] && rank > r->rank) return;
  r->score = v; r->votes = votes; r->rank = rank; snprintf(r->scoreSrc, sizeof r->scoreSrc, "%s", src);
}
/* the comment's words: whitespace runs as one space, Trakt's [spoiler] marks dropped, cut whole at REV_TEXT */
static void words(const char *in, char *out, size_t cap) {
  size_t o = 0; int sp = 1;
  for (const char *s = in; *s; ) {
    if (*s == '[' && (!strncasecmp(s, "[spoiler]", 9) || !strncasecmp(s, "[/spoiler]", 10))) { s += s[1] == '/' ? 10 : 9; continue; }
    unsigned char c = (unsigned char)*s; int n = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 1;
    if (n == 1 && (isspace(c) || c < 0x20)) { if (!sp && o + 1 < cap) out[o++] = ' '; sp = 1; s++; continue; }
    if (o + n + 4 >= cap) { memcpy(out + o, "\xe2\x80\xa6", 3); o += 3; break; }
    memcpy(out + o, s, n); o += n; s += n; sp = 0; }
  while (o > 0 && out[o - 1] == ' ') o--; out[o] = 0;
}
static int days_ago(const char *iso) {
  struct tm tm; memset(&tm, 0, sizeof tm); if (!iso || sscanf(iso, "%d-%d-%dT%d:%d:%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec) < 3) return -1;
  tm.tm_year -= 1900; tm.tm_mon -= 1; time_t t = timegm(&tm), now = time(NULL); if (t <= 0 || now < t) return 0; return (int)((now - t) / 86400);
}
static void comment(Reviews *r, const char *from, const char *user, const char *text, int score, int likes, int replies, int spoiler, const char *created) {
  if (!text || !*text || r->nc >= REV_MAXC) return;
  if (!r->c) { r->c = calloc(REV_MAXC, sizeof *r->c); if (!r->c) return; }
  RevComment *c = &r->c[r->nc]; memset(c, 0, sizeof *c); words(text, c->text, sizeof c->text); if (!c->text[0]) return;
  snprintf(c->from, sizeof c->from, "%s", from); snprintf(c->user, sizeof c->user, "%s", user && *user ? user : "\xe2\x80\x94");
  c->score = score < 0 ? 0 : score > 10 ? 10 : score; c->likes = likes; c->replies = replies; c->spoiler = spoiler; c->days = days_ago(created); r->nc++;
}
/* the title's details: the IMDb rating (an episode's own when its entry carries one) */
static void meta_in_imdb(Reviews *r, const cJSON *m) {
  Who w; who_of(r, &w); float ir = 0;
  if (w.e) { char vid[SB_VID]; snprintf(vid, sizeof vid, "%s:%d:%d", w.id, w.s, w.e); const cJSON *v; cJSON_ArrayForEach(v, js_arr(m, "videos")) if (!strcmp(js_str(v, "id", ""), vid)) { ir = (float)js_numstr(v, "rating", js_numstr(v, "imdbRating", 0)); break; } }
  else if (!w.s) ir = (float)js_numstr(m, "imdbRating", 0);
  if (ir > 0) { char s[12]; snprintf(s, sizeof s, "%.1f", ir); tile(r, RK_IMDB, "IMDb", s); score(r, RK_IMDB, ir, 0, "IMDb"); }
}
static void on_meta(cJSON *m, void *ud) { Ask *a = ud; Reviews *r = find(a->key); if (r) { r->pending--; if (m) meta_in_imdb(r, m); touched(r); } free(a); }
static void on_mt_reviews(int st, const unsigned char *body, size_t len, void *ud) {
  Ask *a = ud; Reviews *r = find(a->key);
  fprintf(stderr, "[reviews] movietime for %s: status %d, %u bytes\n", a->key, st, (unsigned)len);
  if (r && st != -1) {
    if (st == 200 && body && len) {
      RpPack p; if (reviews_parse_backend((const char *)body, len, &p)) {
        if (p.trakt) { char s[12]; snprintf(s, sizeof s, "%d%%", (int)(p.rating * 10 + 0.5f)); tile(r, RK_TRAKT, "Trakt", s); score(r, RK_TRAKT, p.rating, p.votes, "Trakt");
          if (p.hasDist) { memcpy(r->dist, p.dist, sizeof r->dist); r->hasDist = 1; } }
        for (int i = 0; i < p.nc; i++) comment(r, p.c[i].from, p.c[i].user, p.c[i].text, p.c[i].score, p.c[i].likes, 0, p.c[i].spoiler, p.c[i].date);
      }
    }
    r->pending--; touched(r);
  }
  free(a);
}
static void start(Reviews *r) {
  Who w; who_of(r, &w); r->asked = 1;
  if (sb_is_imdb(w.id) && !w.s && (!strcmp(w.type, "movie") || !strcmp(w.type, "series"))) {
    char url[256], hdr[80]; snprintf(url, sizeof url, "%s/api/v1/reviews/%s/%s", MT_BASE, w.type, w.id);
    mt_profile_hdr(hdr, sizeof hdr); Ask *a = ask_new(r, SRC_MT);
    sent(r, hdr[0] ? net_get_hdr(url, hdr, on_mt_reviews, a) : 0, a);
  }
  cJSON *m = sb_meta_cached(w.type, w.id);
  if (m) meta_in_imdb(r, m); else { Ask *a = ask_new(r, SRC_META); r->pending++; sb_meta(w.type, w.id, on_meta, a); }
  touched(r);
}
const Reviews *reviews_get(const char *type, const char *id, int season, int episode) {
  char key[192]; snprintf(key, sizeof key, "%s|%s|%d|%d", type, id, season, episode); /* (a long addon id whole: #81) */
  { static unsigned tg, kg; static int seen; unsigned t2 = trakt_generation(), k2 = tmdb_generation(); /* a key came or went: all is asked again */
    if (seen && (t2 != tg || k2 != kg)) { for (int i = 0; i < KEEP; i++) { free(kept[i].c); memset(&kept[i], 0, sizeof kept[i]); } gen++; } seen = 1; tg = t2; kg = k2; }
  Reviews *r = find(key);
  if (!r) { r = &kept[keptNext]; keptNext = (keptNext + 1) % KEEP; free(r->c); memset(r, 0, sizeof *r); snprintf(r->key, sizeof r->key, "%s", key); start(r); }
  return r;
}
