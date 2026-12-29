#include "core/cinemagia.h"
#include "core/json.h"
#include "core/net.h"
#include "core/i18n.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>

/* Desktop Chrome: a mobile UA makes www.cinemagia.ro redirect to m.cinemagia.ro, whose HTML has no trailer_holder. */
#define CINE_UA "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/124.0.0.0 Safari/537.36"
#define CINE_HDR "User-Agent: " CINE_UA "\nAccept: text/html,application/xhtml+xml,application/json;q=0.9,*/*;q=0.8\nAccept-Language: ro-RO,ro;q=0.9,en-US;q=0.8,en;q=0.7\nReferer: https://www.cinemagia.ro/"

static void cpy(char *d, size_t cap, const char *s) { snprintf(d, cap, "%s", s ? s : ""); }
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

int cine_lang_wants(const char *lang) { return lang && !strcmp(lang, "ro"); }
int cine_wanted(void) { return cine_lang_wants(i18n_lang()); }
int cine_choose(int cineOk, int classicOk) { return cineOk ? 1 : classicOk ? 2 : 0; }

/* ---- text helpers --------------------------------------------------------------------------- */
/* fold a title for comparison: ASCII lowercase, Romanian diacritics to base letters, punctuation dropped */
static void fold(const char *s, char *o, size_t cap) {
  size_t n = 0; int sp = 1;
  for (; s && *s && n + 1 < cap; ) {
    unsigned char c = (unsigned char)*s;
    if (c < 0x80) {
      s++;
      if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) { o[n++] = (char)c; sp = 0; }
      else if (c >= 'A' && c <= 'Z') { o[n++] = (char)(c + 32); sp = 0; }
      else if (!sp) { o[n++] = ' '; sp = 1; }
      continue;
    }
    /* UTF-8: map the Romanian letters, skip the rest as a separator */
    unsigned cp = 0; int len = 0;
    if ((c & 0xe0) == 0xc0) { cp = c & 0x1f; len = 2; }
    else if ((c & 0xf0) == 0xe0) { cp = c & 0x0f; len = 3; }
    else { s++; continue; }
    int ok = 1; for (int i = 1; i < len; i++) { if (((unsigned char)s[i] & 0xc0) != 0x80) { ok = 0; break; } cp = (cp << 6) | ((unsigned char)s[i] & 0x3f); }
    s += ok ? len : 1; if (!ok) continue;
    char b = 0;
    if (cp == 0x103 || cp == 0x102) b = 'a';          /* ă Ă */
    else if (cp == 0xe2 || cp == 0xc2) b = 'a';       /* â Â */
    else if (cp == 0xee || cp == 0xce) b = 'i';       /* î Î */
    else if (cp == 0x219 || cp == 0x218 || cp == 0x15f || cp == 0x15e) b = 's'; /* ș Ș ş Ş */
    else if (cp == 0x21b || cp == 0x21a || cp == 0x163 || cp == 0x162) b = 't'; /* ț Ț ţ Ţ */
    if (b) { o[n++] = b; sp = 0; }
    else if (!sp) { o[n++] = ' '; sp = 1; }
  }
  while (n && o[n - 1] == ' ') n--;
  o[n] = 0;
}
static void urlenc(const char *s, char *out, size_t cap) {
  size_t o = 0;
  for (; *s && o + 4 < cap; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') out[o++] = (char)c;
    else o += (size_t)snprintf(out + o, cap - o, "%%%02X", c);
  }
  out[o] = 0;
}
static void strip_query(char *url) { char *q = strchr(url, '?'); if (q) *q = 0; char *h = strchr(url, '#'); if (h) *h = 0; }
static void unescape_slashes(char *url) {
  char *w = url;
  for (char *r = url; r && *r; ) {
    if (r[0] == '\\' && r[1] == '/') { *w++ = '/'; r += 2; }
    else *w++ = *r++;
  }
  if (url) *w = 0;
}
static void canon_movie_url(char *url, size_t cap) {
  unescape_slashes(url);
  strip_query(url);
  if (!strncmp(url, "https://m.cinemagia.ro/", 23) || !strncmp(url, "http://m.cinemagia.ro/", 22)) {
    char tmp[512]; const char *path = strstr(url, ".ro/");
    snprintf(tmp, sizeof tmp, "https://www.cinemagia.ro%s", path ? path + 3 : "/");
    cpy(url, cap, tmp);
  } else if (!strncmp(url, "//m.cinemagia.ro/", 17)) {
    char tmp[512]; snprintf(tmp, sizeof tmp, "https://www.cinemagia.ro%s", url + 16);
    cpy(url, cap, tmp);
  }
}
static void html_amp(char *s) {
  char *w = s;
  for (char *r = s; *r; ) {
    if (!strncmp(r, "&amp;", 5)) { *w++ = '&'; r += 5; }
    else *w++ = *r++;
  }
  *w = 0;
}
static int year_of(const cJSON *it) {
  const cJSON *y = cJSON_GetObjectItemCaseSensitive(it, "year");
  if (cJSON_IsNumber(y)) return (int)y->valuedouble;
  if (cJSON_IsString(y) && y->valuestring) return atoi(y->valuestring);
  return 0;
}
static int title_score(const char *want, const char *a, const char *b) {
  char fw[200], fa[200], fb[200]; fold(want, fw, sizeof fw); fold(a, fa, sizeof fa); fold(b, fb, sizeof fb);
  if (!fw[0]) return 0;
  if ((fa[0] && !strcmp(fw, fa)) || (fb[0] && !strcmp(fw, fb))) return 100;
  /* a contained title still counts when the years will decide (Dune vs Dune: Part Two stays apart: fold keeps the words) */
  if (fa[0] && (strstr(fa, fw) || strstr(fw, fa))) return 40;
  if (fb[0] && (strstr(fb, fw) || strstr(fw, fb))) return 40;
  return 0;
}

int cine_match_search_n(const char *json, const char *title, int year, char urls[][512], int max) {
  if (!json || !title || !urls || max <= 0) return 0;
  cJSON *j = cJSON_Parse(json); if (!j) return 0;
  const cJSON *arr = js_arr(j, "result"); if (!arr) { cJSON_Delete(j); return 0; }
  typedef struct { int sc; char url[512]; } Hit;
  Hit hit[12]; int nh = 0;
  const cJSON *it;
  cJSON_ArrayForEach(it, arr) {
    const char *u = js_str(it, "url", ""); if (!strstr(u, "/filme/")) continue;
    int sc = title_score(title, js_str(it, "title_1", ""), js_str(it, "title_2", ""));
    if (sc < 40) continue;
    int y = year_of(it);
    if (year > 0 && y > 0) {
      int d = y - year; if (d < 0) d = -d;
      if (d == 0) sc += 30; else if (d == 1) sc += 10; else continue;
    } /* year missing on either side: the title match still stands */
    if (nh < 12) { hit[nh].sc = sc; cpy(hit[nh].url, sizeof hit[nh].url, u); canon_movie_url(hit[nh].url, sizeof hit[nh].url); nh++; }
  }
  for (int i = 1; i < nh; i++) { Hit x = hit[i]; int k = i - 1; while (k >= 0 && hit[k].sc < x.sc) { hit[k + 1] = hit[k]; k--; } hit[k + 1] = x; }
  int n = 0;
  for (int i = 0; i < nh && n < max; i++) {
    int dup = 0; for (int k = 0; k < n; k++) if (!strcmp(urls[k], hit[i].url)) dup = 1;
    if (!dup) cpy(urls[n++], 512, hit[i].url);
  }
  cJSON_Delete(j); return n;
}
int cine_match_search(const char *json, const char *title, int year, char *url, size_t cap) {
  char urls[1][512]; int n = cine_match_search_n(json, title, year, urls, 1);
  if (!n) { if (url && cap) url[0] = 0; return 0; }
  cpy(url, cap, urls[0]); return 1;
}

int cine_page_imdb(const char *html, char *out, size_t cap) {
  if (out && cap) out[0] = 0; if (!html || !out || cap < 4) return 0;
  const char *p = html;
  while ((p = strstr(p, "imdb.com/title/tt"))) {
    p += strlen("imdb.com/title/");
    if (p[0] == 't' && p[1] == 't') {
      size_t n = 2; while (p[n] >= '0' && p[n] <= '9') n++;
      if (n >= 7 && n < cap) { memcpy(out, p, n); out[n] = 0; return 1; }
    }
  }
  /* bare tt id next to an IMDb label */
  p = html;
  while ((p = strstr(p, "tt"))) {
    if ((p == html || !isalnum((unsigned char)p[-1])) && p[2] >= '0' && p[2] <= '9') {
      size_t n = 2; while (p[n] >= '0' && p[n] <= '9') n++;
      if (n >= 7 && n <= 12 && n < cap && (p[n] == '/' || p[n] == '"' || p[n] == '\'' || p[n] == '<' || p[n] == ' ' || p[n] == 0)) {
        memcpy(out, p, n); out[n] = 0; return 1;
      }
    }
    p += 2;
  }
  return 0;
}
int cine_imdb_matches(const char *html, const char *want) {
  if (!want || !want[0]) return 1;
  char got[24]; if (!cine_page_imdb(html, got, sizeof got)) return 1; /* upcoming pages can lack an IMDb link: the title match already chose this page */
  return !strcmp(got, want);
}

static int parse_dur(const char *s) {
  int a = 0, b = 0, c = 0; if (!s) return 0;
  if (sscanf(s, "%d:%d:%d", &a, &b, &c) == 3) return a * 3600 + b * 60 + c;
  if (sscanf(s, "%d:%d", &a, &b) == 2) return a * 60 + b;
  return 0;
}
static int listing_trailer(const char *url) {
  return strstr(url, "/trailer/filme-noi") || strstr(url, "/trailer/ultimele-adaugate") || strstr(url, "/trailer/?") || !strstr(url, "/trailer/");
}
/* trailing -<digits> before the final slash: clayface-44875 -> 44875 */
static int trailer_num_id(const char *url) {
  if (!url) return 0;
  const char *end = url + strlen(url);
  while (end > url && (end[-1] == '/' || end[-1] == '?' || end[-1] == '#')) end--;
  const char *p = end;
  while (p > url && p[-1] >= '0' && p[-1] <= '9') p--;
  if (p == end || p == url || p[-1] != '-') return 0;
  return atoi(p);
}
static int grab_href(const char *blk, char *url, size_t cap) {
  const char *h = strstr(blk, "href=\""); if (!h) h = strstr(blk, "href='"); if (!h) return 0;
  char q = h[5]; h += 6; const char *e = strchr(h, q); if (!e) return 0;
  size_t n = (size_t)(e - h); if (n >= cap) n = cap - 1; memcpy(url, h, n); url[n] = 0; html_amp(url);
  /* Wayback rewrites: keep the original cinemagia address */
  const char *live = strstr(url, "https://www.cinemagia.ro/"); if (live && live != url) memmove(url, live, strlen(live) + 1);
  live = strstr(url, "http://www.cinemagia.ro/"); if (live && live != url) memmove(url, live, strlen(live) + 1);
  return url[0] != 0;
}
static void abs_trailer_url(char *url, size_t cap) {
  if (!url || url[0] != '/') return;
  char tmp[512]; snprintf(tmp, sizeof tmp, "https://www.cinemagia.ro%s", url); cpy(url, cap, tmp);
}
static int holder_clip(const char *html, const char *p, char *href, size_t hcap, int *dur, char *name, size_t ncap) {
  const char *next = strstr(p + 14, "trailer_holder");
  const char *end = next ? next : p + 1200;
  char blk[1400]; size_t n = (size_t)(end - p); if (n >= sizeof blk) n = sizeof blk - 1; memcpy(blk, p, n); blk[n] = 0;
  if (!grab_href(blk, href, hcap) || listing_trailer(href)) return 0;
  abs_trailer_url(href, hcap);
  if (dur) {
    *dur = 0; const char *d = strstr(blk, "class=\"duration\""); if (!d) d = strstr(blk, "class='duration'");
    if (d) { const char *gt = strchr(d, '>'); if (gt) *dur = parse_dur(gt + 1); }
  }
  if (name && ncap) {
    name[0] = 0; const char *t = strstr(blk, "title=\""); if (t) { t += 7; const char *te = strchr(t, '"'); if (te) { size_t ln = (size_t)(te - t); if (ln >= ncap) ln = ncap - 1; memcpy(name, t, ln); name[ln] = 0; } }
  }
  (void)html;
  return 1;
}
int cine_list_trailers(const char *html, CineClip *out, int max) {
  if (!html || !out || max <= 0) return 0;
  int n = 0; const char *p = html;
  while (n < max && (p = strstr(p, "trailer_holder"))) {
    char href[512] = ""; int dur = 0;
    if (holder_clip(html, p, href, sizeof href, &dur, NULL, 0)) {
      int dup = 0; for (int i = 0; i < n; i++) if (!strcmp(out[i].url, href)) dup = 1;
      if (!dup) { cpy(out[n].url, sizeof out[n].url, href); out[n].duration = dur; n++; }
    }
    p += 14;
  }
  return n;
}
void cine_format_dur(int seconds, char *out, size_t cap) {
  if (!out || !cap) return; out[0] = 0; if (seconds <= 0) return;
  int h = seconds / 3600, m = (seconds / 60) % 60, s = seconds % 60;
  if (h > 0) {
    if (s) snprintf(out, cap, "%dh%02dm%02ds", h, m, s);
    else if (m) snprintf(out, cap, "%dh%02dm", h, m);
    else snprintf(out, cap, "%dh", h);
  } else if (m > 0 && s > 0) snprintf(out, cap, "%dm%02ds", m, s);
  else if (m > 0) snprintf(out, cap, "%dm", m);
  else snprintf(out, cap, "%ds", s);
}
int cine_pick_trailer(const char *html, char *url, size_t cap, int *duration, char *name, size_t ncap) {
  if (url && cap) url[0] = 0; if (duration) *duration = 0; if (name && ncap) name[0] = 0;
  if (!html || !url || cap < 8) return 0;
  char first[512] = "", firstName[128] = "", best[512] = "", bestName[128] = "";
  int firstDur = 0, bestDur = 0, bestId = 0;
  const char *p = html;
  while ((p = strstr(p, "trailer_holder"))) {
    char href[512] = "", nm[128] = ""; int dur = 0;
    if (!holder_clip(html, p, href, sizeof href, &dur, nm, sizeof nm)) { p += 14; continue; }
    if (!first[0]) { cpy(first, sizeof first, href); firstDur = dur; cpy(firstName, sizeof firstName, nm); }
    int id = trailer_num_id(href);
    if (id > bestId) { bestId = id; cpy(best, sizeof best, href); bestDur = dur; cpy(bestName, sizeof bestName, nm); }
    p += 14;
  }
  if (bestId > 0) { cpy(url, cap, best); if (duration) *duration = bestDur; if (name && ncap) cpy(name, ncap, bestName[0] ? bestName : "Trailer"); return 1; }
  if (first[0]) { cpy(url, cap, first); if (duration) *duration = firstDur; if (name && ncap) cpy(name, ncap, firstName[0] ? firstName : "Trailer"); return 1; }
  return 0;
}

int cine_iframe_url(const char *html, char *url, size_t cap) {
  if (url && cap) url[0] = 0; if (!html || !url || cap < 16) return 0;
  const char *p = strstr(html, "https://video.cinemagia.ro/if/");
  if (!p) p = strstr(html, "http://video.cinemagia.ro/if/");
  if (!p) p = strstr(html, "//video.cinemagia.ro/if/");
  if (!p) return 0;
  if (p[0] == '/') { /* protocol-relative */
    snprintf(url, cap, "https:%s", p);
  } else cpy(url, cap, p);
  /* cut at the first quote, space or tag */
  for (char *e = url; *e; e++) if (*e == '"' || *e == '\'' || *e == ' ' || *e == '<' || *e == '>') { *e = 0; break; }
  html_amp(url);
  const char *live = strstr(url, "https://video.cinemagia.ro/if/"); if (live && live != url) memmove(url, live, strlen(live) + 1);
  /* /if/1rhacang3m&_ref=1&... : the player address is the id alone */
  char *id = strstr(url, "/if/");
  if (id) { id += 4; for (char *e = id; *e; e++) if (*e == '&' || *e == '?') { *e = 0; break; } }
  return strstr(url, "video.cinemagia.ro/if/") != NULL && id && id[0];
}

static int res_of_src(const char *tag, const char *src) {
  const char *r = strstr(tag, "data-res=\""); if (!r) r = strstr(tag, "data-res='");
  if (r) return atoi(r + 10);
  if (strstr(src, "_1080p")) return 1080;
  if (strstr(src, "_720p")) return 720;
  if (strstr(src, "_480p")) return 480;
  if (strstr(src, "_360p")) return 360;
  if (strstr(src, "_mp4.mp4")) return 360; /* older cuts: one MP4, treated as the 360p source */
  return 1; /* any other .mp4, including timestamped names with no resolution tag */
}
static int is_mp4_url(const char *src) {
  if (!src || strncmp(src, "https://", 8)) return 0;
  const char *m = strstr(src, ".mp4"); if (!m) return 0;
  return m[4] == 0 || m[4] == '?' || m[4] == '&' || m[4] == '"' || m[4] == '\'';
}
static void consider_mp4(const char *tag, const char *src, char *best, char *second, char *low, int *bestR, int *secondR, int *lowR) {
  if (!is_mp4_url(src)) return;
  int r = res_of_src(tag ? tag : "", src);
  if (r > *bestR) { if (best[0]) { cpy(second, 2048, best); *secondR = *bestR; } cpy(best, 2048, src); *bestR = r; }
  else if (r > *secondR && strcmp(src, best)) { cpy(second, 2048, src); *secondR = r; }
  if (r > 0 && r < *lowR) { cpy(low, 2048, src); *lowR = r; }
  else if (!low[0]) { cpy(low, 2048, src); *lowR = r; }
}
int cine_pick_mp4(const char *html, int lowQuality, char *url, size_t cap, char *alt, size_t acap) {
  if (url && cap) url[0] = 0; if (alt && acap) alt[0] = 0;
  if (!html || !url || cap < 8) return 0;
  char best[2048] = "", second[2048] = "", low[2048] = ""; int bestR = -1, secondR = -1, lowR = 9999;
  const char *p = html;
  while ((p = strstr(p, "<source"))) {
    const char *end = strchr(p, '>'); if (!end) break;
    char tag[1600]; size_t n = (size_t)(end - p); if (n >= sizeof tag) n = sizeof tag - 1; memcpy(tag, p, n); tag[n] = 0;
    const char *s = strstr(tag, "src=\""); char q = '"'; if (!s) { s = strstr(tag, "src='"); q = '\''; }
    if (s) {
      s += 5; const char *e = strchr(s, q);
      if (e) {
        char src[2048]; size_t ln = (size_t)(e - s); if (ln >= sizeof src) ln = sizeof src - 1; memcpy(src, s, ln); src[ln] = 0; html_amp(src);
        consider_mp4(tag, src, best, second, low, &bestR, &secondR, &lowR);
      }
    }
    p = end + 1;
  }
  if (!best[0]) { /* some iframes put the MP4 outside a <source> tag */
    for (p = html; (p = strstr(p, "https://")); p++) {
      char src[2048]; size_t ln = 0;
      while (p[ln] && p[ln] != '"' && p[ln] != '\'' && p[ln] != ' ' && p[ln] != '<' && p[ln] != '>' && ln + 1 < sizeof src) ln++;
      memcpy(src, p, ln); src[ln] = 0; html_amp(src);
      consider_mp4("", src, best, second, low, &bestR, &secondR, &lowR);
    }
  }
  if (!best[0]) return 0;
  if (lowQuality && low[0]) { cpy(url, cap, low); if (alt && acap && best[0] && strcmp(best, low)) cpy(alt, acap, best); }
  else { cpy(url, cap, best); if (alt && acap && second[0]) cpy(alt, acap, second); else if (alt && acap && low[0] && strcmp(low, best)) cpy(alt, acap, low); }
  return 1;
}

/* ---- async lookup ------------------------------------------------------------------------------ */
typedef struct CJob {
  unsigned tok; int cancelled, refs, lq, icand, ncand, deliver, sent;
  int kind; /* 0 find+play latest, 1 list trailers, 2 play one trailer URL */
  char name[256], imdb[24], page[512], trailerUrl[512], iframe[768];
  char cand[4][512];
  int year, duration;
  CineClip clips[CINE_MAX]; int nclips;
  Trailer out; int ok; char err[32];
  CineCb cb; CineListCb lcb; void *ud; double deadline;
  struct CJob *next;
} CJob;
static CJob *cjobs; static unsigned nextCTok = 1;
/* successful lookups kept for 6 hours so opening the same title again does not repeat the Cinemagia pages */
#define CINE_KEEP 8
#define CINE_TTL 21600.0
static struct { char key[320]; double at; int kind, ok, nclips; Trailer out; CineClip clips[CINE_MAX]; } cineKeep[CINE_KEEP];
static int cineKeepN;
static void cine_key(char *out, size_t cap, int kind, const char *name, int year, const char *imdb, int lq) {
  snprintf(out, cap, "%d|%d|%s|%d|%s", kind, lq, imdb && imdb[0] ? imdb : "-", year, name ? name : "");
}
static int cine_keep_get(const char *key, int kind, Trailer *out, CineClip *clips, int *nclips) {
  double t = now_s();
  for (int i = 0; i < cineKeepN; i++) if (cineKeep[i].ok && cineKeep[i].kind == kind && !strcmp(cineKeep[i].key, key) && t - cineKeep[i].at < CINE_TTL) {
    if (out) *out = cineKeep[i].out;
    if (clips && nclips) { *nclips = cineKeep[i].nclips; memcpy(clips, cineKeep[i].clips, sizeof cineKeep[i].clips); }
    return 1;
  }
  return 0;
}
static void cine_keep_put(const CJob *j) {
  if (!j->ok) return;
  char key[320]; cine_key(key, sizeof key, j->kind, j->name, j->year, j->imdb, j->lq);
  int slot = cineKeepN < CINE_KEEP ? cineKeepN++ : 0; double oldest = cineKeep[0].at;
  if (cineKeepN == CINE_KEEP) for (int i = 1; i < CINE_KEEP; i++) if (cineKeep[i].at < oldest) { oldest = cineKeep[i].at; slot = i; }
  snprintf(cineKeep[slot].key, sizeof cineKeep[slot].key, "%s", key);
  cineKeep[slot].at = now_s(); cineKeep[slot].kind = j->kind; cineKeep[slot].ok = 1;
  cineKeep[slot].out = j->out; cineKeep[slot].nclips = j->nclips; memcpy(cineKeep[slot].clips, j->clips, sizeof j->clips);
}
static void c_unref(CJob *j) {
  if (--j->refs > 0) return;
  for (CJob **pp = &cjobs; *pp; pp = &(*pp)->next) if (*pp == j) { *pp = j->next; break; }
  free(j);
}
static void c_finish(CJob *j, int ok, const char *err) {
  if (j->sent) return; j->sent = 1; j->ok = ok; cpy(j->err, sizeof j->err, err ? err : ""); j->deliver = 1;
  if (ok && (j->kind == 0 || j->kind == 1)) cine_keep_put(j);
  j->refs++; /* held until cine_tick delivers, as trailer send() does */
  if (j->kind == 1) fprintf(stderr, "[cine] %s: list %s %d\n", j->imdb[0] ? j->imdb : (j->name[0] ? j->name : "?"), ok ? "ok" : "miss", ok ? j->nclips : 0);
  else fprintf(stderr, "[cine] %s: %s %s\n", j->imdb[0] ? j->imdb : (j->name[0] ? j->name : "?"), ok ? "found" : "miss", ok ? j->out.url : j->err);
}
static void c_deliver(CJob *j) {
  j->deliver = 0;
  if (j->cancelled) return;
  if (j->kind == 1) {
    if (!j->lcb) return;
    if (j->ok) j->lcb(j->nclips, j->clips, NULL, j->ud);
    else j->lcb(0, NULL, j->err[0] ? j->err : "unavailable", j->ud);
    return;
  }
  if (!j->cb) return;
  if (j->ok) j->cb(&j->out, NULL, j->ud); else j->cb(NULL, j->err[0] ? j->err : "unavailable", j->ud);
}
static void on_iframe(int st, const unsigned char *body, size_t len, void *ud);
static void on_trailer_page(int st, const unsigned char *body, size_t len, void *ud);
static void on_movie(int st, const unsigned char *body, size_t len, void *ud);
static void on_search(int st, const unsigned char *body, size_t len, void *ud);
static void ask_movie(CJob *j);
static void cine_get(const char *url, NetCb cb, CJob *j) {
  fprintf(stderr, "[cine] GET %.180s\n", url ? url : "");
  j->refs++; net_get_hdr(url, CINE_HDR, cb, j);
}

static void on_iframe(int st, const unsigned char *body, size_t len, void *ud) {
  CJob *j = ud;
  fprintf(stderr, "[cine] iframe status %d bytes %zu\n", st, len);
  if (!j->cancelled && st >= 200 && st < 300 && body) {
    char mp4[2048], alt[2048];
    if (cine_pick_mp4((const char *)body, j->lq, mp4, sizeof mp4, alt, sizeof alt)) {
      char nm[128]; cpy(nm, sizeof nm, j->out.name[0] ? j->out.name : "Trailer");
      memset(&j->out, 0, sizeof j->out);
      cpy(j->out.url, sizeof j->out.url, mp4); cpy(j->out.mime, sizeof j->out.mime, "video/mp4");
      cpy(j->out.alt, sizeof j->out.alt, alt); cpy(j->out.source, sizeof j->out.source, "cinemagia");
      cpy(j->out.cineUrl, sizeof j->out.cineUrl, mp4);
      if (alt[0]) cpy(j->out.down[0], sizeof j->out.down[0], alt);
      cpy(j->out.name, sizeof j->out.name, nm);
      j->out.runtime = j->duration;
      fprintf(stderr, "[cine] %s -> %s\n", j->imdb[0] ? j->imdb : j->name, mp4);
      c_finish(j, 1, NULL); c_unref(j); return;
    }
  }
  c_finish(j, 0, st <= 0 ? "unavailable" : "no mp4"); c_unref(j);
}
static void on_trailer_page(int st, const unsigned char *body, size_t len, void *ud) {
  CJob *j = ud;
  fprintf(stderr, "[cine] trailer page status %d bytes %zu\n", st, len);
  if (!j->cancelled && st >= 200 && st < 300 && body && cine_iframe_url((const char *)body, j->iframe, sizeof j->iframe)) {
    cine_get(j->iframe, on_iframe, j); c_unref(j); return;
  }
  c_finish(j, 0, "no iframe"); c_unref(j);
}
static void on_movie(int st, const unsigned char *body, size_t len, void *ud) {
  CJob *j = ud;
  fprintf(stderr, "[cine] title page status %d bytes %zu\n", st, len);
  if (j->cancelled) { c_unref(j); return; }
  if (st >= 200 && st < 300 && body && cine_imdb_matches((const char *)body, j->imdb)) {
    if (j->kind == 1) {
      j->nclips = cine_list_trailers((const char *)body, j->clips, CINE_MAX);
      c_finish(j, 1, NULL); c_unref(j); return; /* a page with no trailers is a count of 0 */
    }
    char turl[512], tname[128]; int dur = 0;
    if (cine_pick_trailer((const char *)body, turl, sizeof turl, &dur, tname, sizeof tname)) {
      cpy(j->trailerUrl, sizeof j->trailerUrl, turl); j->duration = dur; cpy(j->out.name, sizeof j->out.name, tname);
      cine_get(j->trailerUrl, on_trailer_page, j); c_unref(j); return;
    }
    c_finish(j, 0, "no trailer"); c_unref(j); return;
  }
  /* wrong title or a blocked page: the next autocomplete hit */
  j->icand++;
  if (j->icand < j->ncand) { ask_movie(j); c_unref(j); return; }
  c_finish(j, 0, j->imdb[0] ? "imdb mismatch" : "unavailable"); c_unref(j);
}
static void ask_movie(CJob *j) {
  cpy(j->page, sizeof j->page, j->cand[j->icand]);
  canon_movie_url(j->page, sizeof j->page);
  cine_get(j->page, on_movie, j);
}
static void on_search(int st, const unsigned char *body, size_t len, void *ud) {
  CJob *j = ud;
  fprintf(stderr, "[cine] autocomplete status %d bytes %zu\n", st, len);
  if (j->cancelled) { c_unref(j); return; }
  if (st >= 200 && st < 300 && body) j->ncand = cine_match_search_n((const char *)body, j->name, j->year, j->cand, 4);
  if (j->ncand > 0) { j->icand = 0; ask_movie(j); c_unref(j); return; }
  c_finish(j, 0, "no match"); c_unref(j);
}

static unsigned cine_start_lookup(const char *name, int year, const char *imdb, int lowQuality, int kind, CineCb cb, CineListCb lcb, void *ud) {
  CJob *j = calloc(1, sizeof *j); j->tok = nextCTok++; j->cb = cb; j->lcb = lcb; j->ud = ud; j->refs = 1; j->lq = !!lowQuality; j->kind = kind;
  j->year = year; cpy(j->name, sizeof j->name, name); cpy(j->imdb, sizeof j->imdb, imdb);
  j->deadline = now_s() + 16; j->next = cjobs; cjobs = j;
  fprintf(stderr, "[cine] %s \"%s\" year %d imdb %s lang %s\n", kind == 1 ? "list" : "lookup", j->name, year, j->imdb[0] ? j->imdb : "-", i18n_lang());
  if (!name || !name[0]) { c_finish(j, 0, "unavailable"); unsigned tok = j->tok; c_unref(j); return tok; }
  { char key[320]; cine_key(key, sizeof key, kind, name, year, imdb, j->lq);
    if (cine_keep_get(key, kind, &j->out, j->clips, &j->nclips)) { fprintf(stderr, "[cine] cache hit %s\n", key); c_finish(j, 1, NULL); unsigned tok = j->tok; c_unref(j); return tok; } }
  char enc[400], url[560]; urlenc(name, enc, sizeof enc);
  snprintf(url, sizeof url, "https://www.cinemagia.ro/dispatcher.php?controller=HeaderAutocomplete&q=%s", enc);
  cine_get(url, on_search, j);
  unsigned tok = j->tok; c_unref(j); return tok;
}
unsigned cine_find(const char *name, int year, const char *imdb, int lowQuality, CineCb cb, void *ud) {
  return cine_start_lookup(name, year, imdb, lowQuality, 0, cb, NULL, ud);
}
unsigned cine_list(const char *name, int year, const char *imdb, CineListCb cb, void *ud) {
  return cine_start_lookup(name, year, imdb, 0, 1, NULL, cb, ud);
}
unsigned cine_play_url(const char *trailerUrl, int duration, int lowQuality, CineCb cb, void *ud) {
  CJob *j = calloc(1, sizeof *j); j->tok = nextCTok++; j->cb = cb; j->ud = ud; j->refs = 1; j->lq = !!lowQuality; j->kind = 2;
  j->duration = duration > 0 ? duration : 0; j->deadline = now_s() + 16; j->next = cjobs; cjobs = j;
  cpy(j->trailerUrl, sizeof j->trailerUrl, trailerUrl);
  cpy(j->out.name, sizeof j->out.name, "Trailer");
  fprintf(stderr, "[cine] play %.180s\n", j->trailerUrl);
  if (!trailerUrl || !trailerUrl[0] || listing_trailer(j->trailerUrl)) { c_finish(j, 0, "unavailable"); unsigned tok = j->tok; c_unref(j); return tok; }
  abs_trailer_url(j->trailerUrl, sizeof j->trailerUrl);
  cine_get(j->trailerUrl, on_trailer_page, j);
  unsigned tok = j->tok; c_unref(j); return tok;
}
void cine_cancel(unsigned tok) { for (CJob *j = cjobs; j; j = j->next) if (j->tok == tok) j->cancelled = 1; }
void cine_tick(void) {
  if (!cjobs) return;
  double t = now_s();
  for (CJob *j = cjobs, *n; j; j = n) {
    j->refs++;
    if (!j->sent && t >= j->deadline) c_finish(j, 0, "timeout");
    if (j->deliver) { c_deliver(j); c_unref(j); } /* the ref c_finish took */
    n = j->next; c_unref(j);
  }
}
