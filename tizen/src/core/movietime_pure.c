#include "core/movietime.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

int mt_canon_id(const char *raw, char *out, size_t cap) {
  if (!out || cap < 3) return 0;
  out[0] = 0;
  if (!raw) return 0;
  size_t n = 0;
  for (const char *p = raw; *p; p++) {
    unsigned char c = (unsigned char)*p;
    if (c == ' ' || c == '\t') continue;
    if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 32);
    if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return 0;
    if (n + 1 >= cap || n >= 32) return 0;
    out[n++] = (char)c;
  }
  out[n] = 0;
  return n >= 2;
}

static void base_code(const char *c, char *k, size_t cap) {
  size_t i = 0;
  for (; c && c[i] && c[i] != '-' && c[i] != '_' && i + 1 < cap; i++)
    k[i] = (char)tolower((unsigned char)c[i]);
  k[i] = 0;
}

int mt_lang_match(const char *a, const char *b) {
  if (!a || !b || !*a || !*b) return 0;
  char x[16], y[16];
  base_code(a, x, sizeof x);
  base_code(b, y, sizeof y);
  if (!strcmp(x, "ro") || !strcmp(x, "ron") || !strcmp(x, "rum")) snprintf(x, sizeof x, "rum");
  if (!strcmp(y, "ro") || !strcmp(y, "ron") || !strcmp(y, "rum")) snprintf(y, sizeof y, "rum");
  if (!strcmp(x, "en") || !strcmp(x, "eng")) snprintf(x, sizeof x, "eng");
  if (!strcmp(y, "en") || !strcmp(y, "eng")) snprintf(y, sizeof y, "eng");
  return !strcmp(x, y);
}

int mt_missing_preferred(const char *const *pref, int np, const char *const *have, int nh) {
  if (np <= 0) return 0;
  for (int i = 0; i < np; i++) {
    if (!pref[i] || !pref[i][0]) continue;
    for (int j = 0; j < nh; j++) if (mt_lang_match(pref[i], have[j])) return 0;
  }
  return 1;
}

const char *mt_ui_lang(const char *iface) {
  if (!iface || !*iface) return "en";
  if (mt_lang_match(iface, "ron") || !strcasecmp(iface, "ro")) return "ro";
  if (mt_lang_match(iface, "eng") || !strcasecmp(iface, "en")) return "en";
  static char buf[8];
  snprintf(buf, sizeof buf, "%s", iface);
  for (char *p = buf; *p; p++) *p = (char)tolower((unsigned char)*p);
  return buf;
}

int mt_size_index(int percent) {
  static const int S[] = { 72, 80, 100, 120, 140, 160, 180, 200, 225, 250, 300 };
  int best = 2, bd = 100000;
  for (int i = 0; i < 11; i++) {
    int d = percent - S[i]; if (d < 0) d = -d;
    if (d < bd) { bd = d; best = i; }
  }
  return best;
}

void mt_parse_season_episode(const char *videoId, int *season, int *episode) {
  if (season) *season = 0;
  if (episode) *episode = 0;
  if (!videoId) return;
  const char *p = strrchr(videoId, ':');
  if (!p || p == videoId) return;
  const char *q = p - 1;
  while (q > videoId && *q != ':') q--;
  if (*q != ':') return;
  int ep = atoi(p + 1), se = atoi(q + 1);
  if (season) *season = se;
  if (episode) *episode = ep;
}

void mt_sanitize_source(const char *in, char *out, size_t cap) {
  if (!out || !cap) return;
  out[0] = 0;
  if (!in) return;
  char tmp[512];
  snprintf(tmp, sizeof tmp, "%s", in);
  /* Drop URLs and anything that looks like a token or debrid query. */
  char *u = strstr(tmp, "://");
  if (u) {
    char *host = u + 3;
    char *slash = strchr(host, '/');
    char *q = strchr(host, '?');
    if (slash) *slash = 0;
    if (q) *q = 0;
    snprintf(out, cap, "%s", host);
    return;
  }
  for (char *p = tmp; *p; p++) {
    if (*p == '?' || *p == '#') { *p = 0; break; }
  }
  /* Collapse obvious secret assignments. */
  const char *keys[] = { "token=", "api_key=", "apikey=", "password=", "auth=", NULL };
  for (int i = 0; keys[i]; i++) {
    size_t kl = strlen(keys[i]);
    for (char *p = tmp; *p; p++) {
      size_t n = 0; while (n < kl && p[n] && (char)tolower((unsigned char)p[n]) == keys[i][n]) n++;
      if (n == kl) { *p = 0; break; }
    }
  }
  size_t n = strlen(tmp);
  while (n && (tmp[n - 1] == ' ' || tmp[n - 1] == '\n')) tmp[--n] = 0;
  snprintf(out, cap, "%s", tmp);
}
