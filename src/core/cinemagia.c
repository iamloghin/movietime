#include "core/cinemagia.h"
#include "core/i18n.h"
#include "core/net.h"
#include "core/json.h"
#include "core/store.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <pthread.h>

int cine_ro(void) { const char *l = i18n_lang(); return l && !strcmp(l, "ro"); }

void cine_rewrite_url(const char *in, char *out, size_t cap) {
  if (!in) { if (cap) out[0] = 0; return; }
  char tmp[768];
  snprintf(tmp, sizeof tmp, "%s", in);
  char *p = strstr(tmp, "://m.cinemagia.ro");
  if (p) {
    char rebuilt[768];
    size_t pre = (size_t)(p - tmp);
    snprintf(rebuilt, sizeof rebuilt, "%.*s://www.cinemagia.ro%s", (int)pre, tmp, p + strlen("://m.cinemagia.ro"));
    snprintf(tmp, sizeof tmp, "%s", rebuilt);
  }
  snprintf(out, cap, "%s", tmp);
}

void cine_unescape_url(char *url) {
  if (!url) return;
  char *w = url;
  for (char *r = url; *r; r++) {
    if (r[0] == '\\' && r[1] == '/') { *w++ = '/'; r++; }
    else *w++ = *r;
  }
  *w = 0;
  char *q = strstr(url, "?&q=");
  if (!q) q = strstr(url, "?q=");
  if (q) *q = 0;
}

int cine_year_of(const char *s) {
  if (!s || !*s) return 0;
  while (*s && (*s < '0' || *s > '9')) s++;
  int y = atoi(s);
  return (y >= 1880 && y <= 2100) ? y : 0;
}

static void lower_copy(const char *in, char *out, size_t cap) {
  size_t i = 0; if (!cap) return;
  for (; in && in[i] && i + 1 < cap; i++) out[i] = (char)tolower((unsigned char)in[i]);
  out[i] = 0;
}

static int title_close(const char *a, const char *b) {
  char x[256], y[256]; lower_copy(a, x, sizeof x); lower_copy(b, y, sizeof y);
  if (!x[0] || !y[0]) return 0;
  if (!strcmp(x, y)) return 3;
  if (strstr(x, y) || strstr(y, x)) return 2;
  /* strip punctuation */
  char *p = x, *q = x; for (; *p; p++) if (isalnum((unsigned char)*p) || *p == ' ') *q++ = *p; *q = 0;
  p = y; q = y; for (; *p; p++) if (isalnum((unsigned char)*p) || *p == ' ') *q++ = *p; *q = 0;
  if (!strcmp(x, y)) return 3;
  if (strstr(x, y) || strstr(y, x)) return 2;
  return 0;
}

int cine_parse_autocomplete(const char *json, const char *title, int year, const char *imdb,
                            char *pageUrl, size_t cap) {
  if (pageUrl && cap) pageUrl[0] = 0;
  if (!json) return 0;
  cJSON *root = cJSON_Parse(json); if (!root) return 0;
  const cJSON *arr = cJSON_GetObjectItemCaseSensitive(root, "result");
  if (!cJSON_IsArray(arr)) { cJSON_Delete(root); return 0; }
  int best = -1, bestScore = 0; const cJSON *e; int i = 0;
  cJSON_ArrayForEach(e, arr) {
    const char *ty = js_str(e, "parent_type", "");
    if (ty[0] && strcmp(ty, "movie") && strcmp(ty, "serial")) { i++; continue; }
    const char *t1 = js_str(e, "title_1", js_str(e, "title", ""));
    const char *t2 = js_str(e, "title_2", "");
    int sc = title_close(title, t1); int sc2 = title_close(title, t2); if (sc2 > sc) sc = sc2;
    int y = 0; const cJSON *yv = cJSON_GetObjectItemCaseSensitive(e, "year");
    if (cJSON_IsNumber(yv)) y = (int)yv->valuedouble;
    else if (cJSON_IsString(yv) && yv->valuestring) y = cine_year_of(yv->valuestring);
    if (year && y && year != y) { i++; continue; }
    if (year && y && year == y) sc += 2;
    if (sc > bestScore) { bestScore = sc; best = i; }
    i++;
  }
  int ok = 0;
  if (best >= 0 && bestScore > 0) {
    const cJSON *hit = cJSON_GetArrayItem(arr, best);
    const char *u = js_str(hit, "url", "");
    if (u[0] && pageUrl && cap) {
      snprintf(pageUrl, cap, "%s", u);
      cine_unescape_url(pageUrl);
      cine_rewrite_url(pageUrl, pageUrl, cap);
      ok = pageUrl[0] != 0;
    }
  }
  (void)imdb;
  cJSON_Delete(root);
  return ok;
}

void cine_format_dur(const char *mmss, char *out, size_t cap, int *sec) {
  int m = 0, s = 0;
  if (mmss) sscanf(mmss, "%d:%d", &m, &s);
  if (sec) *sec = m * 60 + s;
  if (!out || !cap) return;
  if (m > 0 && s > 0) snprintf(out, cap, "%dm%ds", m, s);
  else if (m > 0) snprintf(out, cap, "%dm", m);
  else snprintf(out, cap, "%ds", s);
}

static const char *find_ci(const char *h, const char *n) {
  size_t nl = strlen(n);
  for (; *h; h++) if (!strncasecmp(h, n, nl)) return h;
  return NULL;
}

static void abs_url(const char *href, char *out, size_t cap) {
  if (!href) { out[0] = 0; return; }
  if (!strncmp(href, "http", 4)) { cine_rewrite_url(href, out, cap); return; }
  if (href[0] == '/') snprintf(out, cap, "https://www.cinemagia.ro%s", href);
  else snprintf(out, cap, "https://www.cinemagia.ro/%s", href);
  cine_rewrite_url(out, out, cap);
}

static int already(CineTrailer *out, int n, const char *url) {
  for (int i = 0; i < n; i++) if (!strcmp(out[i].page, url)) return 1;
  return 0;
}

int cine_parse_movie(const char *html, const char *imdb, CineTrailer *out, int max) {
  if (!html || !out || max <= 0) return 0;
  if (imdb && !strncmp(imdb, "tt", 2)) {
    const char *p = html; int foundOther = 0, foundSame = 0;
    while ((p = strstr(p, "tt"))) {
      if (p[2] >= '0' && p[2] <= '9') {
        char id[16]; int k = 0; id[k++] = 't'; id[k++] = 't';
        const char *q = p + 2; while (*q >= '0' && *q <= '9' && k < 15) id[k++] = *q++;
        id[k] = 0;
        if (k >= 9) { if (!strcmp(id, imdb)) foundSame = 1; else foundOther = 1; }
      }
      p += 2;
    }
    if (foundOther && !foundSame) return 0; /* a different IMDb id is on the page */
  }
  int n = 0;
  const char *p = html;
  while (n < max && (p = find_ci(p, "trailer_holder"))) {
    const char *block = p;
    const char *end = find_ci(p + 14, "trailer_holder");
    if (!end) end = html + strlen(html);
    /* duration */
    char mmss[16] = "";
    const char *d = find_ci(block, "class=\"duration\"");
    if (!d || d > end) d = find_ci(block, "class='duration'");
    if (d && d < end) {
      const char *gt = strchr(d, '>');
      if (gt && gt < end) { gt++; int k = 0; while (*gt && *gt != '<' && k < 15) mmss[k++] = *gt++; mmss[k] = 0; }
    }
    /* href of the trailer */
    char href[512] = "";
    const char *a = block;
    while ((a = find_ci(a, "href=")) && a < end) {
      a += 5; char q = (*a == '"' || *a == '\'') ? *a++ : 0;
      int k = 0; while (*a && k < 500 && ((q && *a != q) || (!q && *a != ' ' && *a != '>'))) href[k++] = *a++;
      href[k] = 0;
      if (strstr(href, "trailer") || strstr(href, "/video") || strstr(href, "cinemagia.ro")) break;
      href[0] = 0;
    }
    if (href[0]) {
      char url[512]; abs_url(href, url, sizeof url);
      cine_unescape_url(url);
      if (!already(out, n, url)) {
        memset(&out[n], 0, sizeof out[n]);
        snprintf(out[n].page, sizeof out[n].page, "%s", url);
        cine_format_dur(mmss[0] ? mmss : "0:00", out[n].dur, sizeof out[n].dur, &out[n].sec);
        n++;
      }
    }
    p += 14;
  }
  return n;
}

int cine_iframe_id(const char *html_or_url, char *out, size_t cap) {
  if (out && cap) out[0] = 0;
  if (!html_or_url) return 0;
  const char *p = strstr(html_or_url, "video.cinemagia.ro/if/");
  if (!p) p = strstr(html_or_url, "/if/");
  if (!p) return 0;
  p = strstr(p, "/if/"); if (!p) return 0; p += 4;
  int k = 0; while (*p && *p != '&' && *p != '?' && *p != '"' && *p != '\'' && *p != ' ' && *p != '<' && k + 1 < (int)cap) out[k++] = *p++;
  out[k] = 0;
  return k > 0;
}

static int mp4_score(const char *u) {
  if (strstr(u, "720") || strstr(u, "1080")) return 3;
  if (strstr(u, "360")) return 1;
  return 2;
}

int cine_pick_mp4(const char *html, char *best, size_t bcap, char *alt, size_t acap) {
  if (best && bcap) best[0] = 0; if (alt && acap) alt[0] = 0;
  if (!html) return 0;
  char hi[2048] = "", lo[2048] = ""; int hiS = -1;
  const char *p = html;
  while ((p = strstr(p, "https://"))) {
    char u[2048]; int k = 0;
    while (p[k] && p[k] != '"' && p[k] != '\'' && p[k] != ' ' && p[k] != '<' && p[k] != ')' && k < 2040) { u[k] = p[k]; k++; }
    u[k] = 0;
    if (strstr(u, ".mp4")) {
      int sc = mp4_score(u);
      if (sc >= 2 && sc > hiS) { snprintf(hi, sizeof hi, "%s", u); hiS = sc; }
      if (sc == 1 && !lo[0]) snprintf(lo, sizeof lo, "%s", u);
      if (sc == 2 && hiS < 2) { snprintf(hi, sizeof hi, "%s", u); hiS = 2; }
    }
    p += 8;
  }
  if (!hi[0] && lo[0]) snprintf(hi, sizeof hi, "%s", lo);
  if (hi[0] && best) snprintf(best, bcap, "%s", hi);
  if (lo[0] && hi[0] && strcmp(lo, hi) && alt) snprintf(alt, acap, "%s", lo);
  return hi[0] != 0;
}

/* ---- async jobs: worker fills, cine_tick delivers; c_finish holds a ref ---- */
enum { J_LIST = 1, J_PLAY = 2 };
typedef struct Job {
  unsigned tok; int kind, refs, cancel, done, delivered;
  char title[256], imdb[16], page[512], playPage[512];
  int year;
  CineTrailer list[CINE_MAX]; int n;
  CinePlay play;
  char err[64];
  CineListCb lcb; CinePlayCb pcb; void *ud;
  struct Job *next;
} Job;
static Job *jobs; static unsigned nextTok = 1;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char cacheTitle[256], cacheImdb[16]; static int cacheYear, cacheN = -1; static CineTrailer cache[CINE_MAX];

static void jdrop(Job *j) { if (--j->refs <= 0) free(j); }

static char *fetch(const char *url) {
  char u[768]; cine_rewrite_url(url, u, sizeof u);
  int st = 0; size_t len = 0;
  unsigned char *b = net_fetch_sync_hdr(u, "User-Agent: " CINE_UA, &len, &st, 20000);
  if (!b || st < 200 || st >= 400) { free(b); return NULL; }
  return (char *)b;
}

static void urlenc(const char *in, char *out, size_t cap) {
  static const char *hex = "0123456789ABCDEF"; size_t o = 0;
  for (; in && *in && o + 4 < cap; in++) {
    unsigned char c = (unsigned char)*in;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out[o++] = (char)c;
    else { out[o++] = '%'; out[o++] = hex[c >> 4]; out[o++] = hex[c & 15]; }
  }
  out[o] = 0;
}

static void run_list(Job *j) {
  char q[256], url[512]; urlenc(j->title, q, sizeof q);
  snprintf(url, sizeof url, "https://www.cinemagia.ro/dispatcher.php?controller=HeaderAutocomplete&q=%s", q);
  char *js = fetch(url);
  if (!js) { snprintf(j->err, sizeof j->err, "unavailable"); return; }
  if (!cine_parse_autocomplete(js, j->title, j->year, j->imdb, j->page, sizeof j->page)) {
    free(js); snprintf(j->err, sizeof j->err, "unavailable"); return;
  }
  free(js);
  char *html = fetch(j->page);
  if (!html) { snprintf(j->err, sizeof j->err, "unavailable"); return; }
  j->n = cine_parse_movie(html, j->imdb, j->list, CINE_MAX);
  free(html);
}

static void run_play(Job *j) {
  char *html = fetch(j->playPage);
  if (!html) { snprintf(j->err, sizeof j->err, "unavailable"); return; }
  char id[64];
  if (!cine_iframe_id(html, id, sizeof id)) { free(html); snprintf(j->err, sizeof j->err, "unavailable"); return; }
  free(html);
  char iframe[256]; snprintf(iframe, sizeof iframe, "https://video.cinemagia.ro/if/%s", id);
  char *ifr = fetch(iframe);
  if (!ifr) { snprintf(j->err, sizeof j->err, "unavailable"); return; }
  if (!cine_pick_mp4(ifr, j->play.url, sizeof j->play.url, j->play.alt, sizeof j->play.alt))
    snprintf(j->err, sizeof j->err, "unavailable");
  else snprintf(j->play.name, sizeof j->play.name, "Cinemagia");
  free(ifr);
}

static void c_finish(Job *j) { /* worker done: keep the ref until cine_tick delivers */
  pthread_mutex_lock(&mu); j->done = 1; pthread_mutex_unlock(&mu);
}

static void *worker(void *arg) {
  Job *j = arg;
  if (!j->cancel) { if (j->kind == J_LIST) run_list(j); else run_play(j); }
  c_finish(j);
  pthread_mutex_lock(&mu); jdrop(j); pthread_mutex_unlock(&mu);
  return NULL;
}

static unsigned start_job(Job *j) {
  pthread_mutex_lock(&mu);
  j->tok = nextTok++; if (!j->tok) j->tok = nextTok++;
  j->refs = 2; /* owner + worker; c_finish/tick drop the worker's after delivery via delivered flag */
  j->next = jobs; jobs = j;
  pthread_mutex_unlock(&mu);
  pthread_t th; if (pthread_create(&th, NULL, worker, j)) { j->done = 1; snprintf(j->err, sizeof j->err, "unavailable"); }
  else pthread_detach(th);
  return j->tok;
}

unsigned cine_list(const char *title, int year, const char *imdb, CineListCb cb, void *ud) {
  if (!cine_ro() || !title || !cb) return 0;
  Job *j = calloc(1, sizeof *j); if (!j) return 0;
  j->kind = J_LIST; j->lcb = cb; j->ud = ud; j->year = year;
  snprintf(j->title, sizeof j->title, "%s", title);
  snprintf(j->imdb, sizeof j->imdb, "%s", imdb ? imdb : "");
  return start_job(j);
}

unsigned cine_play(const char *trailerPage, CinePlayCb cb, void *ud) {
  if (!cine_ro() || !trailerPage || !cb) return 0;
  Job *j = calloc(1, sizeof *j); if (!j) return 0;
  j->kind = J_PLAY; j->pcb = cb; j->ud = ud;
  snprintf(j->playPage, sizeof j->playPage, "%s", trailerPage);
  cine_rewrite_url(j->playPage, j->playPage, sizeof j->playPage);
  return start_job(j);
}

void cine_cancel(unsigned tok) {
  if (!tok) return;
  pthread_mutex_lock(&mu);
  for (Job *j = jobs; j; j = j->next) if (j->tok == tok) { j->cancel = 1; j->lcb = NULL; j->pcb = NULL; }
  pthread_mutex_unlock(&mu);
}

static void cine_key(char *k, size_t cap, const char *title, int year, const char *imdb) {
  snprintf(k, cap, "cine:%s:%d:%s", imdb && imdb[0] ? imdb : "", year, title ? title : "");
}
static void cine_disk_save(void) {
  char key[320]; cine_key(key, sizeof key, cacheTitle, cacheYear, cacheImdb);
  cJSON *a = cJSON_CreateArray();
  for (int i = 0; i < cacheN; i++) { cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "page", cache[i].page); cJSON_AddStringToObject(o, "dur", cache[i].dur); cJSON_AddNumberToObject(o, "sec", cache[i].sec); cJSON_AddItemToArray(a, o); }
  char *txt = cJSON_PrintUnformatted(a); cJSON_Delete(a);
  if (txt) { cache_write(key, (const unsigned char *)txt, strlen(txt)); free(txt); }
}
static int cine_disk_load(const char *title, int year, const char *imdb) {
  char key[320]; cine_key(key, sizeof key, title, year, imdb);
  size_t n = 0; unsigned char *b = cache_read(key, 43200, &n); /* 12 h */
  if (!b) return 0;
  cJSON *a = cJSON_Parse((const char *)b); free(b);
  if (!cJSON_IsArray(a)) { cJSON_Delete(a); return 0; }
  int k = 0; const cJSON *o;
  cJSON_ArrayForEach(o, a) { if (k >= CINE_MAX) break; snprintf(cache[k].page, sizeof cache[k].page, "%s", js_str(o, "page", "")); snprintf(cache[k].dur, sizeof cache[k].dur, "%s", js_str(o, "dur", "")); cache[k].sec = (int)js_num(o, "sec", 0); k++; }
  cJSON_Delete(a);
  snprintf(cacheTitle, sizeof cacheTitle, "%s", title ? title : ""); cacheYear = year; snprintf(cacheImdb, sizeof cacheImdb, "%s", imdb ? imdb : ""); cacheN = k;
  return 1;
}
int cine_cached(const char *title, int year, const char *imdb, CineTrailer *out, int max) {
  int same = cacheN >= 0 && !strcmp(cacheTitle, title ? title : "") && cacheYear == year && !(imdb && cacheImdb[0] && strcmp(cacheImdb, imdb));
  if (!same && !cine_disk_load(title, year, imdb)) return -1;
  if (strcmp(cacheTitle, title ? title : "") || cacheYear != year) return -1;
  if (imdb && cacheImdb[0] && strcmp(cacheImdb, imdb)) return -1;
  int n = cacheN < max ? cacheN : max;
  if (out && n) memcpy(out, cache, (size_t)n * sizeof *out);
  return cacheN;
}

void cine_tick(void) {
  pthread_mutex_lock(&mu);
  Job **pp = &jobs;
  while (*pp) {
    Job *j = *pp;
    if (!j->done || j->delivered) { pp = &j->next; continue; }
    j->delivered = 1;
    *pp = j->next;
    CineListCb lcb = j->cancel ? NULL : j->lcb;
    CinePlayCb pcb = j->cancel ? NULL : j->pcb;
    void *ud = j->ud;
    pthread_mutex_unlock(&mu);
    if (j->kind == J_LIST) {
      if (!j->cancel && !j->err[0]) {
        snprintf(cacheTitle, sizeof cacheTitle, "%s", j->title); cacheYear = j->year;
        snprintf(cacheImdb, sizeof cacheImdb, "%s", j->imdb); cacheN = j->n;
        memcpy(cache, j->list, sizeof cache);
        cine_disk_save();
      }
      if (lcb) lcb(j->err[0] ? NULL : j->list, j->err[0] ? 0 : j->n, j->err[0] ? j->err : NULL, ud);
    } else if (pcb) pcb(j->err[0] ? NULL : &j->play, j->err[0] ? j->err : NULL, ud);
    pthread_mutex_lock(&mu);
    jdrop(j);
  }
  pthread_mutex_unlock(&mu);
}
