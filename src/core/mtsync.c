#include "core/mtsync.h"
#include "core/json.h"
#include "core/store.h"
#include "core/net.h"
#include "core/stremio.h"
#include "core/profiles.h"
#include "core/prefsubs.h"
#include "core/contsync.h"
#include "core/i18n.h"
#include "core/update.h"
#include "core/ratings.h"
#include <unistd.h>
const char *plat_data_dir(void);
const char *plat_asset_dir(void);
const char *plat_device_name(void);
const char *plat_device_model(void);
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>

static int applying, inflight, disabled, histPend;
static double histAt, settingsAt;
static MtHist lastPlay; static int havePlay;
static double watchMs;
static MtCb syncCb; static void *syncUd; static int syncReplace;

int mtsync_norm_id(const char *in, char *out, size_t cap) {
  if (!out || !cap) return 0; out[0] = 0; if (!in) return 0;
  size_t n = 0;
  for (; *in && n + 1 < cap; in++) {
    unsigned char c = (unsigned char)*in;
    /* TV IMEs and the on-screen keyboard can leave spaces, CR/LF and other controls around the id */
    if (c <= 0x20 || c == 0x7f) continue;
    if (!isalnum(c)) return 0;
    out[n++] = (char)toupper(c);
  }
  out[n] = 0; return n > 0;
}

void mtsync_strip_query(const char *url, char *out, size_t cap) {
  if (!out || !cap) return; out[0] = 0; if (!url) return;
  size_t n = 0; for (; url[n] && url[n] != '?' && url[n] != '#' && n + 1 < cap; n++) out[n] = url[n];
  out[n] = 0;
}

void mtsync_source_host(const char *url, char *out, size_t cap) {
  if (!out || !cap) return; out[0] = 0; if (!url || !*url) return;
  const char *p = strstr(url, "://"); p = p ? p + 3 : url;
  const char *at = strchr(p, '@'); if (at) p = at + 1; /* drop userinfo */
  if (*p == '[') { const char *e = strchr(p, ']'); if (!e) return; size_t n = (size_t)(e - p + 1); if (n >= cap) n = cap - 1; memcpy(out, p, n); out[n] = 0; return; }
  size_t n = 0; for (; p[n] && p[n] != '/' && p[n] != '?' && p[n] != '#' && p[n] != ':' && n + 1 < cap; n++) out[n] = (char)tolower((unsigned char)p[n]);
  out[n] = 0;
}

const char *mtsync_status_msg(int http) {
  if (http == 404) return "Invalid User Profile ID";
  if (http == 403) return "This profile is disabled";
  return NULL;
}

const char *mtsync_boot_err(int http, int parsed) {
  static char msg[48];
  if (http == 404) return "Invalid User Profile ID";
  if (http == 403) return "This profile is disabled";
  if (http == 200 && !parsed) return "Invalid server response";
  snprintf(msg, sizeof msg, "Connection error (HTTP %d)", http);
  return msg;
}

int mtsync_signed_in(void) { const char *id = store_get("mtProfileId", ""); return id && id[0]; }
const char *mtsync_profile_id(void) { const char *id = store_get("mtProfileId", ""); return id ? id : ""; }
const char *mtsync_display_name(void) { const char *n = store_get("mtDisplayName", ""); return n && n[0] ? n : mtsync_profile_id(); }
const char *mtsync_avatar_kind(void) { const char *k = store_get("mtAvatarKind", ""); return k ? k : ""; }
const char *mtsync_avatar_id(void) { const char *k = store_get("mtAvatarId", ""); return k ? k : ""; }
const char *mtsync_avatar_path(void) { const char *k = store_get("mtAvatarPath", ""); return k ? k : ""; }

static int utf8_chars(const char *s) {
  int n = 0;
  for (; s && *s; s++) if (((unsigned char)*s & 0xc0) != 0x80) n++;
  return n;
}

int mtsync_norm_name(const char *in, char *out, size_t cap) {
  if (!out || !cap) return 0; out[0] = 0; if (!in) return 0;
  while (*in && (unsigned char)*in <= 0x20) in++;
  size_t n = strlen(in);
  while (n && (unsigned char)in[n - 1] <= 0x20) n--;
  if (n + 1 > cap) n = cap - 1;
  memcpy(out, in, n); out[n] = 0;
  int c = utf8_chars(out);
  return c >= 1 && c <= 32;
}
const char *mtsync_sync_url(void) { const char *u = store_get("mtSyncUrl", ""); return u[0] ? u : MT_SYNC_DEFAULT; }
void mtsync_set_sync_url(const char *url) {
  char b[MT_URL_MAX]; snprintf(b, sizeof b, "%s", url && url[0] ? url : MT_SYNC_DEFAULT);
  size_t n = strlen(b); while (n && b[n - 1] == '/') b[--n] = 0;
  store_set("mtSyncUrl", b);
}
int mtsync_plugin_edits_allowed(void) { return strcmp(store_get("mtAllowPluginEdits", "true"), "false") != 0; }

static const char *js2(const cJSON *o, const char *a, const char *b, const char *def) {
  const char *v = js_str(o, a, NULL); if (v) return v; return js_str(o, b, def);
}
static double jn2(const cJSON *o, const char *a, const char *b, double def) {
  const cJSON *v = o ? cJSON_GetObjectItemCaseSensitive(o, a) : NULL;
  if (cJSON_IsNumber(v)) return v->valuedouble;
  v = o ? cJSON_GetObjectItemCaseSensitive(o, b) : NULL;
  if (cJSON_IsNumber(v)) return v->valuedouble;
  return def;
}
static int jb2(const cJSON *o, const char *a, const char *b, int def) {
  const cJSON *v = o ? cJSON_GetObjectItemCaseSensitive(o, a) : NULL;
  if (cJSON_IsBool(v)) return cJSON_IsTrue(v);
  v = o ? cJSON_GetObjectItemCaseSensitive(o, b) : NULL;
  if (cJSON_IsBool(v)) return cJSON_IsTrue(v);
  return def;
}

static const int SUB_SIZE_PCT[] = { 72, 80, 100, 120, 140, 160, 180, 200, 225, 250, 300 };
static int sub_size_pct(void) {
  int i = atoi(store_get("subtitleSize", "2")); if (i < 0 || i > 10) i = 2;
  return SUB_SIZE_PCT[i];
}
static int sub_size_idx(int pct) {
  int best = 2, d0 = 1000;
  for (int i = 0; i < 11; i++) { int d = pct - SUB_SIZE_PCT[i]; if (d < 0) d = -d; if (d < d0) { d0 = d; best = i; } }
  return best;
}
static int sub_offset_pct(void) {
  int p = atoi(store_get("subsPosPct", "0")); if (p >= 2 && p <= 30) return p;
  static const int STEP[] = { 3, 8, 13, 18, 23, 28 };
  int i = atoi(store_get("subsPosition", "1")); return STEP[i < 0 || i > 5 ? 1 : i];
}
static float sub_bg_alpha(void) {
  const char *v = store_get("subsBgStyle", "0");
  if (!strcmp(v, "1")) return 1.f;
  if (!strcmp(v, ".6") || !strcmp(v, "0.6")) return 0.6f;
  float a = (float)atof(v); return a < 0 ? 0 : a > 1 ? 1 : a;
}
static void mtsync_put_sub_look(cJSON *o) {
  float a = sub_bg_alpha(); int op = (int)(a * 100.f + 0.5f); if (op < 0) op = 0; if (op > 100) op = 100;
  const char *style = op <= 0 ? "none" : op >= 96 ? "solid" : "semi-transparent";
  cJSON_AddNumberToObject(o, "subtitles_size", sub_size_pct());
  cJSON_AddNumberToObject(o, "subtitles_offset", sub_offset_pct());
  cJSON_AddStringToObject(o, "subtitles_text_color", store_get("subsColor", "#ffffff"));
  cJSON_AddBoolToObject(o, "subtitles_bold", !strcmp(store_get("subsBold", "false"), "true"));
  cJSON_AddStringToObject(o, "subtitles_outline_color", store_get("subsOutlineColor", "#000000"));
  cJSON_AddBoolToObject(o, "subtitles_background_enabled", op > 0);
  cJSON_AddStringToObject(o, "subtitles_background_style", style);
  cJSON_AddStringToObject(o, "subtitles_background_color", store_get("subsBgColor", "#000000"));
  cJSON_AddNumberToObject(o, "subtitles_background_opacity", op);
}
static int has_key(const cJSON *o, const char *a, const char *b) {
  return o && (cJSON_GetObjectItemCaseSensitive(o, a) || (b && cJSON_GetObjectItemCaseSensitive(o, b)));
}
static void mtsync_apply_sub_look(const cJSON *settings) {
  if (!settings) return;
  if (has_key(settings, "subtitles_size", "subtitlesSize")) {
    int pct = (int)jn2(settings, "subtitles_size", "subtitlesSize", 100);
    char v[8]; snprintf(v, sizeof v, "%d", sub_size_idx(pct)); store_set("subtitleSize", v);
  }
  if (has_key(settings, "subtitles_offset", "subtitlesOffset")) {
    int off = (int)jn2(settings, "subtitles_offset", "subtitlesOffset", 8);
    if (off < 2) off = 2; if (off > 30) off = 30;
    char v[8]; snprintf(v, sizeof v, "%d", off); store_set("subsPosPct", v);
  }
  const char *tc = js2(settings, "subtitles_text_color", "subtitlesTextColor", NULL);
  if (tc && *tc) store_set("subsColor", tc);
  if (has_key(settings, "subtitles_bold", "subtitlesBold"))
    store_set("subsBold", jb2(settings, "subtitles_bold", "subtitlesBold", 0) ? "true" : "false");
  const char *oc = js2(settings, "subtitles_outline_color", "subtitlesOutlineColor", NULL);
  if (oc && *oc) store_set("subsOutlineColor", oc);
  const char *bc = js2(settings, "subtitles_background_color", "subtitlesBackgroundColor", NULL);
  if (bc && *bc) store_set("subsBgColor", bc);
  if (has_key(settings, "subtitles_background_enabled", "subtitlesBackgroundEnabled") ||
      has_key(settings, "subtitles_background_style", "subtitlesBackgroundStyle") ||
      has_key(settings, "subtitles_background_opacity", "subtitlesBackgroundOpacity")) {
    int en = has_key(settings, "subtitles_background_enabled", "subtitlesBackgroundEnabled")
      ? jb2(settings, "subtitles_background_enabled", "subtitlesBackgroundEnabled", 0) : 1;
    int op = (int)jn2(settings, "subtitles_background_opacity", "subtitlesBackgroundOpacity", en ? 60 : 0);
    const char *st = js2(settings, "subtitles_background_style", "subtitlesBackgroundStyle", "");
    if (!en || (st && (!strcmp(st, "none") || !strcmp(st, "off") || !strcmp(st, "transparent"))) || op <= 0) store_set("subsBgStyle", "0");
    else if ((st && (!strcmp(st, "solid") || !strcmp(st, "box") || !strcmp(st, "window"))) || op >= 96) store_set("subsBgStyle", "1");
    else store_set("subsBgStyle", ".6");
  }
}

int mtsync_parse_bootstrap(const cJSON *j, cJSON **pluginsOut, cJSON **historyOut) {
  if (pluginsOut) *pluginsOut = NULL; if (historyOut) *historyOut = NULL;
  if (!j || !cJSON_IsObject(j)) return 0;
  const cJSON *p = js_obj(j, "profile"); if (!p) return 0;
  if (pluginsOut) { const cJSON *pl = js_arr(j, "plugins"); *pluginsOut = pl ? cJSON_Duplicate(pl, 1) : cJSON_CreateArray(); }
  if (historyOut) { const cJSON *h = js_arr(j, "history"); *historyOut = h ? cJSON_Duplicate(h, 1) : cJSON_CreateArray(); }
  return 1;
}

static int plug_order(const cJSON *p) { return (int)jn2(p, "sort_order", "sortOrder", 0); }
static int cmp_plug(const void *a, const void *b) {
  const cJSON *x = *(cJSON *const *)a, *y = *(cJSON *const *)b;
  int ox = plug_order(x), oy = plug_order(y); return ox < oy ? -1 : ox > oy;
}

cJSON *mtsync_plugins_to_addons(const cJSON *plugins) {
  cJSON *out = cJSON_CreateArray(); if (!plugins || !cJSON_IsArray(plugins)) return out;
  int n = cJSON_GetArraySize(plugins); cJSON **ord = malloc((size_t)(n ? n : 1) * sizeof *ord); if (!ord) return out;
  int k = 0; const cJSON *p; cJSON_ArrayForEach(p, plugins) ord[k++] = (cJSON *)p;
  qsort(ord, (size_t)k, sizeof *ord, cmp_plug);
  for (int i = 0; i < k; i++) {
    p = ord[i];
    if (cJSON_IsBool(cJSON_GetObjectItemCaseSensitive(p, "enabled")) && !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(p, "enabled"))) continue;
    const char *url = js2(p, "transportUrl", "manifest_url", NULL); if (!url) url = js_str(p, "manifestUrl", NULL);
    if (!url || !*url) continue;
    cJSON *ad = cJSON_CreateObject();
    cJSON_AddStringToObject(ad, "transportUrl", url);
    const cJSON *man = cJSON_GetObjectItemCaseSensitive(p, "manifest");
    if (cJSON_IsObject(man)) cJSON_AddItemToObject(ad, "manifest", cJSON_Duplicate(man, 1));
    else {
      cJSON *m = cJSON_CreateObject();
      const char *nm = js_str(p, "name", "Addon");
      cJSON_AddStringToObject(m, "id", url); cJSON_AddStringToObject(m, "name", nm); cJSON_AddStringToObject(m, "version", "0");
      cJSON_AddItemToObject(m, "resources", cJSON_CreateArray()); cJSON_AddItemToObject(m, "types", cJSON_CreateArray());
      cJSON_AddItemToObject(ad, "manifest", m);
    }
    cJSON_AddItemToArray(out, ad);
  }
  free(ord); return out;
}

static void iso_now(char *out, size_t cap) {
  time_t t = time(NULL); struct tm tm; gmtime_r(&t, &tm); strftime(out, cap, "%Y-%m-%dT%H:%M:%SZ", &tm);
}

cJSON *mtsync_history_to_lib_item(const cJSON *h) {
  if (!h) return NULL;
  const char *id = js2(h, "item_id", "itemId", NULL); if (!id || !*id) return NULL;
  char iso[40]; iso_now(iso, sizeof iso);
  const char *upd = js2(h, "updated_at", "updatedAt", iso);
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "_id", id);
  cJSON_AddStringToObject(o, "name", js_str(h, "name", id));
  cJSON_AddStringToObject(o, "type", js2(h, "item_type", "itemType", "movie"));
  char poster[512]; mtsync_strip_query(js_str(h, "poster", ""), poster, sizeof poster);
  cJSON_AddStringToObject(o, "poster", poster);
  cJSON_AddStringToObject(o, "posterShape", "poster");
  cJSON_AddStringToObject(o, "background", ""); cJSON_AddStringToObject(o, "logo", ""); cJSON_AddStringToObject(o, "year", "");
  int inLib = jb2(h, "in_library", "inLibrary", 1);
  cJSON_AddBoolToObject(o, "removed", !inLib); cJSON_AddBoolToObject(o, "temp", !inLib);
  cJSON_AddStringToObject(o, "_ctime", upd); cJSON_AddStringToObject(o, "_mtime", upd);
  cJSON *s = cJSON_CreateObject();
  cJSON_AddStringToObject(s, "lastWatched", upd);
  double off = jn2(h, "time_offset", "timeOffset", 0), dur = jn2(h, "duration", "duration", 0);
  int tw = (int)jn2(h, "times_watched", "timesWatched", 0);
  int flagged = jb2(h, "flagged_watched", "flaggedWatched", 0) || jb2(h, "watched", "watched", 0);
  const char *ws = js2(h, "watch_status", "watchStatus", "");
  int done = jb2(h, "completed", "completed", 0) || (ws && !strcmp(ws, "completed")) || flagged || tw > 0 || (dur > 0 && off >= dur * 0.9);
  if (done && tw < 1) tw = 1;
  cJSON_AddNumberToObject(s, "timeWatched", off); cJSON_AddNumberToObject(s, "timeOffset", off);
  cJSON_AddNumberToObject(s, "overallTimeWatched", off); cJSON_AddNumberToObject(s, "timesWatched", tw);
  cJSON_AddNumberToObject(s, "flaggedWatched", done ? 1 : 0);
  cJSON_AddNumberToObject(s, "duration", dur);
  cJSON_AddStringToObject(s, "video_id", js2(h, "video_id", "videoId", id));
  cJSON_AddStringToObject(s, "watched", ""); cJSON_AddBoolToObject(s, "noNotif", 0);
  cJSON_AddItemToObject(o, "state", s);
  return o;
}

int mtsync_lww_remote_wins(const char *remoteAt, const char *localAt) {
  if (!remoteAt || !*remoteAt) return 0;
  if (!localAt || !*localAt) return 1;
  return strcmp(remoteAt, localAt) > 0;
}

void mtsync_apply_settings(const cJSON *settings) {
  if (!settings) return;
  applying = 1;
  const char *lang = js2(settings, "interface_language", "interfaceLanguage", NULL);
  if (lang && *lang) { store_set("uiLang", lang); i18n_init(plat_asset_dir(), lang); }
  const cJSON *subs = js_arr(settings, "preferred_subtitle_languages");
  if (!subs) subs = js_arr(settings, "preferredSubtitleLanguages");
  if (subs) {
    store_set("prefSub1", ""); store_set("prefSub2", ""); store_set("prefSub3", "");
    int i = 0; const cJSON *s; cJSON_ArrayForEach(s, subs) if (cJSON_IsString(s) && s->valuestring && i < 3) {
      char k[12]; snprintf(k, sizeof k, "prefSub%d", i + 1); store_set(k, s->valuestring); i++; }
    if (!i) store_set("prefSub1", "eng");
  }
  if (cJSON_GetObjectItemCaseSensitive(settings, "only_preferred_subtitles") || cJSON_GetObjectItemCaseSensitive(settings, "onlyPreferredSubtitles"))
    store_set("prefSubsOnly", jb2(settings, "only_preferred_subtitles", "onlyPreferredSubtitles", 0) ? "true" : "false");
  if (cJSON_GetObjectItemCaseSensitive(settings, "continuous_subtitle_autosync") || cJSON_GetObjectItemCaseSensitive(settings, "continuousSubtitleAutosync"))
    contsync_set(jb2(settings, "continuous_subtitle_autosync", "continuousSubtitleAutosync", 0));
  const char *aud = js2(settings, "default_audio_language", "defaultAudioLanguage", NULL);
  if (aud && *aud) { store_set("defaultAudioTrack", aud); store_set("enableDefaultAudioTrack", "true"); }
  if (cJSON_GetObjectItemCaseSensitive(settings, "autoplay_next") || cJSON_GetObjectItemCaseSensitive(settings, "binge_watching") ||
      cJSON_GetObjectItemCaseSensitive(settings, "autoplayNext") || cJSON_GetObjectItemCaseSensitive(settings, "bingeWatching")) {
    int b = jb2(settings, "binge_watching", "bingeWatching", jb2(settings, "autoplay_next", "autoplayNext", 1));
    store_set("bingeWatch", b ? "true" : "false"); store_set("enableNextVideo", b ? "true" : "false");
  }
  mtsync_apply_sub_look(settings);
  applying = 0;
}

void mtsync_apply_plugins(const cJSON *plugins) {
  cJSON *ad = mtsync_plugins_to_addons(plugins);
  store_set_node("addons", ad); store_flush();
  extern void sb_addons_replaced(void); sb_addons_replaced();
  sb_meta_system_sync();
}

void mtsync_apply_history(const cJSON *history, int replace) {
  cJSON *lib = replace ? cJSON_CreateObject() : store_node("lib");
  if (!cJSON_IsObject(lib)) { lib = cJSON_CreateObject(); replace = 1; }
  else if (!replace) lib = cJSON_Duplicate(lib, 1);
  if (history && cJSON_IsArray(history)) {
    const cJSON *h; cJSON_ArrayForEach(h, history) {
      cJSON *it = mtsync_history_to_lib_item(h); if (!it) continue;
      const char *id = js_str(it, "_id", "");
      cJSON *loc = cJSON_GetObjectItemCaseSensitive(lib, id);
      const char *remoteAt = js_str(it, "_mtime", "");
      const char *localAt = loc ? js_str(loc, "_mtime", "") : "";
      if (replace || !loc || mtsync_lww_remote_wins(remoteAt, localAt)) {
        cJSON_DeleteItemFromObjectCaseSensitive(lib, id);
        cJSON_AddItemToObject(lib, id, it);
      } else cJSON_Delete(it);
    }
  }
  store_set_node("lib", lib); store_flush(); lib_invalidate();
}

static int b64_val(int c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}
static size_t b64_decode(const char *s, unsigned char *out, size_t cap) {
  size_t n = 0; unsigned val = 0; int bits = 0;
  for (; s && *s; s++) {
    if (*s == '=' || *s == '\n' || *s == '\r') continue;
    int v = b64_val((unsigned char)*s); if (v < 0) continue;
    val = ((val << 6) | (unsigned)v) & 0xffffffu; bits += 6;
    if (bits >= 8) { bits -= 8; if (n < cap) out[n++] = (unsigned char)((val >> bits) & 0xff); else return 0; }
  }
  return n;
}

static void avatar_clear_file(void) {
  const char *p = store_get("mtAvatarPath", "");
  if (p && p[0]) unlink(p);
  store_remove("mtAvatarPath"); store_remove("mtAvatarId"); store_set("mtAvatarKind", "");
}

static void apply_avatar(const cJSON *p) {
  const cJSON *a = p ? cJSON_GetObjectItemCaseSensitive(p, "avatar") : NULL;
  if (!a) return; /* older bootstrap: leave the avatar already shown */
  if (cJSON_IsNull(a)) { avatar_clear_file(); return; }
  if (!cJSON_IsObject(a)) return;
  const char *kind = js_str(a, "kind", "");
  if (!strcmp(kind, "preset")) {
    const char *id = js_str(a, "id", "");
    if (!id[0]) return;
    avatar_clear_file();
    store_set("mtAvatarKind", "preset");
    store_set("mtAvatarId", id);
    return;
  }
  if (strcmp(kind, "image")) return;
  const char *url = js2(a, "data_url", "dataUrl", "");
  const char *comma = url ? strchr(url, ',') : NULL;
  const char *b64 = comma ? comma + 1 : url;
  if (!b64 || !*b64) return;
  size_t cap = strlen(b64);
  unsigned char *raw = malloc(cap); if (!raw) return;
  size_t n = b64_decode(b64, raw, cap);
  if (!n || n > 1500 * 1024) { free(raw); return; }
  const char *dir = plat_data_dir(); if (!dir || !dir[0]) dir = ".";
  int rev = atoi(store_get("mtAvatarRev", "0")) + 1;
  char path[512], tmp[520];
  snprintf(path, sizeof path, "%s/mt-avatar-%d.img", dir, rev);
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  FILE *f = fopen(tmp, "wb");
  if (!f) { free(raw); return; }
  size_t w = fwrite(raw, 1, n, f); fclose(f); free(raw);
  if (w != n) { unlink(tmp); return; }
  const char *old = store_get("mtAvatarPath", "");
  if (rename(tmp, path) != 0) { unlink(tmp); return; }
  if (old && old[0] && strcmp(old, path)) unlink(old);
  char rs[12]; snprintf(rs, sizeof rs, "%d", rev);
  store_set("mtAvatarRev", rs);
  store_set("mtAvatarKind", "image");
  store_remove("mtAvatarId");
  store_set("mtAvatarPath", path);
}

void mtsync_apply_public_profile(const cJSON *p) {
  if (!p || !cJSON_IsObject(p)) return;
  const char *id = js2(p, "user_profile_id", "userProfileId", mtsync_profile_id());
  char nid[MT_ID_MAX]; if (mtsync_norm_id(id, nid, sizeof nid)) store_set("mtProfileId", nid);
  const char *dn = js2(p, "display_name", "displayName", NULL);
  if (dn) {
    char name[96];
    if (mtsync_norm_name(dn, name, sizeof name)) store_set("mtDisplayName", name);
    else if (dn[0]) store_set("mtDisplayName", dn);
  } else if (!store_get("mtDisplayName", "")[0]) store_set("mtDisplayName", nid);
  if (cJSON_GetObjectItemCaseSensitive(p, "allow_user_plugin_edits") || cJSON_GetObjectItemCaseSensitive(p, "allowUserPluginEdits")) {
    int allow = jb2(p, "allow_user_plugin_edits", "allowUserPluginEdits", 1);
    store_set("mtAllowPluginEdits", allow ? "true" : "false");
  }
  apply_avatar(p);
  { const cJSON *rs = cJSON_GetObjectItemCaseSensitive(p, "rating_sources");
    if (!rs) rs = cJSON_GetObjectItemCaseSensitive(p, "ratingSources");
    if (cJSON_IsString(rs) && rs->valuestring) ratings_pref_apply(rs->valuestring);
    else if (cJSON_IsArray(rs)) { char csv[200]; csv[0] = 0; const cJSON *e; cJSON_ArrayForEach(e, rs) if (cJSON_IsString(e) && e->valuestring) { size_t u = strlen(csv); snprintf(csv + u, sizeof csv - u, "%s%s", u ? "," : "", e->valuestring); } if (csv[0]) ratings_pref_apply(csv); } }
  cJSON *u = cJSON_CreateObject();
  cJSON_AddStringToObject(u, "_id", nid); cJSON_AddStringToObject(u, "email", mtsync_display_name());
  store_set_node("user", u);
  profiles_account_enter(nid);
  profiles_set_ask_at_start(0);
}

static void apply_profile(const cJSON *j) {
  const cJSON *p = js_obj(j, "profile"); if (!p) return;
  mtsync_apply_public_profile(p);
}

static int patchBusy;
static MtCb patchCb; static void *patchUd;
static void on_patch(int st, const unsigned char *b, size_t n, void *ud) {
  (void)n; (void)ud; patchBusy = 0;
  MtCb cb = patchCb; void *u = patchUd; patchCb = NULL;
  if (st == 200 && b) {
    cJSON *j = cJSON_Parse((const char *)b);
    const cJSON *p = j && js_obj(j, "profile") ? js_obj(j, "profile") : j;
    if (p && cJSON_IsObject(p) && (js_str(p, "display_name", NULL) || js_str(p, "displayName", NULL) || cJSON_GetObjectItemCaseSensitive(p, "avatar") || cJSON_GetObjectItemCaseSensitive(p, "rating_sources"))) {
      mtsync_apply_public_profile(p);
      store_flush();
      cJSON_Delete(j);
      if (cb) cb(1, NULL, u);
      return;
    }
    cJSON_Delete(j);
  }
  const char *msg = "Could not save the profile";
  static char err[160];
  if (b && b[0]) {
    cJSON *j = cJSON_Parse((const char *)b);
    const char *e = j ? js_str(j, "error", NULL) : NULL;
    if (e && e[0]) { snprintf(err, sizeof err, "%s", e); msg = err; }
    cJSON_Delete(j);
  } else if (st <= 0) msg = "No connection";
  if (cb) cb(0, msg, u);
}
static void patch_profile(const char *body, MtCb cb, void *ud) {
  if (!mtsync_signed_in()) { if (cb) cb(0, "Not signed in", ud); return; }
  if (patchBusy) { if (cb) cb(0, "Save already running", ud); return; }
  char url[512], hdr[220]; snprintf(url, sizeof url, "%s/api/v1/profiles/%s", mtsync_sync_url(), mtsync_profile_id());
  snprintf(hdr, sizeof hdr, "Content-Type: application/json\nX-MovieTime-Profile: %s", mtsync_profile_id());
  patchBusy = 1; patchCb = cb; patchUd = ud;
  net_send("PATCH", url, hdr, body, strlen(body), 12000, on_patch, NULL);
}
void mtsync_profile_header(char *out, size_t cap) {
  if (!out || !cap) return;
  if (!mtsync_signed_in() || !mtsync_profile_id()[0]) { out[0] = 0; return; }
  snprintf(out, cap, "X-MovieTime-Profile: %s", mtsync_profile_id());
}
void mtsync_set_rating_sources(const char *csv, MtCb cb, void *ud) {
  cJSON *o = cJSON_CreateObject(); cJSON *a = cJSON_AddArrayToObject(o, "rating_sources");
  char buf[200]; snprintf(buf, sizeof buf, "%s", csv ? csv : "");
  for (char *p = buf; *p; ) { char *c = strchr(p, ','); if (c) *c = 0; if (*p) cJSON_AddItemToArray(a, cJSON_CreateString(p)); if (!c) break; p = c + 1; }
  char *body = cJSON_PrintUnformatted(o); cJSON_Delete(o);
  if (!body) { if (cb) cb(0, "Could not save the profile", ud); return; }
  patch_profile(body, cb, ud); free(body);
}
void mtsync_set_display_name(const char *name, MtCb cb, void *ud) {
  char norm[96];
  if (!mtsync_norm_name(name, norm, sizeof norm)) { if (cb) cb(0, "Display name must be 1 to 32 characters", ud); return; }
  cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "display_name", norm);
  char *body = cJSON_PrintUnformatted(o); cJSON_Delete(o);
  if (!body) { if (cb) cb(0, "Could not save the profile", ud); return; }
  patch_profile(body, cb, ud); free(body);
}
void mtsync_set_avatar_preset(const char *id, MtCb cb, void *ud) {
  if (!id || !id[0]) { if (cb) cb(0, "Unknown avatar", ud); return; }
  cJSON *o = cJSON_CreateObject(); cJSON *a = cJSON_AddObjectToObject(o, "avatar");
  cJSON_AddStringToObject(a, "kind", "preset"); cJSON_AddStringToObject(a, "id", id);
  char *body = cJSON_PrintUnformatted(o); cJSON_Delete(o);
  if (!body) { if (cb) cb(0, "Could not save the profile", ud); return; }
  patch_profile(body, cb, ud); free(body);
}
void mtsync_clear_avatar(MtCb cb, void *ud) {
  patch_profile("{\"avatar\":null}", cb, ud);
}

static void apply_boot(const cJSON *j, int replace) {
  apply_profile(j);
  mtsync_apply_settings(js_obj(j, "settings"));
  mtsync_apply_plugins(js_arr(j, "plugins"));
  mtsync_apply_history(js_arr(j, "history"), replace);
  store_flush();
}

static void boot_url(char *out, size_t cap, const char *id) {
  snprintf(out, cap, "%s/api/v1/profiles/%s/bootstrap", mtsync_sync_url(), id);
}

static void on_boot(int st, const unsigned char *b, size_t n, void *ud) {
  (void)n; (void)ud; inflight = 0;
  MtCb cb = syncCb; void *u = syncUd; syncCb = NULL;
  if (st == 403) {
    if (mtsync_signed_in()) { mtsync_sign_out(); disabled = 1; }
    if (cb) cb(0, mtsync_boot_err(403, 0), u); return;
  }
  if (st == 404) { if (cb) cb(0, mtsync_boot_err(404, 0), u); return; }
  if (st != 200) { if (cb) cb(0, mtsync_boot_err(st, 0), u); return; }
  cJSON *j = net_json(b);
  if (!mtsync_parse_bootstrap(j, NULL, NULL)) { net_json_free(j); if (cb) cb(0, mtsync_boot_err(200, 0), u); return; }
  apply_boot(j, syncReplace); net_json_free(j);
  { char key[80]; snprintf(key, sizeof key, "mtboot:%s", mtsync_profile_id()); if (b && n) cache_write(key, b, n); }
  if (cb) cb(1, NULL, u);
}

static int bootForce;
void mtsync_sync_force(void) { bootForce = 1; }

static int boot_apply_cache(const char *id, long maxAge, int replace) {
  char key[80]; snprintf(key, sizeof key, "mtboot:%s", id);
  size_t n = 0; unsigned char *c = cache_read(key, maxAge, &n);
  if (!c) return 0;
  cJSON *j = cJSON_Parse((const char *)c); free(c);
  if (!mtsync_parse_bootstrap(j, NULL, NULL)) { cJSON_Delete(j); return 0; }
  apply_boot(j, replace); cJSON_Delete(j); return 1;
}

static void start_boot(const char *id, int replace, MtCb cb, void *ud) {
  if (inflight) { if (cb) cb(0, "Sync already running", ud); return; }
  int force = bootForce; bootForce = 0;
  if (!force && !replace && boot_apply_cache(id, 300, replace)) { if (cb) cb(1, NULL, ud); return; } /* younger than 5 min: the kept bootstrap is the answer */
  if (!force) boot_apply_cache(id, 43200, replace); /* older, still shown, then asked again */
  char url[512]; boot_url(url, sizeof url, id);
  inflight = 1; syncReplace = replace; syncCb = cb; syncUd = ud;
  net_get(url, on_boot, NULL);
}

static char pendingId[MT_ID_MAX];
static void on_connect(int st, const unsigned char *b, size_t n, void *ud) {
  (void)ud;
  if (st == 200) {
    cJSON *j = net_json(b);
    if (mtsync_parse_bootstrap(j, NULL, NULL)) {
      store_set("mtProfileId", pendingId); apply_boot(j, 1); { char key[80]; snprintf(key, sizeof key, "mtboot:%s", pendingId); if (b && n) cache_write(key, b, n); } net_json_free(j);
      inflight = 0; MtCb cb = syncCb; void *u = syncUd; syncCb = NULL; if (cb) cb(1, NULL, u); return;
    }
    net_json_free(j);
    inflight = 0; MtCb cb = syncCb; void *u = syncUd; syncCb = NULL;
    store_remove("mtProfileId");
    if (cb) cb(0, mtsync_boot_err(200, 0), u); return;
  }
  inflight = 0; MtCb cb = syncCb; void *u = syncUd; syncCb = NULL;
  store_remove("mtProfileId");
  if (st == 403) { if (cb) cb(0, mtsync_boot_err(403, 0), u); return; }
  if (st == 404) { if (cb) cb(0, mtsync_boot_err(404, 0), u); return; }
  if (cb) cb(0, mtsync_boot_err(st, st == 200 ? 0 : 1), u);
}
void mtsync_connect(const char *profileId, MtCb cb, void *ud) {
  char id[MT_ID_MAX];
  if (!mtsync_norm_id(profileId, id, sizeof id)) { if (cb) cb(0, "Invalid User Profile ID", ud); return; }
  if (inflight) { if (cb) cb(0, "Sync already running", ud); return; }
  snprintf(pendingId, sizeof pendingId, "%s", id);
  char url[512]; boot_url(url, sizeof url, id);
  inflight = 1; syncReplace = 1; syncCb = cb; syncUd = ud;
  net_get(url, on_connect, NULL);
}

void mtsync_sync(int replaceHistory, MtCb cb, void *ud) {
  if (!mtsync_signed_in()) { if (cb) cb(0, "Not signed in", ud); return; }
  start_boot(mtsync_profile_id(), replaceHistory, cb, ud);
}

cJSON *mtsync_settings_put_body(void) {
  cJSON *o = cJSON_CreateObject();
  const char *lang = store_get("uiLang", "auto");
  cJSON_AddStringToObject(o, "interface_language", lang);
  cJSON *subs = cJSON_CreateArray();
  for (int i = 0; i < 3; i++) { const char *p = prefsubs_at(i); if (p && p[0]) cJSON_AddItemToArray(subs, cJSON_CreateString(p)); }
  cJSON_AddItemToObject(o, "preferred_subtitle_languages", subs);
  cJSON_AddBoolToObject(o, "only_preferred_subtitles", prefsubs_only());
  cJSON_AddBoolToObject(o, "continuous_subtitle_autosync", contsync_enabled());
  const char *aud = store_get("defaultAudioTrack", "");
  if (aud[0] && strcmp(aud, "orig")) cJSON_AddStringToObject(o, "default_audio_language", aud);
  int binge = !strcmp(store_get("bingeWatch", "true"), "true");
  cJSON_AddBoolToObject(o, "autoplay_next", binge); cJSON_AddBoolToObject(o, "binge_watching", binge);
  mtsync_put_sub_look(o);
  return o;
}

static void on_put(int st, const unsigned char *b, size_t n, void *ud) {
  (void)b; (void)n; (void)ud;
  if (st == 403 && mtsync_signed_in()) { mtsync_sign_out(); disabled = 1; }
}

void mtsync_push_settings(void) {
  if (!mtsync_signed_in() || applying) return;
  settingsAt = 0; /* sent now; tick also debounces */
  cJSON *o = mtsync_settings_put_body(); char *body = cJSON_PrintUnformatted(o); cJSON_Delete(o);
  char url[512]; snprintf(url, sizeof url, "%s/api/v1/profiles/%s/settings", mtsync_sync_url(), mtsync_profile_id());
  net_send("PUT", url, "Content-Type: application/json", body, strlen(body), 20000, on_put, NULL);
  free(body);
}

void mtsync_fill_device(MtHist *h) {
  if (!h) return;
  snprintf(h->device_platform, sizeof h->device_platform, "android-tv");
  const char *m = plat_device_model();
  snprintf(h->device_name, sizeof h->device_name, "%s", m && m[0] ? m : plat_device_name());
  snprintf(h->app_version, sizeof h->app_version, "%s", update_current()[0] ? update_current() : "1.2.1");
}

const char *mtsync_watch_status(const MtHist *h) {
  if (!h) return "not_started";
  if (mtsync_watch_completed(h)) return "completed";
  if (h->time_offset > 0) return "in_progress";
  return "not_started";
}
int mtsync_watch_completed(const MtHist *h) {
  if (!h) return 0;
  if (h->times_watched > 0 || h->flagged_watched || h->watched || h->completed) return 1;
  if (h->watch_status[0] && !strcmp(h->watch_status, "completed")) return 1;
  return h->duration > 0 && h->time_offset >= h->duration * 0.9;
}
int mtsync_times_watched(const MtHist *h) {
  if (!h) return 0;
  int tw = h->times_watched;
  if (mtsync_watch_completed(h) && tw < 1) tw = 1;
  return tw < 0 ? 0 : tw;
}

cJSON *mtsync_history_item_json(const MtHist *h) {
  cJSON *o = cJSON_CreateObject(); if (!h) return o;
  cJSON_AddStringToObject(o, "item_id", h->item_id);
  cJSON_AddStringToObject(o, "item_type", h->item_type);
  cJSON_AddStringToObject(o, "name", h->name);
  cJSON_AddNumberToObject(o, "time_offset", h->time_offset);
  cJSON_AddNumberToObject(o, "duration", h->duration);
  { const char *st = mtsync_watch_status(h); int done = !strcmp(st, "completed");
    cJSON_AddBoolToObject(o, "watched", done || h->watched);
    cJSON_AddStringToObject(o, "watch_status", st);
    cJSON_AddBoolToObject(o, "completed", done);
    cJSON_AddNumberToObject(o, "times_watched", mtsync_times_watched(h));
    cJSON_AddBoolToObject(o, "flagged_watched", h->flagged_watched || done); }
  cJSON_AddNumberToObject(o, "time_watched_delta_ms", h->time_watched_delta_ms > 0 ? h->time_watched_delta_ms : 0);
  cJSON_AddBoolToObject(o, "in_library", h->in_library);
  cJSON_AddStringToObject(o, "updated_at", h->updated_at[0] ? h->updated_at : "");
  char poster[512]; mtsync_strip_query(h->poster, poster, sizeof poster);
  cJSON_AddStringToObject(o, "poster", poster);
  cJSON_AddStringToObject(o, "video_id", h->video_id);
  cJSON_AddStringToObject(o, "subtitle_lang", h->subtitle_lang);
  cJSON_AddStringToObject(o, "subtitle_label", h->subtitle_label);
  cJSON_AddStringToObject(o, "subtitle_source", h->subtitle_source[0] ? h->subtitle_source : "off");
  cJSON_AddNumberToObject(o, "subtitle_delay", h->subtitle_delay);
  if (h->subtitle_sync_mode[0]) cJSON_AddStringToObject(o, "subtitle_sync_mode", h->subtitle_sync_mode);
  else cJSON_AddNullToObject(o, "subtitle_sync_mode");
  cJSON_AddStringToObject(o, "audio_lang", h->audio_lang);
  cJSON_AddStringToObject(o, "audio_track", h->audio_track);
  cJSON_AddStringToObject(o, "source_name", h->source_name);
  cJSON_AddStringToObject(o, "source_addon", h->source_addon);
  cJSON_AddStringToObject(o, "source_quality", h->source_quality);
  char host[128]; mtsync_source_host(h->source_host, host, sizeof host);
  cJSON_AddStringToObject(o, "source_host", host);
  cJSON_AddStringToObject(o, "device_platform", h->device_platform[0] ? h->device_platform : "android-tv");
  cJSON_AddStringToObject(o, "device_name", h->device_name);
  cJSON_AddStringToObject(o, "app_version", h->app_version);
  return o;
}

void mtsync_watch_add(double ms) { if (ms > 0) watchMs += ms; }
double mtsync_watch_ms(void) { return watchMs; }
void mtsync_watch_reset(void) { watchMs = 0; }

static void on_hist(int st, const unsigned char *b, size_t n, void *ud) {
  (void)b; (void)n; (void)ud;
  if (st == 403 && mtsync_signed_in()) { mtsync_sign_out(); disabled = 1; return; }
  if (st >= 200 && st < 300) watchMs = 0;
}

static void send_hist(void) {
  if (!mtsync_signed_in() || !havePlay) return;
  MtHist h = lastPlay; mtsync_fill_device(&h);
  h.time_watched_delta_ms = watchMs;
  if (!h.updated_at[0]) iso_now(h.updated_at, sizeof h.updated_at);
  cJSON *item = mtsync_history_item_json(&h);
  cJSON *root = cJSON_CreateObject(); cJSON *arr = cJSON_CreateArray();
  cJSON_AddItemToArray(arr, item); cJSON_AddItemToObject(root, "items", arr);
  char *body = cJSON_PrintUnformatted(root); cJSON_Delete(root);
  char url[512]; snprintf(url, sizeof url, "%s/api/v1/profiles/%s/history/sync", mtsync_sync_url(), mtsync_profile_id());
  net_post_json(url, body, on_hist, NULL); free(body);
  histPend = 0;
}

void mtsync_note_play(const MtHist *h) {
  if (!h) return;
  /* a library save during playback must not wipe the richer subtitle/audio/source snapshot */
  if (havePlay && h->item_id[0] && !strcmp(lastPlay.item_id, h->item_id) &&
      (!h->source_host[0] || !strcmp(h->subtitle_source, "off")) && lastPlay.source_host[0]) {
    MtHist m = lastPlay;
    snprintf(m.item_id, sizeof m.item_id, "%s", h->item_id);
    snprintf(m.item_type, sizeof m.item_type, "%s", h->item_type[0] ? h->item_type : m.item_type);
    snprintf(m.name, sizeof m.name, "%s", h->name[0] ? h->name : m.name);
    if (h->poster[0]) snprintf(m.poster, sizeof m.poster, "%s", h->poster);
    if (h->video_id[0]) snprintf(m.video_id, sizeof m.video_id, "%s", h->video_id);
    m.time_offset = h->time_offset; m.duration = h->duration;
    m.watched = h->watched; m.in_library = h->in_library;
    m.times_watched = h->times_watched; m.flagged_watched = h->flagged_watched; m.completed = h->completed;
    if (h->watch_status[0]) snprintf(m.watch_status, sizeof m.watch_status, "%s", h->watch_status);
    if (h->updated_at[0]) snprintf(m.updated_at, sizeof m.updated_at, "%s", h->updated_at);
    lastPlay = m; havePlay = 1; return;
  }
  lastPlay = *h; havePlay = 1;
}
void mtsync_history_soon(int force) {
  if (!mtsync_signed_in() || !havePlay) return;
  if (force) { send_hist(); return; }
  histPend = 1; histAt = 0;
}
void mtsync_tick(void) {
  static double t;
  t += 0.016;
  if (histPend) { if (histAt <= 0) histAt = t; else if (t - histAt >= 1.2) send_hist(); }
  if (settingsAt > 0 && t >= settingsAt) { settingsAt = 0; mtsync_push_settings(); }
}

void mtsync_safe_source_name(const char *in, const char *fallback, char *out, size_t cap) {
  if (!out || !cap) return; out[0] = 0;
  const char *fb = fallback && fallback[0] ? fallback : "";
  if (!in || !*in) { snprintf(out, cap, "%s", fb); return; }
  if (strstr(in, "://") || strstr(in, "token=") || strchr(in, '?') || strchr(in, '#')) { snprintf(out, cap, "%s", fb); return; }
  size_t n = 0;
  for (; in[n] && n + 1 < cap; n++) { char c = in[n]; out[n] = (c == '\n' || c == '\r' || c == '\t') ? ' ' : c; }
  out[n] = 0; if (!out[0]) snprintf(out, cap, "%s", fb);
}

cJSON *mtsync_subtitle_missing_json(const MtSubMiss *e) {
  cJSON *o = cJSON_CreateObject(); if (!e) return o;
  cJSON_AddStringToObject(o, "item_id", e->item_id);
  cJSON_AddStringToObject(o, "video_id", e->video_id);
  cJSON_AddStringToObject(o, "item_type", e->item_type);
  cJSON_AddStringToObject(o, "title", e->title);
  cJSON_AddNumberToObject(o, "season", e->season);
  cJSON_AddNumberToObject(o, "episode", e->episode);
  cJSON *pref = cJSON_CreateArray();
  for (int i = 0; i < e->npref && i < 3; i++) if (e->preferred[i][0]) cJSON_AddItemToArray(pref, cJSON_CreateString(e->preferred[i]));
  cJSON_AddItemToObject(o, "preferred_languages", pref);
  cJSON *av = cJSON_CreateArray();
  for (int i = 0; i < e->navail && i < 24; i++) if (e->available[i][0]) cJSON_AddItemToArray(av, cJSON_CreateString(e->available[i]));
  cJSON_AddItemToObject(o, "available_languages", av);
  { cJSON *found = cJSON_CreateArray();
    for (int i = 0; i < e->navail && i < 24; i++) if (e->available[i][0]) cJSON_AddItemToArray(found, cJSON_CreateString(e->available[i]));
    cJSON_AddItemToObject(o, "found_languages", found); }
  cJSON_AddNumberToObject(o, "total_subtitles_returned", e->total_subtitles);
  cJSON *ad = cJSON_CreateArray();
  for (int i = 0; i < e->naddons && i < 16; i++) if (e->addons[i][0]) cJSON_AddItemToArray(ad, cJSON_CreateString(e->addons[i]));
  cJSON_AddItemToObject(o, "subtitle_addons_queried", ad);
  cJSON_AddStringToObject(o, "source_addon", e->source_addon);
  char src[256]; mtsync_safe_source_name(e->source_name, e->source_addon, src, sizeof src);
  cJSON_AddStringToObject(o, "source_name", src);
  cJSON_AddStringToObject(o, "reason", e->reason);
  cJSON_AddStringToObject(o, "action", e->action);
  cJSON_AddStringToObject(o, "device_platform", e->device_platform[0] && strcmp(e->device_platform, "android-tv") ? e->device_platform : "android_tv");
  cJSON_AddStringToObject(o, "device_name", e->device_name);
  cJSON_AddStringToObject(o, "app_version", e->app_version);
  return o;
}

static void on_submiss(int st, const unsigned char *b, size_t n, void *ud) {
  (void)st; (void)b; (void)n; (void)ud; /* fire-and-forget: never touches playback */
}

void mtsync_subtitle_missing(const MtSubMiss *e) {
  if (!e || !mtsync_signed_in()) return;
  MtSubMiss x = *e;
  if (!x.device_platform[0] || !x.device_name[0] || !x.app_version[0]) {
    MtHist h; memset(&h, 0, sizeof h); mtsync_fill_device(&h);
    if (!x.device_platform[0] || !strcmp(x.device_platform, "android-tv")) snprintf(x.device_platform, sizeof x.device_platform, "android_tv");
    if (!x.device_name[0]) snprintf(x.device_name, sizeof x.device_name, "%s", h.device_name);
    if (!x.app_version[0]) snprintf(x.app_version, sizeof x.app_version, "%s", h.app_version);
  }
  cJSON *o = mtsync_subtitle_missing_json(&x); char *body = cJSON_PrintUnformatted(o); cJSON_Delete(o);
  if (!body) return;
  char url[512]; snprintf(url, sizeof url, "%s/api/v1/profiles/%s/subtitle-missing", mtsync_sync_url(), mtsync_profile_id());
  net_send("POST", url, "Content-Type: application/json", body, strlen(body), 5000, on_submiss, NULL);
  free(body);
}

void mtsync_sign_out(void) {
  havePlay = 0; histPend = 0;
  store_remove("mtProfileId"); store_remove("mtDisplayName"); store_remove("mtAllowPluginEdits");
  avatar_clear_file(); store_remove("mtAvatarRev");
  sb_forget_local();
  sb_meta_system_sync();
}
int mtsync_disabled_take(void) { int d = disabled; disabled = 0; return d; }
