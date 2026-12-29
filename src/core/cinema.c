#include "core/cinema.h"
#include "core/stremio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>

static int ymd_of(const char *s) {
  if (!s || strlen(s) < 10) return 0;
  if (s[4] != '-' || s[7] != '-') return 0;
  int y = 0, m = 0, d = 0;
  if (sscanf(s, "%d-%d-%d", &y, &m, &d) != 3) return 0;
  if (y < 1870 || m < 1 || m > 12 || d < 1 || d > 31) return 0;
  return y * 10000 + m * 100 + d;
}
static int days_between(int a, int b) { /* b - a, both YYYYMMDD; rough, good enough for a cinema window */
  if (!a || !b) return 0;
  int ay = a / 10000, am = (a / 100) % 100, ad = a % 100;
  int by = b / 10000, bm = (b / 100) % 100, bd = b % 100;
  return (by - ay) * 365 + (bm - am) * 30 + (bd - ad);
}
static int has_tok(const char *s, const char *tok) {
  size_t n = strlen(tok);
  for (const char *p = s; *p; p++) {
    if ((p == s || !isalnum((unsigned char)p[-1])) && !strncasecmp(p, tok, n) && !isalnum((unsigned char)p[n])) return 1;
  }
  return 0;
}
int cinema_tag_cam(const char *text) {
  if (!text || !*text) return 0;
  static const char *T[] = { "CAM", "HDCAM", "CAMRIP", "TS", "HDTS", "TELESYNC", "TC", "HDTC", "TELECINE", "SCREENER", "SCR", "DVDSCR", "WORKPRINT", "WP", NULL };
  for (int i = 0; T[i]; i++) if (has_tok(text, T[i])) return 1;
  return 0;
}
int cinema_tag_digital(const char *text) {
  if (!text || !*text) return 0;
  if (cinema_tag_cam(text)) return 0; /* a CAM named beside a source word is still a cinema rip */
  static const char *T[] = { "WEB-DL", "WEBDL", "WEBRip", "WEBRIP", "WEB", "BluRay", "BLURAY", "Blu-ray", "BDRip", "BDRIP", "REMUX", "HDRip", "HDRIP", "BRRip", "BDRemux", NULL };
  for (int i = 0; T[i]; i++) if (has_tok(text, T[i])) return 1;
  return 0;
}
int cinema_status(const char *type, const char *released, const char *dvd, int year, int today, int digitalStream) {
  if (!type || strcmp(type, "movie")) return CINEMA_NONE;
  if (!today) return CINEMA_NONE;
  int dig = ymd_of(dvd);
  if (dig && dig <= today) return CINEMA_NONE; /* the home release date has passed */
  if (digitalStream > 0) return CINEMA_NONE;   /* a WEB or Blu-ray stream is a digital release */
  int rel = ymd_of(released);
  if (rel) {
    if (rel > today) return CINEMA_SOON;
    int age = days_between(rel, today);
    if (age >= 0 && age <= 120) return CINEMA_NOW;
    return CINEMA_NONE;
  }
  /* no day: this year, and nothing digital yet */
  if (year > 0 && year * 10000 + 101 > today) return CINEMA_SOON;
  if (year > 0 && year == today / 10000 && digitalStream <= 0) return CINEMA_NOW;
  return CINEMA_NONE;
}
void cinema_badge(int status, int romanian, const char *dvd, int today, char *out, size_t cap) {
  /* Kept for older callers. The phone label uses cinema_release_label and never says there is no digital release. */
  (void)dvd; (void)today;
  out[0] = 0;
  if (status != CINEMA_SOON && status != CINEMA_NOW) return;
  snprintf(out, cap, "%s", romanian ? "În cinematografe · lansare digitală neanunțată" : "In cinemas · digital release unannounced");
}

static struct { char id[64]; int digital, done; } CS[12];
static int cs_slot(const char *id, int make) {
  if (!id || !*id) return -1;
  int free = -1;
  for (int i = 0; i < 12; i++) { if (CS[i].id[0] && !strcmp(CS[i].id, id)) return i; if (!CS[i].id[0] && free < 0) free = i; }
  if (!make) return -1;
  if (free < 0) free = 0;
  memset(&CS[free], 0, sizeof CS[free]);
  snprintf(CS[free].id, sizeof CS[free].id, "%s", id);
  return free;
}
void cinema_note_stream(const char *id, const char *name, const char *title, const char *filename) {
  int i = cs_slot(id, 1); if (i < 0) return;
  if (cinema_tag_digital(name) || cinema_tag_digital(title) || cinema_tag_digital(filename)) CS[i].digital = 1;
}
void cinema_streams_done(const char *id) { int i = cs_slot(id, 1); if (i >= 0) CS[i].done = 1; }
int cinema_digital_seen(const char *id) {
  int i = cs_slot(id, 0); if (i < 0) return -1;
  if (CS[i].digital) return 1;
  return CS[i].done ? 0 : -1;
}

#ifndef CINEMA_TEST
static char watchId[64];
static unsigned watchGen;
static void cine_part(StreamGroup *g, int gi, void *ud) {
  (void)gi;
  if ((unsigned)(uintptr_t)ud == watchGen)
    for (int i = 0; i < g->n; i++) cinema_note_stream(watchId, g->items[i].name, g->items[i].title, g->items[i].filename);
  free(g->items);
}
static void cine_done(int total, void *ud) { (void)total; if ((unsigned)(uintptr_t)ud == watchGen) cinema_streams_done(watchId); }
void cinema_watch(const char *type, const char *id) {
  if (!type || strcmp(type, "movie") || !id || !*id) return;
  if (watchId[0] && !strcmp(watchId, id)) return;
  snprintf(watchId, sizeof watchId, "%s", id);
  watchGen++;
  sb_streams_ex("movie", id, cine_part, cine_done, NULL, (void *)(uintptr_t)watchGen);
}
#else
void cinema_watch(const char *type, const char *id) { (void)type; (void)id; }
#endif

static struct { char id[64], status[16], date[16]; int show, catalog, asked; } CR[80];
static int cr_slot(const char *id, int make) {
  if (!id || !*id) return -1;
  int free = -1;
  for (int i = 0; i < 80; i++) { if (CR[i].id[0] && !strcmp(CR[i].id, id)) return i; if (!CR[i].id[0] && free < 0) free = i; }
  if (!make) return -1;
  if (free < 0) free = 0;
  memset(&CR[free], 0, sizeof CR[free]);
  snprintf(CR[free].id, sizeof CR[free].id, "%s", id);
  return free;
}
void cinema_fields_of(const char *status, const char *statusCamel, const char *date, const char *dateCamel, char *statusOut, size_t statusCap, char *dateOut, size_t dateCap) {
  const char *st = status && *status ? status : statusCamel && *statusCamel ? statusCamel : "";
  const char *dt = date && *date ? date : dateCamel && *dateCamel ? dateCamel : "";
  if (statusOut && statusCap) snprintf(statusOut, statusCap, "%s", st);
  if (dateOut && dateCap) snprintf(dateOut, dateCap, "%s", dt);
}
void cinema_catalog_begin(void) {
  for (int i = 0; i < 80; i++) if (CR[i].catalog) { CR[i].catalog = 0; if (!CR[i].asked) CR[i].show = 0; }
}
void cinema_note_meta(const char *id, const char *status, const char *date, int inCatalog) {
  int i = cr_slot(id, 1); if (i < 0) return;
  CR[i].show = 1;
  if (inCatalog) CR[i].catalog = 1;
  if (status && *status) snprintf(CR[i].status, sizeof CR[i].status, "%s", status);
  if (date && *date) snprintf(CR[i].date, sizeof CR[i].date, "%s", date);
}
void cinema_note_missing(const char *id, int routeMissing) {
  int i = cr_slot(id, 1); if (i < 0) return;
  CR[i].asked = 1;
  if (routeMissing && CR[i].catalog) return; /* the detail route is not live: a catalog title keeps its label */
  if (routeMissing) return; /* route missing and not in the catalog: leave unknown, do not invent a hide from a missing route */
  CR[i].show = 0; CR[i].catalog = 0;
}
int cinema_in_cinemas(const char *id) {
  int i = cr_slot(id, 0);
  return i >= 0 && CR[i].show;
}
static void ro_date(const char *iso, int romanian, char *out, size_t cap) {
  static const char *RO[] = { "", "ian.", "feb.", "mar.", "apr.", "mai", "iun.", "iul.", "aug.", "sept.", "oct.", "nov.", "dec." };
  static const char *EN[] = { "", "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
  int y = 0, m = 0, d = 0;
  out[0] = 0;
  if (!iso || sscanf(iso, "%d-%d-%d", &y, &m, &d) != 3 || m < 1 || m > 12 || d < 1 || d > 31) return;
  if (romanian) snprintf(out, cap, "%d %s %d", d, RO[m], y);
  else snprintf(out, cap, "%d %s %d", d, EN[m], y);
}
void cinema_release_label(const char *id, int romanian, char *out, size_t cap) {
  out[0] = 0;
  int i = cr_slot(id, 0); if (i < 0 || !CR[i].show) return;
  char when[32]; ro_date(CR[i].date, romanian, when, sizeof when);
  const char *st = CR[i].status;
  if ((!st[0] || !strcmp(st, "unknown")) && when[0]) {
    /* a date without a status: a past day is released, a future day is announced */
    int ymd = ymd_of(CR[i].date);
    time_t t0 = time(NULL); struct tm tm_; localtime_r(&t0, &tm_);
    int today = (tm_.tm_year + 1900) * 10000 + (tm_.tm_mon + 1) * 100 + tm_.tm_mday;
    st = ymd && ymd <= today ? "released" : "announced";
  }
  if (!strcmp(st, "released") && when[0])
    snprintf(out, cap, romanian ? "În cinematografe · disponibil digital din %s" : "In cinemas · available digitally since %s", when);
  else if (!strcmp(st, "announced") && when[0])
    snprintf(out, cap, romanian ? "În cinematografe · lansare digitală pe %s" : "In cinemas · digital release on %s", when);
  else
    snprintf(out, cap, "%s", romanian ? "În cinematografe · lansare digitală neanunțată" : "In cinemas · digital release unannounced");
}

#ifndef CINEMA_TEST
#include "core/net.h"
#include "core/store.h"
#include "core/movietime.h"
#include "core/json.h"
#include "core/movietime_json.h"
static void on_cinema_detail(int st, const unsigned char *body, size_t n, void *ud) {
  char *id = ud;
  if (st == 200 && body) {
    cJSON *j = net_json(body);
    const cJSON *m = j;
    if (cJSON_IsObject(j) && js_obj(j, "meta")) m = js_obj(j, "meta");
    char status[16], date[24];
    cinema_fields_of(js_str(m, "digital_status", ""), js_str(m, "digitalStatus", ""), js_str(m, "digital_release_date", ""), js_str(m, "digitalReleaseDate", ""), status, sizeof status, date, sizeof date);
    cinema_note_meta(id, status, date, 0);
    int i = cr_slot(id, 0); if (i >= 0) CR[i].asked = 1;
    if (n) { char key[96]; snprintf(key, sizeof key, "mt:cine:%s", id); cache_write(key, body, n); }
    net_json_free(j);
  } else if (st == 404) {
    int html = body && n && body[0] == '<';
    cinema_note_missing(id, html);
  } else {
    int i = cr_slot(id, 0); if (i >= 0) CR[i].asked = 0; /* a failed lookup is tried again the next time the title is shown */
  }
  free(id);
}
static void seed_catalog_cache(const char *id) {
  static char looked[64];
  if (cinema_in_cinemas(id) || !strcmp(looked, id)) return;
  size_t len = 0; unsigned char *kept = cache_read("mt:in-cinema", 86400, &len);
  if (!kept) return; /* the catalog is not cached yet: try again on the next frame */
  snprintf(looked, sizeof looked, "%s", id);
  cJSON *j = net_json(kept);
  const cJSON *metas = mt_cinema_metas(j), *m;
  if (metas) cJSON_ArrayForEach(m, metas) {
    if (strcmp(js_str(m, "id", ""), id)) continue;
    char status[16], date[24];
    cinema_fields_of(js_str(m, "digital_status", ""), js_str(m, "digitalStatus", ""), js_str(m, "digital_release_date", ""), js_str(m, "digitalReleaseDate", ""), status, sizeof status, date, sizeof date);
    cinema_note_meta(id, status, date, 1);
    break;
  }
  net_json_free(j); free(kept);
}
void cinema_detail_ask(const char *id) {
  if (!id || strncmp(id, "tt", 2)) return;
  seed_catalog_cache(id);
  int i = cr_slot(id, 1); if (i < 0 || CR[i].asked) return;
  char key[96]; snprintf(key, sizeof key, "mt:cine:%s", id);
  size_t len = 0; unsigned char *kept = cache_read(key, 1800, &len);
  if (kept) { on_cinema_detail(200, kept, len, strdup(id)); free(kept); return; }
  CR[i].asked = 1;
  char url[320]; snprintf(url, sizeof url, "%s/api/v1/catalog/in-cinema/%s", mt_base_url(), id);
  net_get(url, on_cinema_detail, strdup(id));
}
#else
void cinema_detail_ask(const char *id) { (void)id; }
#endif
