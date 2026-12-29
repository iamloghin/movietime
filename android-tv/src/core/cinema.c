#include "core/cinema.h"
#include "core/json.h"
#include "core/i18n.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>

static int has_tok(const char *s, const char *tok) {
  if (!s || !tok) return 0;
  size_t n = strlen(tok);
  for (const char *p = s; *p; p++) {
    if (strncasecmp(p, tok, n)) continue;
    char a = p == s ? 0 : p[-1], b = p[n];
    int boundL = !a || !isalnum((unsigned char)a);
    int boundR = !b || !isalnum((unsigned char)b);
    if (boundL && boundR) return 1;
  }
  return 0;
}

int cinema_is_cam(const char *name) {
  if (!name) return 0;
  return has_tok(name, "CAM") || has_tok(name, "HDCAM") || has_tok(name, "HDTS") || has_tok(name, "TELESYNC")
      || has_tok(name, "TS") || has_tok(name, "TC") || has_tok(name, "SCR") || has_tok(name, "HDTC")
      || has_tok(name, "CAMRIP") || strstr(name, " cam") || strstr(name, "CAM ");
}

int cinema_is_digital(const char *name) {
  if (!name) return 0;
  return has_tok(name, "WEB-DL") || has_tok(name, "WEBRip") || has_tok(name, "WEBRIP") || has_tok(name, "WEBDL")
      || has_tok(name, "BluRay") || has_tok(name, "BLURAY") || has_tok(name, "Blu-ray") || has_tok(name, "REMUX")
      || has_tok(name, "BDRip") || has_tok(name, "BDREMUX") || has_tok(name, "WEB") || has_tok(name, "AMZN")
      || has_tok(name, "NF") || has_tok(name, "DSNP") || has_tok(name, "HMAX") || has_tok(name, "ATVP");
}

static long parse_day(const char *s) {
  int y, m, d; if (!s || sscanf(s, "%d-%d-%d", &y, &m, &d) != 3) return 0;
  struct tm tm; memset(&tm, 0, sizeof tm); tm.tm_year = y - 1900; tm.tm_mon = m - 1; tm.tm_mday = d;
  return (long)timegm(&tm);
}

int cinema_kind(const cJSON *meta, const Stream *streams, int nstreams, long nowUnix) {
  if (!meta) return CINEMA_NONE;
  const char *type = js_str(meta, "type", "movie");
  if (strcmp(type, "movie") && strcmp(type, "")) return CINEMA_NONE;
  int digital = 0, cam = 0, any = 0;
  for (int i = 0; i < nstreams; i++) {
    const char *n = streams[i].name[0] ? streams[i].name : streams[i].title;
    char buf[1400]; snprintf(buf, sizeof buf, "%s %s %s", streams[i].name, streams[i].title, streams[i].filename);
    any = 1;
    if (cinema_is_digital(buf) || cinema_is_digital(n)) digital = 1;
    if (cinema_is_cam(buf) || cinema_is_cam(n)) cam = 1;
  }
  if (digital) return CINEMA_NONE;
  const char *rel = js_str(meta, "released", "");
  long day = parse_day(rel);
  if (!day) {
    const char *y = js_str(meta, "year", js_str(meta, "releaseInfo", ""));
    int yi = atoi(y); if (yi >= 1880) { struct tm tm; memset(&tm, 0, sizeof tm); tm.tm_year = yi - 1900; tm.tm_mday = 1; day = (long)timegm(&tm); }
  }
  if (day && nowUnix && day > nowUnix + 86400) return CINEMA_SOON;
  if (cam) return CINEMA_NOW;
  if (day && nowUnix) {
    long age = nowUnix - day;
    if (age >= 0 && age < 120L * 86400) return CINEMA_NOW; /* still in the theatrical window, no digital */
  }
  (void)any;
  return CINEMA_NONE;
}

const char *cinema_badge_text(int kind) {
  if (kind == CINEMA_SOON) return T("Coming to Cinemas • No Digital Release Yet");
  if (kind == CINEMA_NOW) return T("In Cinemas • No Digital Release Yet");
  return "";
}
