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

void nosubok_norm(const char *id, char *out, size_t cap) {
  if (!out || !cap) return;
  out[0] = 0;
  if (!id || !*id) return;
  snprintf(out, cap, "%s", id);
  if (!strncmp(out, "tt", 2)) { char *c = strchr(out, ':'); if (c) *c = 0; }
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
