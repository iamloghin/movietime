#include "core/movietime.h"
#include "core/net.h"
#include "core/store.h"
#include "core/json.h"
#include "core/i18n.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>

static void boards_changed(void) {
  extern void lib_invalidate(void) __attribute__((weak));
  extern void app_refresh_boards(void) __attribute__((weak));
  extern int i18n_init(const char *assetDir, const char *lang) __attribute__((weak));
  extern const char *plat_asset_dir(void) __attribute__((weak));
  extern void text_set_rtl(int on) __attribute__((weak));
  extern int i18n_rtl(void) __attribute__((weak));
  if (lib_invalidate) lib_invalidate();
  if (i18n_init && plat_asset_dir) {
    const char *ui = store_get("uiLang", "auto");
    i18n_init(plat_asset_dir(), ui && *ui ? ui : "auto");
    if (text_set_rtl && i18n_rtl) text_set_rtl(i18n_rtl());
  }
  if (app_refresh_boards) app_refresh_boards();
}

static char profileId[32], displayName[160];
static int allowEdits = 1, applying, settingsDirty;
static double cinemaAt;
static ItemList cinema;
static int avKind, avLoaded;
static char avId[32];
static char *avData;
static unsigned avSerial = 1;
/* Preset list: id, label, drawn-face kind (-1 when a picture URL is used), optional URL.
   A later Origin set drops in here; the picker reads count/id/label/url and does not assume 12 faces. */
static const struct { const char *id, *lb, *url; int kind; } PRESETS[] = {
  { "fox", "Fox", "", 4 }, { "owl", "Owl", "", 7 }, { "cat", "Cat", "", 0 }, { "robot", "Robot", "", 15 },
  { "dog", "Dog", "", 1 }, { "bear", "Bear", "", 2 }, { "rabbit", "Rabbit", "", 3 }, { "panda", "Panda", "", 5 },
  { "frog", "Frog", "", 6 }, { "penguin", "Penguin", "", 8 }, { "mouse", "Mouse", "", 9 }, { "koala", "Koala", "", 11 }
};
#define NPRESET ((int)(sizeof PRESETS / sizeof PRESETS[0]))
typedef struct { char id[SB_ID], status[16], date[16]; int hide, have; } CinNote;
static CinNote cinNote[64];
static int nCinNote;
static char lookId[SB_ID];
static int looking;
static double watchDelta;
static char telSubLang[24], telSubLabel[96], telAddon[96], telSource[160], telQuality[48];
static char histId[SB_ID], histType[16], histName[256], histPoster[512], histVid[SB_VID];
static int histSeason, histEpisode, histTimes, histCompleted;
static double histOff, histDur;
static int histPending;

static const char *js_either(const cJSON *o, const char *a, const char *b, const char *def) {
  const char *v = js_str(o, a, NULL); if (v) return v; return js_str(o, b, def);
}
static int js_bool_either(const cJSON *o, const char *a, const char *b, int def) {
  const cJSON *v = o ? cJSON_GetObjectItemCaseSensitive(o, a) : NULL;
  if (!v && o) v = cJSON_GetObjectItemCaseSensitive(o, b);
  if (cJSON_IsBool(v)) return cJSON_IsTrue(v);
  if (cJSON_IsNumber(v)) return v->valuedouble != 0;
  return def;
}
static double js_num_either(const cJSON *o, const char *a, const char *b, double def) {
  const cJSON *v = o ? cJSON_GetObjectItemCaseSensitive(o, a) : NULL;
  if (!v && o) v = cJSON_GetObjectItemCaseSensitive(o, b);
  if (cJSON_IsNumber(v)) return v->valuedouble;
  if (cJSON_IsString(v) && v->valuestring) return atof(v->valuestring);
  return def;
}
static void copy(char *d, size_t cap, const char *s) { if (!cap) return; if (!s) { d[0] = 0; return; } size_t n = strlen(s); if (n >= cap) n = cap - 1; memcpy(d, s, n); d[n] = 0; }

int mt_norm_id(const char *in, char *out, size_t cap) {
  if (!out || !cap) return 0; out[0] = 0; if (!in) return 0;
  size_t n = 0;
  for (; *in && n + 1 < cap; in++) {
    unsigned char c = (unsigned char)*in;
    if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 32);
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) out[n++] = (char)c;
  }
  out[n] = 0; return n > 0;
}

int mt_connected(void) { return mt_profile_id()[0] != 0; }
const char *mt_profile_id(void) {
  if (!profileId[0]) { char n[32]; if (mt_norm_id(store_get("userProfileId", ""), n, sizeof n)) copy(profileId, sizeof profileId, n); }
  return profileId;
}
const char *mt_display_name(void) { if (!displayName[0]) copy(displayName, sizeof displayName, store_get("mtDisplayName", "")); return displayName[0] ? displayName : mt_profile_id(); }
int mt_allow_plugin_edits(void) { const char *v = store_get("mtAllowPluginEdits", NULL); if (v) return strcmp(v, "false") != 0; return allowEdits; }

static int utf8_chars(const char *s) { int n = 0; for (; s && *s; s++) if (((unsigned char)*s & 0xC0) != 0x80) n++; return n; }
int mt_name_ok(const char *in, char *out, size_t cap) {
  if (!out || !cap) return 0; out[0] = 0; if (!in) return 0;
  while (*in && (unsigned char)*in <= 32) in++;
  size_t n = strlen(in); while (n && (unsigned char)in[n - 1] <= 32) n--;
  if (!n || n + 1 > cap) return 0;
  memcpy(out, in, n); out[n] = 0;
  int c = utf8_chars(out); return c >= 1 && c <= 32;
}
int mt_preset_count(void) { return NPRESET; }
const char *mt_preset_id(int i) { return i >= 0 && i < NPRESET ? PRESETS[i].id : ""; }
const char *mt_preset_label(int i) { return i >= 0 && i < NPRESET ? PRESETS[i].lb : ""; }
const char *mt_preset_url(int i) { return i >= 0 && i < NPRESET ? PRESETS[i].url : ""; }
int mt_preset_kind(const char *id) { if (!id) return -1; for (int i = 0; i < NPRESET; i++) if (!strcmp(PRESETS[i].id, id)) return PRESETS[i].kind; return -1; }
int mt_preset_known(const char *id) { if (!id || !id[0]) return 0; for (int i = 0; i < NPRESET; i++) if (!strcmp(PRESETS[i].id, id)) return 1; return 0; }

static void av_persist(void) {
  store_set("mtAvatarKind", avKind == MT_AV_PRESET ? "preset" : avKind == MT_AV_IMAGE ? "image" : "");
  store_set("mtAvatarId", avId);
  if (avKind == MT_AV_IMAGE && avData) store_set("mtAvatarData", avData); else store_remove("mtAvatarData");
}
static void av_clear(int persist) {
  avKind = MT_AV_NONE; avId[0] = 0; free(avData); avData = NULL; avSerial++;
  if (persist) av_persist();
}
static void av_load(void) {
  if (avLoaded) return; avLoaded = 1;
  const char *k = store_get("mtAvatarKind", "");
  if (!strcmp(k, "preset")) { const char *id = store_get("mtAvatarId", ""); if (id && id[0]) { avKind = MT_AV_PRESET; copy(avId, sizeof avId, id); } }
  else if (!strcmp(k, "image")) { const char *d = store_get("mtAvatarData", ""); if (d && !strncmp(d, "data:", 5)) { avKind = MT_AV_IMAGE; avData = strdup(d); } }
}
static void apply_avatar(const cJSON *av) {
  avLoaded = 1; av_clear(0);
  if (av && !cJSON_IsNull(av) && cJSON_IsObject(av)) {
    const char *kind = js_either(av, "kind", "type", "");
    if (!strcmp(kind, "preset")) { const char *id = js_str(av, "id", ""); if (id && id[0]) { avKind = MT_AV_PRESET; copy(avId, sizeof avId, id); } }
    else if (!strcmp(kind, "image")) { const char *d = js_either(av, "data_url", "dataUrl", ""); if (d && !strncmp(d, "data:", 5)) { avKind = MT_AV_IMAGE; avData = strdup(d); } }
  }
  av_persist();
}
int mt_avatar_kind(void) { av_load(); return avKind; }
const char *mt_avatar_id(void) { av_load(); return avId; }
const char *mt_avatar_data_url(void) { av_load(); return avData ? avData : ""; }
unsigned mt_avatar_serial(void) { av_load(); return avSerial; }

int mt_lang_match(const char *a, const char *b) {
  if (!a || !b || !*a || !*b) return 0;
  char x[16], y[16];
  /* local canon so tests need no subs.c */
  const char *A = a, *B = b;
  if (!strcasecmp(a, "ro") || !strcasecmp(a, "ron") || !strcasecmp(a, "rum") || !strncasecmp(a, "ro-", 3)) A = "rum";
  else if (!strcasecmp(a, "en") || !strcasecmp(a, "eng") || !strncasecmp(a, "en-", 3)) A = "eng";
  if (!strcasecmp(b, "ro") || !strcasecmp(b, "ron") || !strcasecmp(b, "rum") || !strncasecmp(b, "ro-", 3)) B = "rum";
  else if (!strcasecmp(b, "en") || !strcasecmp(b, "eng") || !strncasecmp(b, "en-", 3)) B = "eng";
  copy(x, sizeof x, A); copy(y, sizeof y, B);
  for (char *p = x; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
  for (char *p = y; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
  return !strcmp(x, y);
}

void mt_sanitize_source(const char *in, char *out, size_t cap) {
  if (!out || !cap) return; out[0] = 0; if (!in) return;
  if (strstr(in, "http://") || strstr(in, "https://") || strstr(in, "magnet:") || strstr(in, "token=") || strstr(in, "api_key") || strstr(in, "apikey")) {
    copy(out, cap, "stream"); return;
  }
  copy(out, cap, in);
  /* drop a trailing query or path that looks like a secret */
  char *q = strchr(out, '?'); if (q) *q = 0;
}

static void apply_lang_list(const cJSON *arr) {
  if (!cJSON_IsArray(arr)) return;
  const char *keys[3] = { "prefSub1", "prefSub2", "prefSub3" };
  int i = 0; const cJSON *e;
  cJSON_ArrayForEach(e, arr) {
    if (i >= 3) break;
    if (!cJSON_IsString(e) || !e->valuestring || !e->valuestring[0]) continue;
    store_set(keys[i++], e->valuestring);
  }
  for (; i < 3; i++) store_set(keys[i], "");
  if (store_get("prefSub1", "")[0]) store_set("subsLang", store_get("prefSub1", "eng"));
}

static int size_index_for(int pct) {
  static const int S[] = { 72, 80, 100, 120, 140, 160, 180, 200, 225, 250, 300 };
  int best = 2, bd = 9999;
  for (int i = 0; i < 11; i++) { int d = S[i] > pct ? S[i] - pct : pct - S[i]; if (d < bd) { bd = d; best = i; } }
  return best;
}

static void apply_settings(const cJSON *s) {
  if (!s) return;
  applying = 1;
  const char *ui = js_either(s, "interface_language", "interfaceLanguage", NULL);
  if (ui && *ui) store_set("uiLang", ui);
  const cJSON *langs = cJSON_GetObjectItemCaseSensitive(s, "preferred_subtitle_languages");
  if (!langs) langs = cJSON_GetObjectItemCaseSensitive(s, "preferredSubtitleLanguages");
  apply_lang_list(langs);
  if (cJSON_GetObjectItemCaseSensitive(s, "only_preferred_subtitles") || cJSON_GetObjectItemCaseSensitive(s, "onlyPreferredSubtitles"))
    store_set("prefSubOnly", js_bool_either(s, "only_preferred_subtitles", "onlyPreferredSubtitles", 0) ? "true" : "false");
  if (cJSON_GetObjectItemCaseSensitive(s, "continuous_subtitle_autosync") || cJSON_GetObjectItemCaseSensitive(s, "continuousSubtitleAutosync"))
    store_set("subsContSync", js_bool_either(s, "continuous_subtitle_autosync", "continuousSubtitleAutosync", 0) ? "true" : "false");
  const char *aud = js_either(s, "default_audio_language", "defaultAudioLanguage", NULL);
  if (aud && *aud) { store_set("defaultAudioTrack", aud); store_set("enableDefaultAudioTrack", "true"); }
  if (cJSON_GetObjectItemCaseSensitive(s, "autoplay_next") || cJSON_GetObjectItemCaseSensitive(s, "autoplayNext"))
    store_set("enableNextVideo", js_bool_either(s, "autoplay_next", "autoplayNext", 1) ? "true" : "false");
  if (cJSON_GetObjectItemCaseSensitive(s, "binge_watching") || cJSON_GetObjectItemCaseSensitive(s, "bingeWatching"))
    store_set("bingeWatch", js_bool_either(s, "binge_watching", "bingeWatching", 1) ? "true" : "false");
  double sz = js_num_either(s, "subtitles_size", "subtitlesSize", -1);
  if (sz > 0) { char b[8]; snprintf(b, sizeof b, "%d", size_index_for((int)sz)); store_set("subtitleSize", b); }
  if (cJSON_GetObjectItemCaseSensitive(s, "subtitles_offset") || cJSON_GetObjectItemCaseSensitive(s, "subtitlesOffset")) {
    int off = (int)js_num_either(s, "subtitles_offset", "subtitlesOffset", 8);
    if (off < 2) off = 2;
    if (off > 30) off = 30;
    char b[8]; snprintf(b, sizeof b, "%d", off); store_set("subsPosPct", b);
  }
  const char *tc = js_either(s, "subtitles_text_color", "subtitlesTextColor", NULL);
  if (tc && tc[0] == '#' && strlen(tc) >= 7) { char c[8]; snprintf(c, sizeof c, "%.7s", tc); store_set("subsColor", c); }
  const char *oc = js_either(s, "subtitles_outline_color", "subtitlesOutlineColor", NULL);
  if (oc && oc[0] == '#' && strlen(oc) >= 7) { char c[8]; snprintf(c, sizeof c, "%.7s", oc); store_set("subsOutlineColor", c); }
  const char *bc = js_either(s, "subtitles_background_color", "subtitlesBackgroundColor", NULL);
  if (bc && bc[0] == '#' && strlen(bc) >= 7) { char c[8]; snprintf(c, sizeof c, "%.7s", bc); store_set("subsBgColor", c); }
  if (cJSON_GetObjectItemCaseSensitive(s, "subtitles_bold") || cJSON_GetObjectItemCaseSensitive(s, "subtitlesBold"))
    store_set("subsBold", js_bool_either(s, "subtitles_bold", "subtitlesBold", 0) ? "true" : "false");
  int bgOn = js_bool_either(s, "subtitles_background_enabled", "subtitlesBackgroundEnabled", -1);
  const char *bgStyle = js_either(s, "subtitles_background_style", "subtitlesBackgroundStyle", NULL);
  double op = js_num_either(s, "subtitles_background_opacity", "subtitlesBackgroundOpacity", -1);
  if (bgOn == 0 || (bgStyle && !strcmp(bgStyle, "none"))) store_set("subsBgStyle", "0");
  else if (bgStyle && (!strcmp(bgStyle, "solid") || !strcmp(bgStyle, "box"))) store_set("subsBgStyle", "1");
  else if (bgOn == 1 || (bgStyle && *bgStyle) || op >= 0) store_set("subsBgStyle", op >= 80 ? "1" : ".6");
  applying = 0;
}

static cJSON *plugin_to_addon(const cJSON *p) {
  const char *url = js_either(p, "transportUrl", "transport_url", NULL);
  if (!url) url = js_either(p, "manifestUrl", "manifest_url", NULL);
  if (!url || !*url) return NULL;
  cJSON *ad = cJSON_CreateObject();
  cJSON_AddStringToObject(ad, "transportUrl", url);
  const cJSON *man = js_obj(p, "manifest");
  if (man) cJSON_AddItemToObject(ad, "manifest", cJSON_Duplicate(man, 1));
  else { cJSON *m = cJSON_CreateObject(); const char *nm = js_str(p, "name", "Addon"); cJSON_AddStringToObject(m, "name", nm); cJSON_AddItemToObject(ad, "manifest", m); }
  cJSON *flags = cJSON_CreateObject(); cJSON_AddBoolToObject(flags, "official", 0); cJSON_AddItemToObject(ad, "flags", flags);
  return ad;
}

static void apply_plugins(const cJSON *arr) {
  if (!cJSON_IsArray(arr)) return;
  cJSON *out = cJSON_CreateArray();
  const cJSON *p;
  /* keep sort_order if present: simple insertion by sort_order */
  int n = cJSON_GetArraySize(arr);
  int *ord = calloc((size_t)(n ? n : 1), sizeof *ord);
  const cJSON **ps = calloc((size_t)(n ? n : 1), sizeof *ps);
  int k = 0;
  cJSON_ArrayForEach(p, arr) { if (k < n) { ps[k] = p; ord[k] = (int)js_num_either(p, "sort_order", "sortOrder", k); k++; } }
  for (int a = 1; a < k; a++) for (int c = a; c > 0 && ord[c] < ord[c - 1]; c--) { int t = ord[c]; ord[c] = ord[c - 1]; ord[c - 1] = t; const cJSON *q = ps[c]; ps[c] = ps[c - 1]; ps[c - 1] = q; }
  for (int i = 0; i < k; i++) {
    if (!js_bool_either(ps[i], "enabled", "enabled", 1)) continue;
    cJSON *ad = plugin_to_addon(ps[i]); if (ad) cJSON_AddItemToArray(out, ad);
  }
  free(ord); free(ps);
  store_set_node("addons", out);
  { extern void sb_meta_system_sync(void) __attribute__((weak)); if (sb_meta_system_sync) sb_meta_system_sync(); }
}

static void lib_put_hist(const cJSON *h) {
  const char *id = js_either(h, "item_id", "itemId", NULL); if (!id || !*id) id = js_str(h, "id", NULL); if (!id || !*id) return;
  cJSON *lib = store_node("lib"); if (!cJSON_IsObject(lib)) { lib = cJSON_CreateObject(); store_set_node("lib", lib); }
  cJSON *it = cJSON_GetObjectItemCaseSensitive(lib, id);
  if (!it) {
    it = cJSON_CreateObject();
    cJSON_AddStringToObject(it, "_id", id);
    cJSON_AddBoolToObject(it, "removed", 1); cJSON_AddBoolToObject(it, "temp", 1);
    cJSON_AddItemToObject(lib, id, it);
  }
  const char *nm = js_either(h, "name", "title", ""); if (nm && *nm) { cJSON_DeleteItemFromObjectCaseSensitive(it, "name"); cJSON_AddStringToObject(it, "name", nm); }
  const char *ty = js_either(h, "item_type", "itemType", "movie");
  cJSON_DeleteItemFromObjectCaseSensitive(it, "type"); cJSON_AddStringToObject(it, "type", ty);
  const char *po = js_str(h, "poster", ""); if (po && *po) { cJSON_DeleteItemFromObjectCaseSensitive(it, "poster"); cJSON_AddStringToObject(it, "poster", po); }
  cJSON *s = cJSON_GetObjectItemCaseSensitive(it, "state"); if (!s) { s = cJSON_CreateObject(); cJSON_AddItemToObject(it, "state", s); }
  double off = js_num_either(h, "time_offset", "timeOffset", 0), dur = js_num_either(h, "duration", "duration", 0);
  cJSON_DeleteItemFromObjectCaseSensitive(s, "timeOffset"); cJSON_AddNumberToObject(s, "timeOffset", off);
  cJSON_DeleteItemFromObjectCaseSensitive(s, "duration"); cJSON_AddNumberToObject(s, "duration", dur);
  const char *vid = js_either(h, "video_id", "videoId", id);
  cJSON_DeleteItemFromObjectCaseSensitive(s, "video_id"); cJSON_AddStringToObject(s, "video_id", vid);
  int tw = (int)js_num_either(h, "times_watched", "timesWatched", 0);
  cJSON_DeleteItemFromObjectCaseSensitive(s, "timesWatched"); cJSON_AddNumberToObject(s, "timesWatched", tw);
  const char *st = js_either(h, "watch_status", "watchStatus", "");
  int done = js_bool_either(h, "completed", "completed", 0) || !strcmp(st, "completed");
  if (done) { cJSON_DeleteItemFromObjectCaseSensitive(s, "flaggedWatched"); cJSON_AddNumberToObject(s, "flaggedWatched", 1); if (tw < 1) { cJSON_DeleteItemFromObjectCaseSensitive(s, "timesWatched"); cJSON_AddNumberToObject(s, "timesWatched", 1); } }
  const char *lw = js_either(h, "last_watched_at", "lastWatchedAt", NULL);
  if (!lw) lw = js_either(h, "updated_at", "updatedAt", NULL);
  if (done && dur > 0) { off = dur; cJSON_DeleteItemFromObjectCaseSensitive(s, "timeOffset"); cJSON_AddNumberToObject(s, "timeOffset", off); }
  if (lw) { cJSON_DeleteItemFromObjectCaseSensitive(s, "lastWatched"); cJSON_AddStringToObject(s, "lastWatched", lw); cJSON_DeleteItemFromObjectCaseSensitive(it, "_mtime"); cJSON_AddStringToObject(it, "_mtime", lw); }
  else { char iso[40]; time_t t = time(NULL); struct tm tm; gmtime_r(&t, &tm); strftime(iso, sizeof iso, "%Y-%m-%dT%H:%M:%S.000Z", &tm);
    cJSON_DeleteItemFromObjectCaseSensitive(it, "_mtime"); cJSON_AddStringToObject(it, "_mtime", iso); }
}

static void apply_history(const cJSON *arr) {
  if (!cJSON_IsArray(arr)) return;
  const cJSON *h; cJSON_ArrayForEach(h, arr) lib_put_hist(h);
  store_set_node("lib", store_node("lib"));
}

int mt_apply_bootstrap(const cJSON *j) {
  if (!j) return 0;
  const cJSON *pr = js_obj(j, "profile"); if (!pr) pr = j;
  const char *id = js_either(pr, "user_profile_id", "userProfileId", NULL);
  char n[32]; if (id && mt_norm_id(id, n, sizeof n)) copy(profileId, sizeof profileId, n);
  const char *dn = js_either(pr, "display_name", "displayName", "");
  copy(displayName, sizeof displayName, dn);
  allowEdits = js_bool_either(pr, "allow_user_plugin_edits", "allowUserPluginEdits", 1);
  store_set("mtAllowPluginEdits", allowEdits ? "true" : "false");
  if (displayName[0]) store_set("mtDisplayName", displayName);
  { const cJSON *av = cJSON_GetObjectItemCaseSensitive(pr, "avatar"); if (av) apply_avatar(av); }
  apply_settings(js_obj(j, "settings"));
  apply_plugins(js_arr(j, "plugins"));
  apply_history(js_arr(j, "history"));
  { char csv[200]; if (mt_rating_sources_csv(j, csv, sizeof csv)) {
      extern void ratings_pref_apply(const char *) __attribute__((weak));
      if (ratings_pref_apply) ratings_pref_apply(csv); else store_set("ratingSources", csv); } }
  { extern void sb_meta_system_sync(void) __attribute__((weak)); if (sb_meta_system_sync) sb_meta_system_sync(); }
  store_flush();
  boards_changed();
  return 1;
}

static CinNote *cin_slot(const char *id, int create) {
  if (!id || !*id) return NULL;
  for (int i = 0; i < nCinNote; i++) if (!strcmp(cinNote[i].id, id)) return &cinNote[i];
  if (!create || nCinNote >= 64) return NULL;
  CinNote *s = &cinNote[nCinNote++]; memset(s, 0, sizeof *s); copy(s->id, sizeof s->id, id); return s;
}
void mt_cinema_note(const cJSON *m) {
  if (!m) return;
  const char *id = js_str(m, "id", ""); if (!id[0]) id = js_either(m, "imdb_id", "imdbId", ""); if (!id[0]) return;
  CinNote *s = cin_slot(id, 1); if (!s) return;
  const char *st = js_either(m, "digital_status", "digitalStatus", "unknown");
  const char *dt = js_either(m, "digital_release_date", "digitalReleaseDate", "");
  copy(s->status, sizeof s->status, st && *st ? st : "unknown");
  copy(s->date, sizeof s->date, dt ? dt : "");
  s->hide = 0; s->have = 1;
}
void mt_cinema_mark_missing(const char *id) {
  CinNote *s = cin_slot(id, 1); if (!s) return; s->hide = 1; s->have = 0; s->status[0] = s->date[0] = 0;
}
static int ymd_ok(const char *s, int *y, int *m, int *d) {
  return s && sscanf(s, "%d-%d-%d", y, m, d) == 3 && *y >= 1900 && *m >= 1 && *m <= 12 && *d >= 1 && *d <= 31;
}
static void fmt_day(const char *iso, int romanian, char *out, size_t cap) {
  static const char *RO[] = { "ian.", "feb.", "mar.", "apr.", "mai", "iun.", "iul.", "aug.", "sep.", "oct.", "nov.", "dec." };
  static const char *EN[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
  int y = 0, m = 0, d = 0; out[0] = 0; if (!ymd_ok(iso, &y, &m, &d)) return;
  snprintf(out, cap, "%d %s %d", d, romanian ? RO[m - 1] : EN[m - 1], y);
}
int mt_cinema_label(const char *id, int romanian, char *out, int cap) {
  if (!out || cap < 8) return 0; out[0] = 0;
  CinNote *s = cin_slot(id, 0); if (!s || s->hide || !s->have) return 0;
  char day[32]; fmt_day(s->date, romanian, day, sizeof day);
  if (!strcmp(s->status, "released") && day[0])
    snprintf(out, (size_t)cap, romanian ? "În cinematografe · disponibil digital din %s" : "In cinemas · available digitally from %s", day);
  else if (!strcmp(s->status, "announced") && day[0])
    snprintf(out, (size_t)cap, romanian ? "În cinematografe · lansare digitală pe %s" : "In cinemas · digital release on %s", day);
  else
    snprintf(out, (size_t)cap, "%s", romanian ? "În cinematografe · lansare digitală neanunțată" : "In cinemas · digital release unannounced");
  return 1;
}

int mt_parse_cinema(const cJSON *j, ItemList *out) {
  memset(out, 0, sizeof *out);
  const cJSON *metas = js_arr(j, "metas"); if (!metas) return 0;
  int n = cJSON_GetArraySize(metas); if (n <= 0) return 0; if (n > 40) n = 40;
  out->items = calloc((size_t)n, sizeof(Item)); if (!out->items) return 0;
  const cJSON *m; int k = 0;
  cJSON_ArrayForEach(m, metas) {
    if (k >= n) break;
    const char *id = js_str(m, "id", ""); if (!id[0]) continue;
    Item *it = &out->items[k++];
    copy(it->id, sizeof it->id, id); copy(it->type, sizeof it->type, js_str(m, "type", "movie"));
    copy(it->name, sizeof it->name, js_str(m, "name", "")); copy(it->poster, sizeof it->poster, js_str(m, "poster", ""));
    copy(it->background, sizeof it->background, js_str(m, "background", ""));
    copy(it->description, sizeof it->description, js_str(m, "description", ""));
    copy(it->metaLine, sizeof it->metaLine, js_str(m, "releaseInfo", ""));
    copy(it->videoId, sizeof it->videoId, id);
    mt_cinema_note(m);
  }
  out->n = k; return k;
}

static void on_boot(int st, const unsigned char *b, size_t n, void *ud) {
  (void)n; MtCb *box = ud; MtCb cb = box ? box[0] : NULL; void *u = box ? (void *)box[1] : NULL; free(box);
  cJSON *j = (st == 200 && b) ? net_json(b) : NULL;
  if (st == 200 && j && mt_apply_bootstrap(j)) { mt_remember_id(); if (cb) cb(1, NULL, u); }
  else {
    const char *err = st == 404 ? "Profile not found" : st == 0 ? "No connection" : "Could not load profile";
    if (j) { const char *e = js_str(j, "error", NULL); if (e) err = e; }
    if (!store_get("userProfileId", "")[0]) profileId[0] = 0;
    if (cb) cb(0, err, u);
  }
  net_json_free(j);
}

void mt_connect(const char *id, MtCb cb, void *ud) {
  char n[32]; if (!mt_norm_id(id, n, sizeof n)) { if (cb) cb(0, "Enter a profile ID", ud); return; }
  copy(profileId, sizeof profileId, n);
  char url[256], hdr[80]; snprintf(url, sizeof url, MT_BASE "/api/v1/profiles/%s/bootstrap", n);
  snprintf(hdr, sizeof hdr, "X-MovieTime-Profile: %s", n);
  MtCb *box = malloc(2 * sizeof(void *)); if (!box) { if (cb) cb(0, "No memory", ud); return; }
  box[0] = cb; box[1] = (MtCb)ud;
  net_get_hdr(url, hdr, on_boot, box);
}
void mt_bootstrap(MtCb cb, void *ud) {
  if (!mt_connected()) { if (cb) cb(0, "Not connected", ud); return; }
  mt_connect(mt_profile_id(), cb, ud);
}
void mt_disconnect(void) {
  profileId[0] = displayName[0] = 0; allowEdits = 1; watchDelta = 0; histPending = 0;
  av_clear(0); avLoaded = 1;
  store_remove("userProfileId"); store_remove("mtDisplayName"); store_remove("mtAllowPluginEdits");
  store_remove("mtAvatarKind"); store_remove("mtAvatarId"); store_remove("mtAvatarData");
  store_remove("ratingSources");
  store_remove("addons"); store_remove("lib"); store_flush();
}

int mt_apply_public_profile(const cJSON *j) {
  if (!j) return 0;
  const cJSON *pr = js_obj(j, "profile"); if (!pr) pr = j;
  const char *dn = js_either(pr, "display_name", "displayName", NULL);
  if (dn) { copy(displayName, sizeof displayName, dn); if (displayName[0]) store_set("mtDisplayName", displayName); }
  const cJSON *av = cJSON_GetObjectItemCaseSensitive(pr, "avatar");
  if (av) apply_avatar(av);
  store_flush();
  return 1;
}

typedef struct { MtCb cb; void *ud; } PatchBox;
static void on_patch(int st, const unsigned char *b, size_t n, void *ud) {
  (void)n; PatchBox *x = ud;
  cJSON *j = b ? net_json(b) : NULL;
  if (st == 200 && j && mt_apply_public_profile(j)) { if (x && x->cb) x->cb(1, NULL, x->ud); }
  else {
    const char *err = st == 0 ? "No connection" : st == 403 ? "Not allowed" : st == 404 ? "Profile not found" : st == 413 ? "Avatar is too large" : "Could not save profile";
    if (j) { const char *e = js_str(j, "error", NULL); if (e && *e) err = e; }
    if (x && x->cb) x->cb(0, err, x->ud);
  }
  net_json_free(j); free(x);
}
static void patch_profile(cJSON *o, MtCb cb, void *ud) {
  if (!mt_connected()) { cJSON_Delete(o); if (cb) cb(0, "Not connected", ud); return; }
  char *body = cJSON_PrintUnformatted(o); cJSON_Delete(o);
  PatchBox *box = malloc(sizeof *box); if (!box) { free(body); if (cb) cb(0, "No memory", ud); return; }
  box->cb = cb; box->ud = ud;
  char url[256], hdr[120]; snprintf(url, sizeof url, MT_BASE "/api/v1/profiles/%s", mt_profile_id());
  snprintf(hdr, sizeof hdr, "Content-Type: application/json\nX-MovieTime-Profile: %s", mt_profile_id());
  net_send("PATCH", url, hdr, body, body ? strlen(body) : 0, 15000, on_patch, box);
  free(body);
}
void mt_patch_name(const char *name, MtCb cb, void *ud) {
  char n[160]; if (!mt_name_ok(name, n, sizeof n)) { if (cb) cb(0, "Enter a name of 1 to 32 characters", ud); return; }
  cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "display_name", n); patch_profile(o, cb, ud);
}
void mt_patch_avatar_preset(const char *id, MtCb cb, void *ud) {
  if (!id || !id[0]) { if (cb) cb(0, "Unknown avatar", ud); return; }
  cJSON *o = cJSON_CreateObject(), *a = cJSON_CreateObject();
  cJSON_AddStringToObject(a, "kind", "preset"); cJSON_AddStringToObject(a, "id", id); cJSON_AddItemToObject(o, "avatar", a);
  patch_profile(o, cb, ud);
}
void mt_patch_avatar_clear(MtCb cb, void *ud) {
  cJSON *o = cJSON_CreateObject(); cJSON_AddNullToObject(o, "avatar"); patch_profile(o, cb, ud);
}
void mt_profile_hdr(char *out, size_t cap) {
  if (!out || !cap) return; out[0] = 0;
  if (mt_connected()) snprintf(out, cap, "X-MovieTime-Profile: %s", mt_profile_id());
}
int mt_rating_sources_csv(const cJSON *body, char *out, size_t cap) {
  if (!out || !cap) return 0; out[0] = 0; if (!body) return 0;
  const cJSON *pr = js_obj(body, "profile"); if (!pr) pr = body;
  const cJSON *arr = js_arr(pr, "rating_sources"); if (!arr) arr = js_arr(pr, "ratingSources");
  if (!arr) { const cJSON *st = js_obj(body, "settings"); if (st) { arr = js_arr(st, "rating_sources"); if (!arr) arr = js_arr(st, "ratingSources"); } }
  if (!arr) return 0;
  const cJSON *e; int n = 0;
  cJSON_ArrayForEach(e, arr) {
    if (!cJSON_IsString(e) || !e->valuestring || !e->valuestring[0]) continue;
    size_t u = strlen(out); if (u + strlen(e->valuestring) + 2 >= cap) break;
    snprintf(out + u, cap - u, "%s%s", n ? "," : "", e->valuestring); n++;
  }
  return n > 0;
}
void mt_patch_rating_sources(const char *csv, MtCb cb, void *ud) {
  cJSON *o = cJSON_CreateObject(), *a = cJSON_CreateArray();
  char buf[200]; snprintf(buf, sizeof buf, "%s", csv ? csv : "");
  for (char *p = buf; *p; ) { char *c = strchr(p, ','); if (c) *c = 0; if (*p) cJSON_AddItemToArray(a, cJSON_CreateString(p)); if (!c) break; p = c + 1; }
  cJSON_AddItemToObject(o, "rating_sources", a); patch_profile(o, cb, ud);
}

int mt_settings_key(const char *key) {
  static const char *K[] = { "uiLang", "prefSub1", "prefSub2", "prefSub3", "prefSubOnly", "subsContSync", "subsLang",
    "defaultAudioTrack", "subtitleSize", "subsPosPct", "subsColor", "subsOutlineColor", "subsBold", "subsBgStyle", "subsBgColor",
    "enableNextVideo", "bingeWatch", NULL };
  if (!key) return 0; for (int i = 0; K[i]; i++) if (!strcmp(K[i], key)) return 1; return 0;
}
void mt_settings_touch(const char *key) {
  if (applying || !mt_connected() || !mt_settings_key(key)) return;
  settingsDirty = 1;
}

static void put_settings(void) {
  if (!mt_connected()) return;
  static const int S[] = { 72, 80, 100, 120, 140, 160, 180, 200, 225, 250, 300 };
  int si = atoi(store_get("subtitleSize", "2")); if (si < 0 || si > 10) si = 2;
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "interface_language", store_get("uiLang", "auto"));
  cJSON_AddStringToObject(o, "interfaceLanguage", store_get("uiLang", "auto"));
  cJSON *langs = cJSON_CreateArray();
  for (int i = 0; i < 3; i++) { const char *k = i == 0 ? "prefSub1" : i == 1 ? "prefSub2" : "prefSub3"; const char *v = store_get(k, ""); if (v && *v) cJSON_AddItemToArray(langs, cJSON_CreateString(v)); }
  cJSON_AddItemToObject(o, "preferred_subtitle_languages", langs);
  cJSON_AddItemToObject(o, "preferredSubtitleLanguages", cJSON_Duplicate(langs, 1));
  int only = !strcmp(store_get("prefSubOnly", "false"), "true"), autos = !strcmp(store_get("subsContSync", "false"), "true");
  cJSON_AddBoolToObject(o, "only_preferred_subtitles", only); cJSON_AddBoolToObject(o, "onlyPreferredSubtitles", only);
  cJSON_AddBoolToObject(o, "continuous_subtitle_autosync", autos); cJSON_AddBoolToObject(o, "continuousSubtitleAutosync", autos);
  cJSON_AddStringToObject(o, "default_audio_language", store_get("defaultAudioTrack", "orig"));
  cJSON_AddStringToObject(o, "defaultAudioLanguage", store_get("defaultAudioTrack", "orig"));
  cJSON_AddNumberToObject(o, "subtitles_size", S[si]); cJSON_AddNumberToObject(o, "subtitlesSize", S[si]);
  cJSON_AddNumberToObject(o, "subtitles_offset", atoi(store_get("subsPosPct", "8")));
  cJSON_AddNumberToObject(o, "subtitlesOffset", atoi(store_get("subsPosPct", "8")));
  cJSON_AddStringToObject(o, "subtitles_text_color", store_get("subsColor", "#ffffff"));
  cJSON_AddStringToObject(o, "subtitlesTextColor", store_get("subsColor", "#ffffff"));
  int bold = !strcmp(store_get("subsBold", "false"), "true");
  cJSON_AddBoolToObject(o, "subtitles_bold", bold); cJSON_AddBoolToObject(o, "subtitlesBold", bold);
  cJSON_AddStringToObject(o, "subtitles_outline_color", store_get("subsOutlineColor", "#000000"));
  cJSON_AddStringToObject(o, "subtitlesOutlineColor", store_get("subsOutlineColor", "#000000"));
  const char *bg = store_get("subsBgStyle", "0");
  int on = strcmp(bg, "0") != 0;
  const char *style = !on ? "none" : !strcmp(bg, "1") ? "solid" : "semi-transparent";
  int opac = !on ? 0 : !strcmp(bg, "1") ? 100 : 60;
  cJSON_AddBoolToObject(o, "subtitles_background_enabled", on); cJSON_AddBoolToObject(o, "subtitlesBackgroundEnabled", on);
  cJSON_AddStringToObject(o, "subtitles_background_style", style); cJSON_AddStringToObject(o, "subtitlesBackgroundStyle", style);
  { const char *bc = store_get("subsBgColor", "#000000");
    cJSON_AddStringToObject(o, "subtitles_background_color", on ? bc : "");
    cJSON_AddStringToObject(o, "subtitlesBackgroundColor", on ? bc : ""); }
  cJSON_AddNumberToObject(o, "subtitles_background_opacity", opac); cJSON_AddNumberToObject(o, "subtitlesBackgroundOpacity", opac);
  cJSON_AddBoolToObject(o, "autoplay_next", !strcmp(store_get("enableNextVideo", "true"), "true"));
  cJSON_AddBoolToObject(o, "binge_watching", !strcmp(store_get("bingeWatch", "true"), "true"));
  char *body = cJSON_PrintUnformatted(o); cJSON_Delete(o);
  char url[256], hdr[120]; snprintf(url, sizeof url, MT_BASE "/api/v1/profiles/%s/settings", mt_profile_id());
  snprintf(hdr, sizeof hdr, "Content-Type: application/json\nX-MovieTime-Profile: %s", mt_profile_id());
  net_send("PUT", url, hdr, body, body ? strlen(body) : 0, 15000, NULL, NULL);
  free(body); settingsDirty = 0;
}

void mt_play_telemetry(const char *subLang, const char *subLabel, const char *addon, const char *source, const char *quality) {
  copy(telSubLang, sizeof telSubLang, subLang); copy(telSubLabel, sizeof telSubLabel, subLabel);
  copy(telAddon, sizeof telAddon, addon); mt_sanitize_source(source, telSource, sizeof telSource);
  copy(telQuality, sizeof telQuality, quality);
}
void mt_history_watch_tick(int playing, float dt) { if (playing && dt > 0 && dt < 1.5f) watchDelta += dt * 1000.0; }

static void on_hist(int st, const unsigned char *b, size_t n, void *ud) {
  (void)b; (void)n; (void)ud;
  if (st == 200) watchDelta = 0;
}

void mt_history_progress(const char *id, const char *type, const char *name, const char *poster,
                         const char *vid, int season, int episode, double offsetMs, double durationMs,
                         int completed, int timesWatched) {
  if (!mt_connected() || !id || !*id) return;
  copy(histId, sizeof histId, id); copy(histType, sizeof histType, type ? type : "movie");
  copy(histName, sizeof histName, name); copy(histPoster, sizeof histPoster, poster);
  copy(histVid, sizeof histVid, vid && *vid ? vid : id);
  histSeason = season; histEpisode = episode; histOff = offsetMs; histDur = durationMs;
  histCompleted = completed; histTimes = timesWatched; histPending = 1;
}
void mt_history_flush(void) {
  if (!histPending || !mt_connected()) return;
  const char *status = histCompleted || (histDur > 0 && histOff >= histDur * 0.9) ? "completed" : histOff > 0 ? "in_progress" : "not_started";
  cJSON *o = cJSON_CreateObject();
  int times = histTimes > 0 ? histTimes : (!strcmp(status, "completed") ? 1 : 0);
  int done = !strcmp(status, "completed");
  cJSON_AddStringToObject(o, "item_id", histId); cJSON_AddStringToObject(o, "itemId", histId);
  cJSON_AddStringToObject(o, "item_type", histType); cJSON_AddStringToObject(o, "itemType", histType);
  cJSON_AddStringToObject(o, "video_id", histVid); cJSON_AddStringToObject(o, "videoId", histVid);
  cJSON_AddStringToObject(o, "name", histName);
  if (histPoster[0]) cJSON_AddStringToObject(o, "poster", histPoster);
  cJSON_AddStringToObject(o, "watch_status", status); cJSON_AddStringToObject(o, "watchStatus", status);
  cJSON_AddBoolToObject(o, "completed", done);
  cJSON_AddNumberToObject(o, "times_watched", times); cJSON_AddNumberToObject(o, "timesWatched", times);
  cJSON_AddNumberToObject(o, "time_offset", histOff); cJSON_AddNumberToObject(o, "timeOffset", histOff);
  cJSON_AddNumberToObject(o, "duration", histDur);
  if (histSeason >= 0) cJSON_AddNumberToObject(o, "season", histSeason);
  if (histEpisode >= 0) cJSON_AddNumberToObject(o, "episode", histEpisode);
  cJSON_AddNumberToObject(o, "time_watched_delta_ms", watchDelta);
  if (telSubLang[0]) { cJSON_AddStringToObject(o, "subtitle_lang", telSubLang); cJSON_AddStringToObject(o, "subtitleLang", telSubLang); }
  if (telSubLabel[0]) { cJSON_AddStringToObject(o, "subtitle_label", telSubLabel); cJSON_AddStringToObject(o, "subtitleLabel", telSubLabel); }
  if (telAddon[0]) { cJSON_AddStringToObject(o, "source_addon", telAddon); cJSON_AddStringToObject(o, "sourceAddon", telAddon); }
  if (telSource[0]) { cJSON_AddStringToObject(o, "source_name", telSource); cJSON_AddStringToObject(o, "sourceName", telSource); }
  if (telQuality[0]) { cJSON_AddStringToObject(o, "source_quality", telQuality); cJSON_AddStringToObject(o, "sourceQuality", telQuality); }
  cJSON_AddStringToObject(o, "device_platform", MT_PLATFORM); cJSON_AddStringToObject(o, "devicePlatform", MT_PLATFORM);
  char *body = cJSON_PrintUnformatted(o); cJSON_Delete(o);
  char url[256], hdr[80]; snprintf(url, sizeof url, MT_BASE "/api/v1/profiles/%s/history/sync", mt_profile_id());
  mt_profile_hdr(hdr, sizeof hdr);
  net_post_hdr_t(url, body, "application/json", hdr, 15000, on_hist, NULL); free(body);
  histPending = 0;
}

int mt_missing_remembered(const char *titleId) {
  if (!titleId || !*titleId) return 0;
  cJSON *a = store_node("mtNoSubOk"); if (!cJSON_IsArray(a)) return 0;
  const cJSON *e; cJSON_ArrayForEach(e, a) if (cJSON_IsString(e) && !strcmp(e->valuestring, titleId)) return 1;
  return 0;
}
void mt_missing_remember(const char *titleId) {
  if (!titleId || !*titleId || mt_missing_remembered(titleId)) return;
  cJSON *a = store_node("mtNoSubOk"); if (!cJSON_IsArray(a)) { a = cJSON_CreateArray(); store_set_node("mtNoSubOk", a); }
  cJSON_AddItemToArray(a, cJSON_CreateString(titleId)); store_set_node("mtNoSubOk", a); store_flush();
}

void mt_subtitle_missing(const char *itemId, const char *videoId, const char *itemType, const char *title,
                         const char *reason, const char *action, const char *const *avail, int nAvail,
                         int totalSubs, const char *sourceAddon, const char *sourceName) {
  if (!mt_connected()) return;
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "item_id", itemId ? itemId : "");
  cJSON_AddStringToObject(o, "video_id", videoId ? videoId : "");
  cJSON_AddStringToObject(o, "item_type", itemType ? itemType : "movie");
  cJSON_AddStringToObject(o, "title", title ? title : "");
  cJSON *pref = cJSON_CreateArray();
  for (int i = 0; i < 3; i++) { const char *k = i == 0 ? "prefSub1" : i == 1 ? "prefSub2" : "prefSub3"; const char *v = store_get(k, ""); if (v && *v) cJSON_AddItemToArray(pref, cJSON_CreateString(v)); }
  cJSON_AddItemToObject(o, "preferred_languages", pref);
  cJSON *av = cJSON_CreateArray();
  for (int i = 0; i < nAvail; i++) if (avail && avail[i] && avail[i][0]) cJSON_AddItemToArray(av, cJSON_CreateString(avail[i]));
  cJSON_AddItemToObject(o, "available_languages", av);
  cJSON_AddNumberToObject(o, "total_subtitles_returned", totalSubs);
  cJSON_AddStringToObject(o, "reason", reason ? reason : "unknown");
  cJSON_AddStringToObject(o, "action", action ? action : "prompted");
  if (sourceAddon) cJSON_AddStringToObject(o, "source_addon", sourceAddon);
  char san[160]; mt_sanitize_source(sourceName, san, sizeof san); if (san[0]) cJSON_AddStringToObject(o, "source_name", san);
  cJSON_AddStringToObject(o, "device_platform", MT_PLATFORM); cJSON_AddStringToObject(o, "devicePlatform", MT_PLATFORM);
  char *body = cJSON_PrintUnformatted(o); cJSON_Delete(o);
  char url[256], hdr[80]; snprintf(url, sizeof url, MT_BASE "/api/v1/profiles/%s/subtitle-missing", mt_profile_id());
  mt_profile_hdr(hdr, sizeof hdr);
  net_post_hdr_t(url, body, "application/json", hdr, 15000, NULL, NULL); free(body);
}

static void on_cinema(int st, const unsigned char *b, size_t n, void *ud) {
  (void)n; (void)ud;
  cJSON *j = (st == 200 && b) ? net_json(b) : NULL;
  ItemList next; memset(&next, 0, sizeof next);
  if (j) mt_parse_cinema(j, &next);
  net_json_free(j);
  free(cinema.items); cinema = next;
  { extern void app_refresh_boards(void) __attribute__((weak)); if (app_refresh_boards) app_refresh_boards(); }
}
void mt_cinema_refresh(void) { cinemaAt = 0; char hdr[80]; mt_profile_hdr(hdr, sizeof hdr); if (hdr[0]) net_get_hdr(MT_BASE "/api/v1/catalog/in-cinema", hdr, on_cinema, NULL); else net_get(MT_BASE "/api/v1/catalog/in-cinema", on_cinema, NULL); }
static void on_cinema_one(int st, const unsigned char *b, size_t n, void *ud) {
  (void)n; (void)ud; looking = 0;
  if (st == 404) { mt_cinema_mark_missing(lookId); return; }
  cJSON *j = (st == 200 && b) ? net_json(b) : NULL;
  if (j) { if (js_str(j, "id", "")[0]) mt_cinema_note(j); else { const cJSON *m = js_obj(j, "meta"); if (m) mt_cinema_note(m); } }
  net_json_free(j);
}
void mt_cinema_lookup(const char *id) {
  if (!id || !*id) return;
  CinNote *s = cin_slot(id, 0); if (s && (s->have || s->hide)) return;
  if (looking && !strcmp(lookId, id)) return;
  copy(lookId, sizeof lookId, id); looking = 1;
  char url[256], hdr[80]; snprintf(url, sizeof url, MT_BASE "/api/v1/catalog/in-cinema/%s", id);
  mt_profile_hdr(hdr, sizeof hdr);
  if (hdr[0]) net_get_hdr(url, hdr, on_cinema_one, NULL); else net_get(url, on_cinema_one, NULL);
}
int mt_cinema_items(ItemList *out) {
  memset(out, 0, sizeof *out);
  if (cinema.n <= 0 || !cinema.items) return 0;
  out->items = calloc((size_t)cinema.n, sizeof(Item)); if (!out->items) return 0;
  memcpy(out->items, cinema.items, (size_t)cinema.n * sizeof(Item)); out->n = cinema.n; return out->n;
}

void mt_tick(void) {
  if (!mt_connected()) return;
  if (settingsDirty) put_settings();
  if (histPending) mt_history_flush();
  cinemaAt += 1;
  if (cinemaAt == 1 || cinemaAt > 18000) { cinemaAt = 2; mt_cinema_refresh(); } /* first tick, then ~every few minutes at 60 fps */
}

/* called after a successful connect so launch can remember the id */
void mt_remember_id(void) { if (profileId[0]) { store_set("userProfileId", profileId); store_flush(); } }
