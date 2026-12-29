#include "core/movietime.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stddef.h>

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

static int utf8_chars(const char *s) {
  int n = 0;
  for (; s && *s; s++) if (((unsigned char)*s & 0xc0) != 0x80) n++;
  return n;
}

int mt_display_name_ok(const char *raw, char *out, size_t cap) {
  if (!out || cap < 2) return 0;
  out[0] = 0;
  if (!raw) return 0;
  const char *a = raw;
  while (*a == ' ' || *a == '\t' || *a == '\n' || *a == '\r') a++;
  const char *b = a + strlen(a);
  while (b > a && (b[-1] == ' ' || b[-1] == '\t' || b[-1] == '\n' || b[-1] == '\r')) b--;
  size_t n = (size_t)(b - a);
  if (n + 1 > cap) return 0;
  for (size_t i = 0; i < n; i++) {
    unsigned char c = (unsigned char)a[i];
    if (c < 0x20 || c == 0x7f) return 0;
  }
  memcpy(out, a, n); out[n] = 0;
  int chars = utf8_chars(out);
  return chars >= 1 && chars <= 32;
}

/* Preset list the picker reads. A later Stremio Origin set is dropped in here as ids and optional image URLs. */
static const char *const AV_IDS[] = { "fox", "owl", "cat", "robot", "bear", "panda", "frog", "penguin", "rabbit", "dog", "mouse", "koala" };
static const int AV_FACE[] = { 4, 7, 0, 15, 2, 5, 6, 8, 3, 1, 9, 11 };
static const char *const AV_URL[] = { "", "", "", "", "", "", "", "", "", "", "", "" };
int mt_avatar_preset_count(void) { return (int)(sizeof AV_IDS / sizeof AV_IDS[0]); }
const char *mt_avatar_preset_id(int i) { return i >= 0 && i < mt_avatar_preset_count() ? AV_IDS[i] : ""; }
const char *mt_avatar_preset_url(int i) { return i >= 0 && i < mt_avatar_preset_count() ? AV_URL[i] : ""; }
int mt_avatar_preset_known(const char *id) {
  if (!id || !*id) return 0;
  for (int i = 0; i < mt_avatar_preset_count(); i++) if (!strcmp(AV_IDS[i], id)) return 1;
  /* a later Origin set may arrive before the picker list is updated: keep a plain preset id */
  size_t n = strlen(id); if (n < 1 || n > 32) return 0;
  for (const char *p = id; *p; p++) if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '_' || *p == '-')) return 0;
  return 1;
}

int mt_release_cmp(const char *a, const char *b) {
  int ay = 0, am = 0, ad = 0, an = 0, by = 0, bm = 0, bd = 0, bn = 0;
  if (a && *a == 'v') a++;
  if (b && *b == 'v') b++;
  if (a) sscanf(a, "%d.%d.%d-%d", &ay, &am, &ad, &an);
  if (b) sscanf(b, "%d.%d.%d-%d", &by, &bm, &bd, &bn);
  if (ay != by) return ay > by ? 1 : -1;
  if (am != bm) return am > bm ? 1 : -1;
  if (ad != bd) return ad > bd ? 1 : -1;
  if (an != bn) return an > bn ? 1 : -1;
  return 0;
}
int mt_avatar_face(const char *id) {
  if (!id) return -1;
  for (int i = 0; i < mt_avatar_preset_count(); i++) if (!strcmp(AV_IDS[i], id)) return AV_FACE[i];
  return -1;
}

static int ro_ui(void) {
  extern const char *i18n_lang(void);
  const char *l = i18n_lang();
  return l && !strcmp(l, "ro");
}

void mt_cinema_label(const char *status, const char *date, char *out, size_t cap) {
  static const char *RO[] = { "ian.", "feb.", "mar.", "apr.", "mai", "iun.", "iul.", "aug.", "sept.", "oct.", "nov.", "dec." };
  static const char *EN[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
  int y = 0, m = 0, d = 0, dated = date && sscanf(date, "%d-%d-%d", &y, &m, &d) == 3 && m >= 1 && m <= 12 && d >= 1 && d <= 31 && y >= 1900;
  int ro = ro_ui();
  const char *st = status && *status ? status : "unknown";
  if (dated && !strcmp(st, "released")) {
    if (ro) snprintf(out, cap, "În cinematografe · disponibil digital din %d %s %d", d, RO[m - 1], y);
    else snprintf(out, cap, "In cinemas · available digitally from %d %s %d", d, EN[m - 1], y);
  } else if (dated && !strcmp(st, "announced")) {
    if (ro) snprintf(out, cap, "În cinematografe · lansare digitală pe %d %s %d", d, RO[m - 1], y);
    else snprintf(out, cap, "In cinemas · digital release on %d %s %d", d, EN[m - 1], y);
  } else if (ro) snprintf(out, cap, "%s", "În cinematografe · lansare digitală neanunțată");
  else snprintf(out, cap, "%s", "In cinemas · digital release not announced");
}
