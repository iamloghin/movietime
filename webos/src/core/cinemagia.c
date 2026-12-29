#include "core/cinemagia.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/net.h"
#include "cJSON.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static void cpy(char *d, size_t cap, const char *s) { snprintf(d, cap, "%s", s ? s : ""); }

int cine_ro(void) { const char *l = i18n_lang(); return l && !strncmp(l, "ro", 2); }

void cine_www(char *url, size_t cap) {
  if (!url || !*url) return;
  char *m = strstr(url, "://m.cinemagia.ro");
  if (m) { /* "://m." -> "://www." : two extra bytes */
    m += 3; /* at 'm' */
    size_t n = strlen(url); if (n + 2 < cap) { memmove(m + 3, m + 1, strlen(m + 1) + 1); memcpy(m, "www", 3); }
  }
  /* autocomplete result URLs carry ?&q=Title; keep dispatcher.php?controller=...&q=... */
  char *q = strstr(url, "?&q=");
  if (q) *q = 0;
}

int cine_year_of(const char *s) {
  if (!s) return 0;
  for (const char *p = s; *p; p++) if (p[0] >= '1' && p[0] <= '2' && p[1] >= '0' && p[1] <= '9' && p[2] >= '0' && p[2] <= '9' && p[3] >= '0' && p[3] <= '9') {
    int y = (p[0]-'0')*1000 + (p[1]-'0')*100 + (p[2]-'0')*10 + (p[3]-'0');
    if (y >= 1880 && y <= 2100) return y;
  }
  return 0;
}

void cine_fmt_dur(int mm, int ss, char *out, size_t cap) {
  if (!out || cap < 2) return;
  if (mm < 0) mm = 0; if (ss < 0) ss = 0;
  if (mm > 0 && ss > 0) snprintf(out, cap, "%dm%ds", mm, ss);
  else if (mm > 0) snprintf(out, cap, "%dm", mm);
  else if (ss > 0) snprintf(out, cap, "%ds", ss);
  else out[0] = 0;
}

static void unescape_url(char *s) {
  char *w = s;
  for (char *p = s; *p; p++) {
    if (p[0] == '\\' && p[1] == '/') { *w++ = '/'; p++; }
    else *w++ = *p;
  }
  *w = 0;
}

static void fold(const char *s, char *out, size_t cap) {
  size_t n = 0;
  for (; s && *s && n + 1 < cap; s++) {
    unsigned char c = (unsigned char)*s;
    if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out[n++] = (char)c;
  }
  out[n] = 0;
}

static int title_close(const char *a, const char *b) {
  char x[160], y[160]; fold(a, x, sizeof x); fold(b, y, sizeof y);
  if (!x[0] || !y[0]) return 0;
  return !strcmp(x, y) || strstr(x, y) || strstr(y, x);
}

static const char *find_imdb(const char *s) {
  if (!s) return NULL;
  for (const char *p = s; (p = strstr(p, "tt")); p++) {
    int n = 0; while (p[2+n] >= '0' && p[2+n] <= '9') n++;
    if (n >= 7 && n <= 10) return p;
  }
  return NULL;
}

int cine_parse_autocomplete(const char *json, const char *title, const char *year, const char *imdb,
                            char *urlOut, size_t cap) {
  if (!json || !urlOut || cap < 8) return 0;
  urlOut[0] = 0;
  cJSON *root = cJSON_Parse(json); if (!root) return 0;
  const cJSON *arr = cJSON_IsArray(root) ? root : js_arr(root, "results");
  if (!arr) arr = js_arr(root, "data");
  int wantY = cine_year_of(year);
  const char *best = NULL; int bestScore = -1; char bestUrl[512] = "";
  const cJSON *it;
  cJSON_ArrayForEach(it, arr) {
    const char *u = js_str(it, "url", "");
    const char *nm = js_str(it, "name", js_str(it, "title", js_str(it, "label", "")));
    const char *yr = NULL; char yb[16] = "";
    const cJSON *yv = cJSON_GetObjectItemCaseSensitive(it, "year");
    if (cJSON_IsString(yv) && yv->valuestring) yr = yv->valuestring;
    else if (cJSON_IsNumber(yv)) { snprintf(yb, sizeof yb, "%d", (int)yv->valuedouble); yr = yb; }
    if (!u[0]) continue;
    char url[512]; cpy(url, sizeof url, u); unescape_url(url); cine_www(url, sizeof url);
    if (!strstr(url, "cinemagia.ro")) continue;
    if (title && *title && nm[0] && !title_close(nm, title) && !title_close(url, title)) continue;
    int score = 1;
    int gy = cine_year_of(yr); if (!gy) gy = cine_year_of(url);
    if (wantY && gy && gy != wantY) continue;
    if (wantY && gy == wantY) score += 4;
    const char *pageImdb = js_str(it, "imdb", js_str(it, "imdb_id", ""));
    if (imdb && !strncmp(imdb, "tt", 2) && pageImdb[0] && strncmp(pageImdb, "tt", 2) == 0) {
      if (strncmp(pageImdb, imdb, 16)) continue; /* different IMDb id: reject */
      score += 8;
    }
    if (score > bestScore) { bestScore = score; best = url; cpy(bestUrl, sizeof bestUrl, url); }
  }
  cJSON_Delete(root);
  if (bestScore < 0) return 0;
  cpy(urlOut, cap, bestUrl[0] ? bestUrl : best);
  cine_www(urlOut, cap);
  return urlOut[0] != 0;
}

static int parse_mmss(const char *s, int *mm, int *ss) {
  int a = 0, b = 0;
  if (sscanf(s, "%d:%d", &a, &b) == 2) { *mm = a; *ss = b; return 1; }
  return 0;
}

static const char *skip_ws(const char *p) { while (*p && isspace((unsigned char)*p)) p++; return p; }

static int attr_href(const char *blk, const char *end, char *out, size_t cap) {
  const char *p = blk;
  while (p < end) {
    const char *h = strstr(p, "href="); if (!h || h >= end) break;
    h += 5; char q = (*h == '"' || *h == '\'') ? *h++ : 0;
    size_t n = 0;
    while (h < end && *h && n + 1 < cap && (q ? *h != q : !isspace((unsigned char)*h) && *h != '>')) out[n++] = *h++;
    out[n] = 0;
    if (strstr(out, "trailer") || strstr(out, "cinemagia.ro") || out[0] == '/') return 1;
    p = h;
  }
  out[0] = 0; return 0;
}

static void abs_cine(char *url, size_t cap) {
  if (!url[0]) return;
  cine_www(url, cap);
  if (url[0] == '/') {
    char t[512]; snprintf(t, sizeof t, "https://www.cinemagia.ro%s", url); snprintf(url, cap, "%s", t);
  } else if (!strncmp(url, "//", 2)) {
    char t[512]; snprintf(t, sizeof t, "https:%s", url); snprintf(url, cap, "%s", t);
  }
  cine_www(url, cap);
}

int cine_parse_holders(const char *html, CineTrailer *out, int max) {
  if (!html || !out || max <= 0) return 0;
  int n = 0;
  const char *p = html;
  while (n < max && (p = strstr(p, "trailer_holder"))) {
    const char *blk = p;
    const char *next = strstr(p + 14, "trailer_holder");
    const char *end = next ? next : html + strlen(html);
    /* duration: <div class="duration">MM:SS</div> */
    int mm = 0, ss = 0, haveDur = 0;
    const char *d = strstr(blk, "duration");
    if (d && d < end) {
      const char *gt = strchr(d, '>');
      if (gt && gt < end) { gt = skip_ws(gt + 1); haveDur = parse_mmss(gt, &mm, &ss); }
    }
    char href[512] = "";
    attr_href(blk, end, href, sizeof href);
    if (href[0]) {
      abs_cine(href, sizeof href);
      int dup = 0; for (int i = 0; i < n; i++) if (!strcmp(out[i].page, href)) dup = 1;
      if (!dup) {
        memset(&out[n], 0, sizeof out[n]);
        cpy(out[n].page, sizeof out[n].page, href);
        if (haveDur) { cine_fmt_dur(mm, ss, out[n].dur, sizeof out[n].dur); out[n].sec = mm * 60 + ss; }
        n++;
      }
    }
    p += 14;
  }
  return n;
}

int cine_parse_iframe_id(const char *html, char *out, size_t cap) {
  if (!html || !out || cap < 8) return 0;
  out[0] = 0;
  const char *p = strstr(html, "video.cinemagia.ro/if/");
  if (!p) p = strstr(html, "/if/");
  if (!p) return 0;
  if (!strncmp(p, "video.cinemagia.ro/if/", 22)) p += 22;
  else p += 4;
  size_t n = 0;
  while (p[n] && p[n] != '&' && p[n] != '?' && p[n] != '"' && p[n] != '\'' && p[n] != ' ' && p[n] != '<' && n + 1 < cap) n++;
  if (!n) return 0;
  memcpy(out, p, n); out[n] = 0;
  return 1;
}

static int mp4_score(const char *u) {
  if (strstr(u, "720") || strstr(u, "1080")) return 3;
  if (strstr(u, "360")) return 1;
  return 2; /* non-360p preferred over 360p */
}

int cine_parse_mp4(const char *html, char *hi, size_t hic, char *lo, size_t loc) {
  if (hi && hic) hi[0] = 0; if (lo && loc) lo[0] = 0;
  if (!html) return 0;
  char best[1024] = "", low[1024] = ""; int bestS = -1;
  const char *p = html;
  while ((p = strstr(p, "https://"))) {
    const char *e = p;
    while (*e && *e != '"' && *e != '\'' && *e != ' ' && *e != '<' && *e != '>' && *e != ')' && *e != '\\') e++;
    size_t n = (size_t)(e - p);
    if (n > 12 && n < sizeof best) {
      char u[1024]; memcpy(u, p, n); u[n] = 0;
      if (strstr(u, ".mp4")) {
        int sc = mp4_score(u);
        if (sc > bestS) { bestS = sc; snprintf(best, sizeof best, "%s", u); }
        if (sc == 1 && !low[0]) snprintf(low, sizeof low, "%s", u);
      }
    }
    p += 8;
  }
  if (!best[0]) return 0;
  if (hi && hic) snprintf(hi, hic, "%s", best);
  if (lo && loc) snprintf(lo, loc, "%s", low[0] && strcmp(low, best) ? low : "");
  return 1;
}

/* ---- async jobs: refs keep the job alive until cine_tick delivers ---- */
enum { J_LIST = 1, J_PLAY = 2 };
enum { ST_AC = 1, ST_PAGE, ST_TR, ST_IF, ST_DONE };
typedef struct Job {
  unsigned tok; int refs, cancelled, kind, stage, deliver, finished, retried;
  char title[256], year[16], imdb[24], url[512], page[512];
  CineList list; CineTrailer one;
  CineListCb lcb; CinePlayCb pcb; void *ud;
  unsigned req;
  struct Job *next;
} Job;
static Job *jobs; static unsigned nextTok = 1;
static CineList cached; static int cacheState; /* 0 none, 1 loading, 2 ready */
static unsigned cacheTok;

static void job_unref(Job *j) {
  if (--j->refs > 0) return;
  for (Job **pp = &jobs; *pp; pp = &(*pp)->next) if (*pp == j) { *pp = j->next; break; }
  free(j);
}
static Job *job_of(unsigned tok) { for (Job *j = jobs; j; j = j->next) if (j->tok == tok) return j; return NULL; }

static void c_finish(Job *j) {
  if (j->finished) return;
  j->finished = 1; j->deliver = 1; j->refs++; /* held until cine_tick delivers */
}

static void hdr_ua(char *h, size_t cap) { snprintf(h, cap, "User-Agent: %s", CINE_UA); }

static void urlenc(const char *s, char *out, size_t cap) {
  static const char *hex = "0123456789ABCDEF"; size_t n = 0;
  for (; s && *s && n + 4 < cap; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') out[n++] = (char)c;
    else { out[n++] = '%'; out[n++] = hex[c >> 4]; out[n++] = hex[c & 15]; }
  }
  out[n] = 0;
}

static void get_www(Job *j, const char *url);

static int looks_mobile(const char *body) {
  if (!body) return 0;
  if (strstr(body, "trailer_holder")) return 0;
  return strstr(body, "m.cinemagia.ro") != NULL;
}

static void on_net(int status, const unsigned char *body, size_t len, void *ud) {
  Job *j = ud; j->req = 0;
  if (j->cancelled) { job_unref(j); return; } /* drop this request's ref */
  const char *txt = (status >= 200 && status < 300 && body) ? (const char *)body : "";
  (void)len;
  if (j->kind == J_LIST) {
    if (j->stage == ST_AC) {
      char movie[512] = "";
      if (!cine_parse_autocomplete(txt, j->title, j->year, j->imdb, movie, sizeof movie)) {
        cpy(j->list.err, sizeof j->list.err, status ? "unavailable" : "network"); c_finish(j); job_unref(j); return;
      }
      cpy(j->list.movie, sizeof j->list.movie, movie); cpy(j->url, sizeof j->url, movie);
      j->stage = ST_PAGE; get_www(j, movie); job_unref(j); return;
    }
    if (j->stage == ST_PAGE) {
      if (!j->retried && (!txt[0] || !strstr(txt, "trailer_holder") || looks_mobile(txt))) {
        /* curl may have followed a redirect onto m.; ask the desktop page once more */
        char u[512]; cpy(u, sizeof u, j->url); cine_www(u, sizeof u);
        j->retried = 1; cpy(j->url, sizeof j->url, u); get_www(j, u); job_unref(j); return;
      }
      j->list.n = cine_parse_holders(txt, j->list.t, CINE_MAX);
      /* IMDb mismatch on the movie page: reject only when a different tt is present */
      if (j->imdb[0] && !strncmp(j->imdb, "tt", 2)) {
        const char *got = find_imdb(txt);
        if (got && strncmp(got, j->imdb, strlen(j->imdb))) { j->list.n = 0; cpy(j->list.err, sizeof j->list.err, "imdb"); }
      }
      c_finish(j); job_unref(j); return;
    }
  } else { /* play one trailer */
    if (j->stage == ST_TR) {
      char id[64];
      if (!cine_parse_iframe_id(txt, id, sizeof id)) { cpy(j->list.err, sizeof j->list.err, "iframe"); c_finish(j); job_unref(j); return; }
      snprintf(j->one.iframe, sizeof j->one.iframe, "https://video.cinemagia.ro/if/%s", id);
      j->stage = ST_IF; get_www(j, j->one.iframe); job_unref(j); return;
    }
    if (j->stage == ST_IF) {
      if (!cine_parse_mp4(txt, j->one.mp4, sizeof j->one.mp4, j->one.mp4lo, sizeof j->one.mp4lo))
        cpy(j->list.err, sizeof j->list.err, "mp4");
      c_finish(j); job_unref(j); return;
    }
  }
  c_finish(j); job_unref(j);
}

static void get_www(Job *j, const char *url) {
  char u[768], h[192]; cpy(u, sizeof u, url); cine_www(u, sizeof u); hdr_ua(h, sizeof h);
  j->refs++; j->req = net_get_hdr(u, h, on_net, j);
}

unsigned cine_prefetch(const char *title, const char *year, const char *imdb, CineListCb cb, void *ud) {
  if (!cine_ro()) return 0;
  Job *j = calloc(1, sizeof *j); if (!j) return 0;
  j->tok = nextTok++; j->refs = 1; j->kind = J_LIST; j->stage = ST_AC; j->lcb = cb; j->ud = ud;
  cpy(j->title, sizeof j->title, title); cpy(j->year, sizeof j->year, year); cpy(j->imdb, sizeof j->imdb, imdb);
  j->next = jobs; jobs = j;
  cacheState = 1; cacheTok = j->tok; memset(&cached, 0, sizeof cached);
  char q[256], url[512]; urlenc(title ? title : "", q, sizeof q);
  snprintf(url, sizeof url, "https://www.cinemagia.ro/dispatcher.php?controller=HeaderAutocomplete&q=%s", q);
  get_www(j, url);
  return j->tok;
}

unsigned cine_resolve(const char *pageUrl, CinePlayCb cb, void *ud) {
  Job *j = calloc(1, sizeof *j); if (!j) return 0;
  j->tok = nextTok++; j->refs = 1; j->kind = J_PLAY; j->stage = ST_TR; j->pcb = cb; j->ud = ud;
  cpy(j->page, sizeof j->page, pageUrl); cine_www(j->page, sizeof j->page);
  cpy(j->one.page, sizeof j->one.page, j->page);
  j->next = jobs; jobs = j;
  get_www(j, j->page);
  return j->tok;
}

void cine_cancel(unsigned tok) {
  Job *j = job_of(tok); if (!j || j->cancelled) return;
  j->cancelled = 1; j->lcb = NULL; j->pcb = NULL;
  if (j->req) { net_cancel(j->req); j->req = 0; }
  if (cacheTok == tok) { cacheTok = 0; cacheState = 0; }
  job_unref(j); /* drop the owner; an in-flight request or the tick hold still keeps the job */
}

void cine_tick(void) {
  for (Job *j = jobs; j; ) {
    Job *nx = j->next;
    if (j->deliver) {
      int cancelled = j->cancelled;
      j->deliver = 0;
      if (!cancelled) {
        if (j->kind == J_LIST) {
          cached = j->list; cacheState = 2; cacheTok = 0;
          if (j->lcb) j->lcb(&j->list, j->ud);
        } else if (j->pcb) {
          j->pcb(j->one.mp4[0] ? &j->one : NULL, j->one.mp4[0] ? NULL : (j->list.err[0] ? j->list.err : "unavailable"), j->ud);
        }
      }
      job_unref(j); /* drop the finish hold */
      if (!cancelled) job_unref(j); /* drop the owner; cancel already did */
    }
    j = nx;
  }
}

int cine_list_count(void) { return cacheState == 2 ? cached.n : (cacheState == 1 ? -1 : -1); }
int cine_list_ready(void) { return cacheState == 2; }
const CineList *cine_list_cached(void) { return cacheState == 2 ? &cached : NULL; }
