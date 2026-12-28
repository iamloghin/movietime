#include "core/nosubok.h"
#include "core/prefsubs.h"
#include "core/store.h"
#include "core/json.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define NOSUB_KEY "nosubOkIds"
#define NOSUB_CAP 256

static int all_digits(const char *s) {
  if (!s || !*s) return 0;
  for (; *s; s++) if (*s < '0' || *s > '9') return 0;
  return 1;
}

void nosubok_norm(const char *id, char *out, size_t cap) {
  if (!out || !cap) return;
  out[0] = 0;
  if (!id || !*id) return;
  if (!strncmp(id, "imdb:", 5)) id += 5;
  snprintf(out, cap, "%s", id);
  /* episode ids: tt123:2:5, tmdb:99:2:5, tt123:2 -> the title */
  if (!strncmp(out, "tt", 2)) { char *c = strchr(out, ':'); if (c) *c = 0; return; }
  char *last = strrchr(out, ':');
  if (!last || last == out || !all_digits(last + 1)) return;
  char *prev = last - 1;
  while (prev > out && *prev != ':') prev--;
  if (*prev != ':' || prev == out) return;
  char mid[16]; size_t n = (size_t)(last - (prev + 1));
  if (!n || n >= sizeof mid) return;
  memcpy(mid, prev + 1, n); mid[n] = 0;
  if (all_digits(mid)) *prev = 0; /* tmdb:99:2:5 -> tmdb:99 */
}

void nosub_season_episode(const char *video_id, int *season, int *episode) {
  if (season) *season = 0;
  if (episode) *episode = 0;
  if (!video_id || !*video_id) return;
  const char *c = strrchr(video_id, ':');
  if (!c || c == video_id || !all_digits(c + 1)) return;
  const char *p = c - 1;
  while (p > video_id && *p != ':') p--;
  if (*p == ':' && p + 1 < c) {
    char mid[16]; size_t n = (size_t)(c - (p + 1)); if (n >= sizeof mid) return;
    memcpy(mid, p + 1, n); mid[n] = 0;
    if (all_digits(mid)) { if (season) *season = atoi(mid); if (episode) *episode = atoi(c + 1); return; }
  }
  if (episode) *episode = atoi(c + 1);
}

static cJSON *load_arr(void) {
  const char *raw = store_get(NOSUB_KEY, "[]");
  cJSON *j = cJSON_Parse(raw && raw[0] ? raw : "[]");
  if (!cJSON_IsArray(j)) { cJSON_Delete(j); j = cJSON_CreateArray(); }
  return j;
}

static void save_arr(cJSON *j) {
  char *raw = cJSON_PrintUnformatted(j);
  store_set(NOSUB_KEY, raw ? raw : "[]");
  free(raw);
  store_flush();
}

int nosubok_has(const char *id) {
  char n[SB_ID]; nosubok_norm(id, n, sizeof n); if (!n[0]) return 0;
  cJSON *j = load_arr(), *e; int hit = 0;
  cJSON_ArrayForEach(e, j) if (cJSON_IsString(e) && e->valuestring && !strcmp(e->valuestring, n)) { hit = 1; break; }
  cJSON_Delete(j);
  return hit;
}

void nosubok_add(const char *id) {
  char n[SB_ID]; nosubok_norm(id, n, sizeof n); if (!n[0] || nosubok_has(n)) return;
  cJSON *j = load_arr();
  while (cJSON_GetArraySize(j) >= NOSUB_CAP) cJSON_DeleteItemFromArray(j, 0);
  cJSON_AddItemToArray(j, cJSON_CreateString(n));
  save_arr(j);
  cJSON_Delete(j);
}

int nosubok_count(void) {
  cJSON *j = load_arr(); int n = cJSON_GetArraySize(j); cJSON_Delete(j); return n;
}

int nosub_title_missing(const Stream *ss, int n, int streams_done) {
  if (!prefsubs_only() || !streams_done || n <= 0 || !ss) return 0;
  int anyUnknown = 0, anyOk = 0;
  for (int i = 0; i < n; i++) {
    SubEntry *subs = NULL; int k = sb_stream_subs(&ss[i], &subs);
    if (k <= 0) anyUnknown = 1; else if (prefsubs_list_ok(subs, k)) anyOk = 1;
    free(subs);
  }
  return !anyOk && !anyUnknown;
}

int nosub_stream_missing(const Stream *s) {
  return prefsubs_only() && s && !prefsubs_stream_ok(s);
}

const char *nosub_reason(int lookup_failed, int total_subtitles) {
  if (lookup_failed) return "addon_error_or_timeout";
  if (total_subtitles <= 0) return "no_subtitles_returned";
  return "only_non_preferred_languages";
}

void nosub_safe_name(const char *in, const char *fallback, char *out, size_t cap) {
  if (!out || !cap) return;
  out[0] = 0;
  const char *fb = fallback && fallback[0] ? fallback : "stream";
  if (!in || !*in) { snprintf(out, cap, "%s", fb); return; }
  if (strstr(in, "://") || strstr(in, "token=") || strchr(in, '?') || strchr(in, '#')) {
    snprintf(out, cap, "%s", fb); return;
  }
  size_t n = 0;
  for (; in[n] && n + 1 < cap; n++) {
    char c = in[n];
    out[n] = (c == '\n' || c == '\r' || c == '\t') ? ' ' : c;
  }
  out[n] = 0;
  if (!out[0]) snprintf(out, cap, "%s", fb);
}

void nosub_snap_clear(NosubSnap *s) { if (s) memset(s, 0, sizeof *s); }

void nosub_snap_add_lang(NosubSnap *s, const char *lang) {
  if (!s || !lang || !*lang) return;
  for (int i = 0; i < s->navail; i++) if (!strcasecmp(s->available[i], lang)) return;
  if (s->navail >= NOSUB_LANG_MAX) return;
  snprintf(s->available[s->navail++], sizeof s->available[0], "%s", lang);
}

void nosub_snap_add_addon(NosubSnap *s, const char *name) {
  if (!s || !name || !*name) return;
  for (int i = 0; i < s->naddons; i++) if (!strcmp(s->addons[i], name)) return;
  if (s->naddons >= NOSUB_ADDON_MAX) return;
  snprintf(s->addons[s->naddons++], sizeof s->addons[0], "%s", name);
}

void nosub_snap_prefs(NosubSnap *s) {
  if (!s) return;
  s->npref = 0;
  prefsubs_ensure();
  for (int i = 0; i < 3; i++) {
    const char *p = prefsubs_at(i);
    if (p && p[0]) snprintf(s->preferred[s->npref++], sizeof s->preferred[0], "%s", p);
  }
}

static void take_subs(NosubSnap *s, const Stream *st) {
  if (!s || !st) return;
  SubEntry *subs = NULL; int n = sb_stream_subs(st, &subs);
  s->total_subtitles += n;
  for (int i = 0; i < n; i++) {
    nosub_snap_add_lang(s, subs[i].lang);
    if (subs[i].addon[0]) nosub_snap_add_addon(s, subs[i].addon);
  }
  free(subs);
  if (st->addon[0]) nosub_snap_add_addon(s, st->addon);
}

void nosub_snap_from_streams(NosubSnap *s, const Stream *ss, int n, int streams_done) {
  if (!s) return;
  nosub_snap_prefs(s);
  s->lookup_failed = streams_done && n <= 0;
  if (!ss || n <= 0) return;
  for (int i = 0; i < n; i++) take_subs(s, &ss[i]);
  if (!s->source_addon[0] && ss[0].addon[0]) snprintf(s->source_addon, sizeof s->source_addon, "%s", ss[0].addon);
  if (!s->source_name[0]) nosub_safe_name(ss[0].name, ss[0].addon, s->source_name, sizeof s->source_name);
}

void nosub_snap_from_stream(NosubSnap *s, const Stream *st) {
  if (!s || !st) return;
  nosub_snap_prefs(s);
  take_subs(s, st);
  snprintf(s->source_addon, sizeof s->source_addon, "%s", st->addon);
  nosub_safe_name(st->name, st->addon, s->source_name, sizeof s->source_name);
}

void nosub_lang_canon(const char *in, char *out, size_t cap) {
  if (!out || !cap) return;
  out[0] = 0;
  if (!in || !*in) return;
  size_t n = 0;
  for (; in[n] && in[n] != '-' && in[n] != '_' && n + 1 < cap && n < 15; n++) {
    char c = in[n];
    out[n] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
  }
  out[n] = 0;
  if (!strcmp(out, "ro") || !strcmp(out, "ron")) snprintf(out, cap, "rum");
  else if (!strcmp(out, "en")) snprintf(out, cap, "eng");
}

int nosub_lang_preferred(const char *lang) {
  if (!lang || !*lang || !prefsubs_only()) return 0;
  if (prefsubs_ok(lang)) return 1;
  char a[16]; nosub_lang_canon(lang, a, sizeof a);
  prefsubs_ensure();
  for (int i = 0; i < 3; i++) {
    const char *p = prefsubs_at(i);
    char b[16];
    if (!p || !p[0]) continue;
    nosub_lang_canon(p, b, sizeof b);
    if (a[0] && !strcmp(a, b)) return 1;
  }
  return 0;
}

int nosub_any_preferred(const char *const *langs, int n) {
  if (!langs || n <= 0) return 0;
  for (int i = 0; i < n; i++) if (nosub_lang_preferred(langs[i])) return 1;
  return 0;
}

void nosub_play_reset(NosubPlay *p) { if (p) memset(p, 0, sizeof *p); }

void nosub_play_arm(NosubPlay *p, const char *item_id, const char *video_id, double now) {
  if (!p) return;
  nosub_play_reset(p);
  p->armed = 1; p->t0 = now;
  snprintf(p->item_id, sizeof p->item_id, "%s", item_id ? item_id : "");
  snprintf(p->video_id, sizeof p->video_id, "%s", video_id ? video_id : "");
}

int nosub_lists_settled(int ext_loading, int adx_loading, int emb_known, double elapsed) {
  if (elapsed >= NOSUB_SETTLE_S) return 1;
  return !ext_loading && !adx_loading && emb_known;
}

int nosub_play_decide(NosubPlay *p, int pref_hit, int lists_done, double now) {
  if (!p || !p->armed || p->decided) return 0;
  if (pref_hit) { p->decided = 1; return 1; }
  if (!lists_done && now - p->t0 < NOSUB_SETTLE_S) return 0;
  p->decided = 1;
  return 2;
}
