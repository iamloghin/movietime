#include "core/cinemagia.h"
#include "core/i18n.h"
#include "core/net.h"
#include "core/json.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

static unsigned nextTok = 1;
static CineList cache;
static char cacheKey[192];

typedef struct Job Job;
struct Job {
  Job *next;
  unsigned tok;
  int refs, cancelled, deliver, sent, kind; /* 1 list, 2 play, 3 test */
  CineListCb lcb; CinePlayCb pcb; void *ud;
  CineList list; CinePlay play;
  char title[256], year[16], imdb[24], page[512], trUrl[512], ifUrl[256];
  unsigned req;
  int step;
};
static Job *jobs;

static void job_unref(Job *j) {
  if (--j->refs > 0) return;
  Job **p = &jobs; while (*p && *p != j) p = &(*p)->next; if (*p) *p = j->next;
  free(j);
}
static Job *job_of(unsigned tok) { for (Job *j = jobs; j; j = j->next) if (j->tok == tok) return j; return NULL; }

int cine_ro(void) { const char *l = i18n_lang(); return l && !strcmp(l, "ro"); }

void cine_www(const char *in, char *out, size_t cap) {
  char tmp[1024];
  if (!in) { out[0] = 0; return; }
  snprintf(tmp, sizeof tmp, "%s", in); /* in and out may be the same buffer */
  const char *p = tmp;
  if (!strncmp(p, "https://m.cinemagia.ro", 22)) { snprintf(out, cap, "https://www.cinemagia.ro%s", p + 22); return; }
  if (!strncmp(p, "http://m.cinemagia.ro", 21)) { snprintf(out, cap, "https://www.cinemagia.ro%s", p + 21); return; }
  if (!strncmp(p, "http://www.cinemagia.ro", 23)) { snprintf(out, cap, "https://www.cinemagia.ro%s", p + 23); return; }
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
  char *q = strstr(url, "?&q="); if (!q) q = strstr(url, "?q="); if (!q) q = strchr(url, '?');
  if (q) *q = 0;
}

void cine_fmt_dur(int mm, int ss, char *out, size_t cap) {
  if (mm < 0) mm = 0; if (ss < 0) ss = 0;
  if (mm > 0 && ss > 0) snprintf(out, cap, "%dm%ds", mm, ss);
  else if (mm > 0) snprintf(out, cap, "%dm", mm);
  else if (ss > 0) snprintf(out, cap, "%ds", ss);
  else snprintf(out, cap, "%s", "");
}

int cine_parse_dur(const char *mmss, int *sec, char *fmt, size_t cap) {
  int m = 0, s = 0; if (!mmss || sscanf(mmss, "%d:%d", &m, &s) != 2) { if (sec) *sec = 0; if (fmt) fmt[0] = 0; return 0; }
  if (sec) *sec = m * 60 + s; if (fmt) cine_fmt_dur(m, s, fmt, cap); return 1;
}

int cine_year_of(const char *s, char *out, size_t cap) {
  out[0] = 0; if (!s) return 0;
  for (const char *p = s; *p; p++) if (p[0] >= '1' && p[0] <= '2' && p[1] >= '0' && p[1] <= '9' && p[2] >= '0' && p[2] <= '9' && p[3] >= '0' && p[3] <= '9'
      && (p == s || p[-1] < '0' || p[-1] > '9') && (p[4] < '0' || p[4] > '9')) {
    snprintf(out, cap, "%.4s", p); return 1; }
  return 0;
}

static void fold(const char *in, char *out, size_t cap) {
  size_t o = 0; int sp = 1;
  for (; in && *in && o + 1 < cap; in++) {
    unsigned char c = (unsigned char)*in;
    if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) { out[o++] = (char)c; sp = 0; }
    else if (!sp) { out[o++] = ' '; sp = 1; }
  }
  while (o && out[o - 1] == ' ') o--;
  out[o] = 0;
}
static int title_eq(const char *a, const char *b) {
  char x[256], y[256]; fold(a, x, sizeof x); fold(b, y, sizeof y);
  if (!x[0] || !y[0]) return 0;
  if (!strcmp(x, y)) return 1;
  return strstr(x, y) || strstr(y, x);
}

static const char *find_ci(const char *h, const char *n) {
  size_t m = strlen(n); if (!h || !m) return NULL;
  for (; *h; h++) { size_t i = 0; while (i < m && h[i] && tolower((unsigned char)h[i]) == tolower((unsigned char)n[i])) i++; if (i == m) return h; }
  return NULL;
}

int cine_parse_autocomplete(const char *json, const char *title, const char *year, const char *imdb,
                            char *page, size_t cap) {
  (void)imdb; page[0] = 0; if (!json) return 0;
  cJSON *root = cJSON_Parse(json); if (!root) return 0;
  const cJSON *arr = cJSON_GetObjectItemCaseSensitive(root, "result");
  if (!cJSON_IsArray(arr)) { cJSON_Delete(root); return 0; }
  char wantY[8]; cine_year_of(year, wantY, sizeof wantY);
  const cJSON *best = NULL; int bestScore = -1;
  const cJSON *e;
  cJSON_ArrayForEach(e, arr) {
    const char *t1 = js_str(e, "title_1", js_str(e, "title", ""));
    const char *t2 = js_str(e, "title_2", "");
    if (!title_eq(t1, title) && !title_eq(t2, title)) continue;
    char yb[16] = ""; const cJSON *yv = cJSON_GetObjectItemCaseSensitive(e, "year");
    if (cJSON_IsNumber(yv)) snprintf(yb, sizeof yb, "%d", (int)yv->valuedouble);
    else if (cJSON_IsString(yv) && yv->valuestring) cine_year_of(yv->valuestring, yb, sizeof yb);
    int score = 1;
    if (wantY[0] && yb[0]) { if (strcmp(wantY, yb)) continue; score += 2; }
    else if (wantY[0] && !yb[0]) score += 0; /* missing year: still acceptable */
    if (score > bestScore) { bestScore = score; best = e; }
  }
  int ok = 0;
  if (best) {
    const char *u = js_str(best, "url", "");
    snprintf(page, cap, "%s", u); cine_unescape_url(page); cine_www(page, page, cap); ok = page[0] != 0;
  }
  cJSON_Delete(root); return ok;
}

int cine_page_imdb_ok(const char *html, const char *imdb) {
  if (!imdb || strncmp(imdb, "tt", 2) || !html) return 1;
  const char *p = html; int saw = 0;
  while ((p = strstr(p, "tt"))) {
    if (p[2] >= '0' && p[2] <= '9') {
      char id[24]; int n = 2; id[0] = 't'; id[1] = 't';
      while (n < 20 && p[n] >= '0' && p[n] <= '9') { id[n] = p[n]; n++; } id[n] = 0;
      if (n >= 7) { saw = 1; if (!strcmp(id, imdb)) return 1; }
    }
    p += 2;
  }
  return saw ? 0 : 1; /* no IMDb link yet: accept */
}

static void abs_cine(const char *href, char *out, size_t cap) {
  char tmp[512]; snprintf(tmp, sizeof tmp, "%s", href ? href : "");
  cine_unescape_url(tmp);
  /* wayback prefix */
  const char *w = strstr(tmp, "https://www.cinemagia.ro/"); if (!w) w = strstr(tmp, "http://www.cinemagia.ro/");
  if (!w) w = strstr(tmp, "https://m.cinemagia.ro/"); if (!w) w = strstr(tmp, "/trailer/");
  if (w && w[0] == '/') snprintf(out, cap, "https://www.cinemagia.ro%s", w);
  else if (w) cine_www(w, out, cap);
  else cine_www(tmp, out, cap);
  char *q = strchr(out, '"'); if (q) *q = 0;
}

int cine_parse_holders(const char *html, CineTrailer *out, int max) {
  int n = 0; if (!html || !out || max <= 0) return 0;
  const char *p = html;
  while (n < max && (p = find_ci(p, "trailer_holder"))) {
    const char *end = find_ci(p + 14, "trailer_holder");
    const char *href = NULL, *dur = NULL;
    const char *a = find_ci(p, "href=\"");
    if (a && (!end || a < end)) {
      a += 6; const char *tr = strstr(a, "/trailer/");
      if (tr && (!end || tr < end) && strstr(tr, "/trailer/") == tr) href = a;
      else {
        /* href may be absolute */
        const char *h2 = a; if (strstr(h2, "/trailer/") && (!end || strstr(h2, "/trailer/") < end)) href = a;
      }
    }
    const char *d = find_ci(p, "class=\"duration\">");
    if (d && (!end || d < end)) dur = d + 17;
    if (href) {
      char url[512]; abs_cine(href, url, sizeof url);
      char *cut = strstr(url, "/trailer/");
      if (cut) {
        /* keep through the slug */
        char *e = cut + 9; while (*e && *e != '"' && *e != '\'' && *e != ' ' && *e != '?' && *e != '#') e++;
        /* drop trailing slash */
        char save = *e; *e = 0;
        int dup = 0; for (int i = 0; i < n; i++) if (!strcmp(out[i].url, url) || (cut && strstr(out[i].url, cut))) dup = 1;
        /* rebuild canonical */
        char canon[512]; snprintf(canon, sizeof canon, "https://www.cinemagia.ro%s", cut);
        *e = save;
        size_t cl = strlen(canon); if (cl && canon[cl - 1] == '/') canon[cl - 1] = 0; /* Cinemagia hrefs end with / */
        dup = 0; for (int i = 0; i < n; i++) if (!strcmp(out[i].url, canon)) dup = 1;
        if (!dup && strstr(canon, "/trailer/") && canon[strlen(canon) - 1] != '/') {
          snprintf(out[n].url, sizeof out[n].url, "%s", canon);
          out[n].dur[0] = 0; out[n].sec = 0;
          if (dur) { char mmss[16]; snprintf(mmss, sizeof mmss, "%.8s", dur); cine_parse_dur(mmss, &out[n].sec, out[n].dur, sizeof out[n].dur); }
          n++;
        }
      }
    }
    p += 14;
  }
  return n;
}

int cine_parse_iframe_id(const char *html, char *id, size_t cap) {
  id[0] = 0; if (!html) return 0;
  const char *p = strstr(html, "video.cinemagia.ro/if/");
  if (!p) p = strstr(html, "/if/");
  if (!p) return 0;
  p = strstr(p, "/if/"); if (!p) return 0; p += 4;
  size_t n = 0; while (p[n] && p[n] != '&' && p[n] != '?' && p[n] != '"' && p[n] != '\'' && p[n] != ' ' && p[n] != '<' && n + 1 < cap) { id[n] = p[n]; n++; }
  id[n] = 0; return n > 0;
}

static int mp4_score(const char *u) {
  if (strstr(u, "720") || strstr(u, "1080")) return 3;
  if (strstr(u, "360")) return 1;
  return 2; /* non-360 */
}

int cine_parse_mp4(const char *html, char *best, size_t bcap, char *alt, size_t acap) {
  best[0] = 0; if (alt) alt[0] = 0; if (!html) return 0;
  const char *p = html; int bestS = -1; char fallback[2048] = "";
  while ((p = strstr(p, "https://"))) {
    const char *e = p; while (*e && *e != '"' && *e != '\'' && *e != ' ' && *e != '<' && *e != '\\') e++;
    size_t n = (size_t)(e - p); if (n > 8 && n < 2000) {
      char u[2048]; memcpy(u, p, n); u[n] = 0;
      char *amp = strstr(u, "&amp;"); (void)amp;
      if (strstr(u, ".mp4")) {
        int sc = mp4_score(u);
        if (sc > bestS) { if (best[0] && bestS == 1) snprintf(fallback, sizeof fallback, "%s", best); snprintf(best, bcap, "%s", u); bestS = sc; }
        else if (sc == 1 && !fallback[0]) snprintf(fallback, sizeof fallback, "%s", u);
        else if (sc < bestS && sc == 1) snprintf(fallback, sizeof fallback, "%s", u);
      }
    }
    p += 8;
  }
  if (alt && fallback[0] && strcmp(fallback, best)) snprintf(alt, acap, "%s", fallback);
  else if (alt && bestS == 1) { /* only 360 */ }
  return best[0] != 0;
}

/* ---- jobs ---- */
static void c_finish_list(Job *j) {
  j->deliver = 1; j->sent = 1; j->refs++; /* held until cine_tick delivers */
}
static void c_finish_play(Job *j) { j->deliver = 1; j->sent = 1; j->refs++; }

static void on_list_page(int status, const unsigned char *body, size_t len, void *ud);
static void on_auto(int status, const unsigned char *body, size_t len, void *ud);
static void on_tr_page(int status, const unsigned char *body, size_t len, void *ud);
static void on_iframe(int status, const unsigned char *body, size_t len, void *ud);

static unsigned cine_get(const char *url, NetCb cb, void *ud) {
  char www[1024]; cine_www(url, www, sizeof www);
  char hdr[256]; snprintf(hdr, sizeof hdr, "User-Agent: %s\nAccept: text/html,application/json;q=0.9,*/*;q=0.8", CINE_UA);
  return net_get_hdr(www, hdr, cb, ud);
}

static void on_auto(int status, const unsigned char *body, size_t len, void *ud) {
  Job *j = ud; j->req = 0; if (j->cancelled) { job_unref(j); return; }
  if (status < 200 || status >= 300 || !body || !cine_parse_autocomplete((const char *)body, j->title, j->year, j->imdb, j->page, sizeof j->page)) {
    snprintf(j->list.err, sizeof j->list.err, "unavailable"); c_finish_list(j); job_unref(j); return;
  }
  j->step = 2; j->req = cine_get(j->page, on_list_page, j);
  if (!j->req) { snprintf(j->list.err, sizeof j->list.err, "unavailable"); c_finish_list(j); job_unref(j); }
}
static void on_list_page(int status, const unsigned char *body, size_t len, void *ud) {
  Job *j = ud; j->req = 0; if (j->cancelled) { job_unref(j); return; }
  (void)len;
  if (status < 200 || status >= 300 || !body) { snprintf(j->list.err, sizeof j->list.err, "unavailable"); c_finish_list(j); job_unref(j); return; }
  if (!cine_page_imdb_ok((const char *)body, j->imdb)) { snprintf(j->list.err, sizeof j->list.err, "mismatch"); c_finish_list(j); job_unref(j); return; }
  j->list.n = cine_parse_holders((const char *)body, j->list.t, CINE_MAX);
  snprintf(j->list.page, sizeof j->list.page, "%s", j->page);
  /* mobile page without holders: retry desktop once */
  if (!j->list.n && !strstr((const char *)body, "trailer_holder") && j->step == 2) {
    j->step = 3; char www[512]; cine_www(j->page, www, sizeof www); j->req = cine_get(www, on_list_page, j);
    if (j->req) return;
  }
  c_finish_list(j); job_unref(j);
}
static void on_tr_page(int status, const unsigned char *body, size_t len, void *ud) {
  Job *j = ud; j->req = 0; if (j->cancelled) { job_unref(j); return; }
  (void)len; char id[64];
  if (status < 200 || status >= 300 || !body || !cine_parse_iframe_id((const char *)body, id, sizeof id)) {
    snprintf(j->play.err, sizeof j->play.err, "unavailable"); c_finish_play(j); job_unref(j); return;
  }
  snprintf(j->ifUrl, sizeof j->ifUrl, "https://video.cinemagia.ro/if/%s", id);
  j->req = cine_get(j->ifUrl, on_iframe, j);
  if (!j->req) { snprintf(j->play.err, sizeof j->play.err, "unavailable"); c_finish_play(j); job_unref(j); }
}
static void on_iframe(int status, const unsigned char *body, size_t len, void *ud) {
  Job *j = ud; j->req = 0; if (j->cancelled) { job_unref(j); return; }
  (void)len;
  if (status < 200 || status >= 300 || !body || !cine_parse_mp4((const char *)body, j->play.url, sizeof j->play.url, j->play.alt, sizeof j->play.alt)) {
    snprintf(j->play.err, sizeof j->play.err, "unavailable"); c_finish_play(j); job_unref(j); return;
  }
  c_finish_play(j); job_unref(j);
}

static void key_of(const char *title, const char *year, const char *imdb, char *out, size_t cap) {
  snprintf(out, cap, "%s|%s|%s", title ? title : "", year ? year : "", imdb ? imdb : "");
}

unsigned cine_prefetch(const char *title, const char *year, const char *imdb, CineListCb cb, void *ud) {
  if (!cine_ro() || !title || !*title) {
    if (cb) { CineList z; memset(&z, 0, sizeof z); snprintf(z.err, sizeof z.err, "unavailable"); cb(&z, ud); }
    return 0;
  }
  Job *j = calloc(1, sizeof *j); if (!j) return 0;
  j->tok = nextTok++; j->refs = 1; j->kind = 1; j->lcb = cb; j->ud = ud;
  snprintf(j->title, sizeof j->title, "%s", title);
  cine_year_of(year, j->year, sizeof j->year); if (!j->year[0] && year) snprintf(j->year, sizeof j->year, "%s", year);
  snprintf(j->imdb, sizeof j->imdb, "%s", imdb ? imdb : "");
  j->next = jobs; jobs = j;
  char q[512]; /* url-encode title roughly */
  size_t o = 0; const char *base = "https://www.cinemagia.ro/dispatcher.php?controller=HeaderAutocomplete&q=";
  snprintf(q, sizeof q, "%s", base); o = strlen(q);
  for (const unsigned char *p = (const unsigned char *)title; *p && o + 4 < sizeof q; p++) {
    if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' || *p == '.' || *p == '~') q[o++] = (char)*p;
    else if (*p == ' ') q[o++] = '+';
    else { snprintf(q + o, sizeof q - o, "%%%02X", *p); o += 3; }
  }
  q[o] = 0;
  j->req = cine_get(q, on_auto, j);
  if (!j->req) { snprintf(j->list.err, sizeof j->list.err, "unavailable"); c_finish_list(j); }
  return j->tok;
}

unsigned cine_resolve(const char *trailerUrl, CinePlayCb cb, void *ud) {
  Job *j = calloc(1, sizeof *j); if (!j) return 0;
  j->tok = nextTok++; j->refs = 1; j->kind = 2; j->pcb = cb; j->ud = ud;
  snprintf(j->trUrl, sizeof j->trUrl, "%s", trailerUrl ? trailerUrl : "");
  j->next = jobs; jobs = j;
  char www[512]; cine_www(j->trUrl, www, sizeof www);
  j->req = cine_get(www, on_tr_page, j);
  if (!j->req) { snprintf(j->play.err, sizeof j->play.err, "unavailable"); c_finish_play(j); }
  return j->tok;
}

void cine_cancel(unsigned tok) {
  Job *j = job_of(tok); if (!j) return; j->cancelled = 1; if (j->req) { net_cancel(j->req); j->req = 0; }
}

void cine_tick(void) {
  for (Job *j = jobs, *n; j; j = n) {
    j->refs++;
    if (j->deliver) {
      j->deliver = 0;
      if (!j->cancelled) {
        if (j->kind == 1 && j->lcb) {
          if (!j->list.err[0]) { cache = j->list; key_of(j->title, j->year, j->imdb, cacheKey, sizeof cacheKey); }
          j->lcb(&j->list, j->ud);
        } else if (j->kind == 2 && j->pcb) j->pcb(&j->play, j->ud);
      }
      j->refs--; /* the ref c_finish took */
      if (!j->req) j->refs--; /* start ref: the job is done once the tick delivered */
    }
    n = j->next; job_unref(j);
  }
}

int cine_cached(const char *title, const char *year, const char *imdb, CineList *out) {
  char k[192]; key_of(title, year, imdb, k, sizeof k);
  if (!cacheKey[0] || strcmp(cacheKey, k)) return 0;
  if (out) *out = cache; return 1;
}
void cine_forget(void) { cacheKey[0] = 0; memset(&cache, 0, sizeof cache); }

unsigned cine_test_hold(void) {
  Job *j = calloc(1, sizeof *j); j->tok = nextTok++; j->refs = 1; j->kind = 3; j->next = jobs; jobs = j; return j->tok;
}
void cine_test_finish(unsigned tok) { Job *j = job_of(tok); if (!j) return; j->deliver = 1; j->sent = 1; j->refs++; }
int cine_test_refs(unsigned tok) { Job *j = job_of(tok); return j ? j->refs : 0; }
int cine_test_delivered(unsigned tok) { Job *j = job_of(tok); return j ? j->sent && !j->deliver : 1; }
