#include "core/cinemabadge.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static int wch(unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }
static int has_word(const char *s, const char *w) {
  size_t n = strlen(w);
  for (const char *p = s; (p = strstr(p, w)); p++) {
    int before = p == s || !wch((unsigned char)p[-1]);
    int after = !wch((unsigned char)p[n]);
    if (before && after) return 1;
  }
  return 0;
}
static void lower_copy(const char *s, char *out, size_t cap) {
  size_t i = 0; for (; s && s[i] && i + 1 < cap; i++) { unsigned char c = (unsigned char)s[i]; out[i] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c); }
  out[i] = 0;
}

int cinema_kind_of_text(const char *text) {
  if (!text || !*text) return 0;
  char l[2048]; lower_copy(text, l, sizeof l);
  static const char *DIG[] = { "web-dl", "webdl", "webrip", "web-rip", "bluray", "blu-ray", "bdrip", "brrip", "remux", "hdtv", "hdrip", "dvdrip" };
  static const char *CAM[] = { "camrip", "hdcam", "hdts", "telesync", "telecine", "dvdscr", "screener", "cam", "ts", "tc", "scr" };
  for (size_t i = 0; i < sizeof DIG / sizeof DIG[0]; i++) if (strstr(l, DIG[i]) || has_word(l, DIG[i])) return 2;
  for (size_t i = 0; i < sizeof CAM / sizeof CAM[0]; i++) if (has_word(l, CAM[i])) return 1;
  return 0;
}

static int parse_ymd(const char *s, int *y, int *m, int *d) {
  if (!s || !*s) return 0;
  *y = *m = *d = 0;
  if (sscanf(s, "%d-%d-%d", y, m, d) >= 1 && *y >= 1900) { if (*m < 1) *m = 1; if (*d < 1) *d = 1; return 1; }
  if (sscanf(s, "%d", y) == 1 && *y >= 1900 && *y < 2100) { *m = 1; *d = 1; return 1; }
  return 0;
}

int cinema_badge_kind(const char *released, const char *streamBlob, int nStreams, int isMovie) {
  if (!isMovie) return CINEMA_NONE;
  int digital = 0, cam = 0;
  if (streamBlob && *streamBlob) {
    /* walk the blob as one text: any digital tag hides the badge; CAM tags support "still in cinemas" */
    char l[8192]; lower_copy(streamBlob, l, sizeof l);
    static const char *DIG[] = { "web-dl", "webdl", "webrip", "web-rip", "bluray", "blu-ray", "bdrip", "brrip", "remux" };
    static const char *CAM[] = { "camrip", "hdcam", "hdts", "telesync", "telecine", "dvdscr", "screener" };
    for (size_t i = 0; i < sizeof DIG / sizeof DIG[0]; i++) if (strstr(l, DIG[i])) digital = 1;
    for (size_t i = 0; i < sizeof CAM / sizeof CAM[0]; i++) if (has_word(l, CAM[i]) || strstr(l, CAM[i])) cam = 1;
    if (has_word(l, "cam") || has_word(l, "ts") || has_word(l, "tc") || has_word(l, "scr")) cam = 1;
  }
  if (digital) return CINEMA_NONE;

  int y = 0, m = 0, d = 0, have = parse_ymd(released, &y, &m, &d);
  time_t now = time(NULL); struct tm tm; gmtime_r(&now, &tm);
  int ty = tm.tm_year + 1900, tmo = tm.tm_mon + 1, td = tm.tm_mday;
  int upcoming = 0, recent = 0;
  if (have) {
    if (y > ty || (y == ty && m > tmo) || (y == ty && m == tmo && d > td)) upcoming = 1;
    else {
      /* released within about 120 days: still a theatrical window unless a digital copy is confirmed */
      struct tm r; memset(&r, 0, sizeof r); r.tm_year = y - 1900; r.tm_mon = m - 1; r.tm_mday = d;
      time_t rt = timegm(&r); if (rt > 0 && now - rt < 120 * 24 * 3600) recent = 1;
    }
  }
  if (upcoming) return CINEMA_SOON;
  if (cam) return CINEMA_NOW;
  if (recent && (nStreams < 0 || nStreams == 0 || cam || !digital)) return CINEMA_NOW;
  if (nStreams == 0 && have && !digital) return recent || upcoming ? (upcoming ? CINEMA_SOON : CINEMA_NOW) : CINEMA_NONE;
  return CINEMA_NONE;
}

static char probeBlob[8192]; static int probeN = -1;
void cinema_probe_reset(void) { probeBlob[0] = 0; probeN = -1; }
void cinema_probe_add(const char *text) {
  if (!text || !*text) return;
  size_t n = strlen(probeBlob), m = strlen(text);
  if (n + m + 2 >= sizeof probeBlob) return;
  if (n) probeBlob[n++] = ' ';
  memcpy(probeBlob + n, text, m + 1);
}
void cinema_probe_done(int nStreams) { probeN = nStreams; }
int cinema_probe_n(void) { return probeN; }
const char *cinema_probe_blob(void) { return probeBlob; }

void cinema_badge_text(int kind, int romanian, char *out, int cap) {
  if (!out || cap < 8) return;
  if (kind == CINEMA_SOON) snprintf(out, (size_t)cap, "%s", romanian ? "Urmează în cinema • Fără lansare digitală" : "Coming to Cinemas • No Digital Release Yet");
  else if (kind == CINEMA_NOW) snprintf(out, (size_t)cap, "%s", romanian ? "În cinematografe • Fără lansare digitală" : "In Cinemas • No Digital Release Yet");
  else out[0] = 0;
}
