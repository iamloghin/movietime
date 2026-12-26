#include "core/cinema.h"
#include "core/stremio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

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
  out[0] = 0;
  if (status != CINEMA_SOON && status != CINEMA_NOW) return;
  const char *base = status == CINEMA_SOON
    ? (romanian ? "Urmează în cinema • Fără lansare digitală" : "Coming to Cinemas • No Digital Release Yet")
    : (romanian ? "În cinematografe • Fără lansare digitală" : "In Cinemas • No Digital Release Yet");
  int dig = ymd_of(dvd);
  if (dig && dig > today && dvd && strlen(dvd) >= 10) snprintf(out, cap, "%s • %.10s", base, dvd);
  else snprintf(out, cap, "%s", base);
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
