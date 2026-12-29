#include "core/cinema.h"
#include "core/i18n.h"
#include "core/json.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>

static int has_tok(const char *s, const char *tok) {
  if (!s || !tok) return 0;
  size_t n = strlen(tok);
  for (const char *p = s; *p; p++) {
    if (strncasecmp(p, tok, n)) continue;
    char a = p == s ? ' ' : p[-1], b = p[n];
    int boundA = !isalnum((unsigned char)a), boundB = !b || !isalnum((unsigned char)b);
    if (boundA && boundB) return 1;
  }
  return 0;
}

int cinema_kind_of_text(const char *s) {
  if (!s || !*s) return 0;
  if (has_tok(s, "WEB-DL") || has_tok(s, "WEBDL") || has_tok(s, "WEBRip") || has_tok(s, "WEB-Rip")
      || has_tok(s, "BluRay") || has_tok(s, "Blu-Ray") || has_tok(s, "BDRip") || has_tok(s, "REMUX")
      || has_tok(s, "HDRIP") || has_tok(s, "WEB")) return 2; /* WEB as its own token: WEB-DL already matched above */
  if (has_tok(s, "CAM") || has_tok(s, "HDCAM") || has_tok(s, "TS") || has_tok(s, "HDTS")
      || has_tok(s, "TELESYNC") || has_tok(s, "TC") || has_tok(s, "HDTC") || has_tok(s, "SCR")
      || has_tok(s, "DVDSCR") || has_tok(s, "TELECINE")) return 1;
  return 0;
}

static int ymd_of(const char *s) {
  int y = 0, m = 1, d = 1; if (!s || !*s) return 0;
  if (sscanf(s, "%d-%d-%d", &y, &m, &d) >= 1 && y >= 1900) return y * 10000 + m * 100 + d;
  if (sscanf(s, "%d", &y) == 1 && y >= 1900 && y <= 2100) return y * 10000 + 101;
  return 0;
}

int cinema_from_meta_streams(const cJSON *meta, const Stream *streams, int n, int todayYmd) {
  if (!todayYmd) { time_t t = time(NULL); struct tm tm; gmtime_r(&t, &tm); todayYmd = (tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday; }
  const char *rel = meta ? js_str(meta, "released", js_str(meta, "releaseInfo", js_str(meta, "year", ""))) : "";
  int ymd = ymd_of(rel);
  int digital = 0, cam = 0, any = 0;
  for (int i = 0; i < n; i++) {
    const Stream *s = &streams[i]; any = 1;
    char blob[1600]; snprintf(blob, sizeof blob, "%s %s %s", s->name, s->title, s->filename);
    int k = cinema_kind_of_text(blob);
    if (k == 2) digital = 1; else if (k == 1) cam = 1;
  }
  if (digital) return CINEMA_NONE;
  int upcoming = ymd && ymd > todayYmd;
  int recent = 0;
  if (ymd) {
    /* in cinemas: released within ~120 days, or this calendar year with no digital yet */
    int y = ymd / 10000, m = (ymd / 100) % 100, d = ymd % 100;
    int ty = todayYmd / 10000, tm = (todayYmd / 100) % 100, td = todayYmd % 100;
    int days = (ty - y) * 365 + (tm - m) * 30 + (td - d);
    recent = days >= 0 && days <= 120;
  }
  if (upcoming) return CINEMA_SOON;
  if (cam && !digital) return CINEMA_NOW;
  if (recent && !digital) return CINEMA_NOW;
  if (!any && ymd && ymd / 10000 == todayYmd / 10000 && !digital) return upcoming ? CINEMA_SOON : CINEMA_NOW;
  return CINEMA_NONE;
}

void cinema_badge_text(int kind, char *out, size_t cap) {
  int ro = i18n_lang() && !strcmp(i18n_lang(), "ro");
  if (kind == CINEMA_SOON) snprintf(out, cap, "%s", ro ? "Urmează în cinema • Fără lansare digitală" : "Coming to Cinemas • No Digital Release Yet");
  else if (kind == CINEMA_NOW) snprintf(out, cap, "%s", ro ? "În cinematografe • Fără lansare digitală" : "In Cinemas • No Digital Release Yet");
  else out[0] = 0;
}
