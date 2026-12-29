#include "core/movietime.h"
#include "core/net.h"
#include "core/store.h"
#include "core/json.h"
#include "core/i18n.h"
#include "core/preflang.h"
#include "screens/board.h"
#include "core/stremio.h"
#include "platform/plat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <time.h>

static int applying, allowEdits = 1, bootBusy, setBusy, histBusy, cineBusy;
static unsigned plugGen;
typedef struct { unsigned gen; int pending; cJSON *addons; MtCb cb; void *ud; } PlugLoad;
static PlugLoad *plugLoad;
static int sessionBad; /* 1 not found, 2 disabled */
static double setDue, watchMs;
static unsigned cineGen;
static Item cine[40]; static int nCine;
static char cineSt[40][16], cineDt[40][16];
static char lastSet[1600];
static unsigned profGen;
static int profBusy;
static char avFile[640];

int mt_connected(void) { const char *id = store_root_get("mtProfile", ""); return id && id[0]; }
const char *mt_profile_id(void) { return store_root_get("mtProfile", ""); }
void mt_profile_hdr(char *out, size_t cap) {
  const char *id = mt_profile_id();
  if (!out || !cap) return;
  if (id && *id) snprintf(out, cap, "X-MovieTime-Profile: %s", id);
  else out[0] = 0;
}
void mt_meta_manifest(char *out, size_t cap) {
  const char *id = mt_profile_id();
  if (!out || !cap) return;
  if (id && *id) snprintf(out, cap, MT_BASE "/addon/%s/manifest.json", id);
  else out[0] = 0;
}
int mt_is_meta_addon(const cJSON *addon) {
  const char *id = js_str(js_obj(addon, "manifest"), "id", "");
  const char *url = js_str(addon, "transportUrl", "");
  return !strcmp(id, "app.movietime.meta") || (url && strstr(url, "movietime-sync.vercel.app/addon/"));
}
int mt_allow_plugin_edits(void) { return allowEdits; }
int mt_session_bad(void) { int b = sessionBad; sessionBad = 0; return b; }

static void avatar_drop_file(void) {
  const char *kept = avFile[0] ? avFile : store_root_get("mtAvPath", "");
  if (kept && *kept) { const char *p = !strncmp(kept, "file://", 7) ? kept + 7 : kept; remove(p); }
  avFile[0] = 0; store_root_remove("mtAvPath");
}

void mt_disconnect(void) {
  store_root_remove("mtProfile"); store_root_remove("mtAllowEdits"); store_root_remove("mtSubOk");
  avatar_drop_file();
  store_root_remove("mtName"); store_root_remove("mtAvKind"); store_root_remove("mtAvId"); store_root_remove("mtAvPath");
  store_remove("addons"); store_remove("lib"); store_flush();
  plugGen++;
  if (plugLoad) { if (plugLoad->addons) cJSON_Delete(plugLoad->addons); free(plugLoad); plugLoad = NULL; }
  bootBusy = 0; profBusy = 0;
  allowEdits = 1; nCine = 0; cineGen++; watchMs = 0; lastSet[0] = 0; profGen++;
}

const char *mt_display_name(void) { return store_root_get("mtName", ""); }
const char *mt_avatar_kind(void) { return store_root_get("mtAvKind", ""); }
const char *mt_avatar_id(void) { return store_root_get("mtAvId", ""); }
const char *mt_avatar_file(void) {
  if (!avFile[0]) { const char *kept = store_root_get("mtAvPath", ""); if (kept && *kept) snprintf(avFile, sizeof avFile, "%s", kept); }
  return avFile;
}
unsigned mt_profile_gen(void) { return profGen; }

static void url_profile(char *out, size_t cap, const char *tail) {
  snprintf(out, cap, MT_BASE "/api/v1/profiles/%s%s", mt_profile_id(), tail ? tail : "");
}

static const char *js_either(const cJSON *o, const char *a, const char *b, const char *def) {
  const char *v = js_str(o, a, NULL); if (v) return v; return js_str(o, b, def);
}
static int flag_of(const cJSON *o, const char *a, const char *b, int def) {
  const cJSON *v = o ? cJSON_GetObjectItemCaseSensitive(o, a) : NULL;
  if (!v && o) v = cJSON_GetObjectItemCaseSensitive(o, b);
  if (cJSON_IsBool(v)) return cJSON_IsTrue(v);
  if (cJSON_IsNumber(v)) return v->valuedouble != 0;
  return def;
}
static double num_of(const cJSON *o, const char *a, const char *b, double def) {
  const cJSON *v = o ? cJSON_GetObjectItemCaseSensitive(o, a) : NULL;
  if (!v && o) v = cJSON_GetObjectItemCaseSensitive(o, b);
  if (cJSON_IsNumber(v)) return v->valuedouble;
  if (cJSON_IsString(v) && v->valuestring) return atof(v->valuestring);
  return def;
}

static void apply_settings(const cJSON *s) {
  if (!s) return;
  applying = 1;
  const char *iface = js_either(s, "interface_language", "interfaceLanguage", NULL);
  if (iface && *iface) {
    const char *ui = mt_ui_lang(iface);
    if (strcmp(store_get("uiLang", ""), ui)) { store_set("uiLang", ui); i18n_init(plat_asset_dir(), ui); }
  }
  const cJSON *langs = cJSON_GetObjectItemCaseSensitive(s, "preferred_subtitle_languages");
  if (!langs) langs = cJSON_GetObjectItemCaseSensitive(s, "preferredSubtitleLanguages");
  if (cJSON_IsArray(langs)) {
    const char *keys[3] = { "subsPref1", "subsPref2", "subsPref3" };
    for (int i = 0; i < 3; i++) {
      const cJSON *e = cJSON_GetArrayItem(langs, i);
      store_set(keys[i], cJSON_IsString(e) && e->valuestring ? e->valuestring : "");
    }
  }
  if (cJSON_GetObjectItemCaseSensitive(s, "only_preferred_subtitles") || cJSON_GetObjectItemCaseSensitive(s, "onlyPreferredSubtitles"))
    store_set("subsOnlyPref", flag_of(s, "only_preferred_subtitles", "onlyPreferredSubtitles", 0) ? "true" : "false");
  if (cJSON_GetObjectItemCaseSensitive(s, "continuous_subtitle_autosync") || cJSON_GetObjectItemCaseSensitive(s, "continuousSubtitleAutosync"))
    store_set("subsContSync", flag_of(s, "continuous_subtitle_autosync", "continuousSubtitleAutosync", 0) ? "true" : "false");
  const char *aud = js_either(s, "default_audio_language", "defaultAudioLanguage", NULL);
  if (aud && *aud) { store_set("defaultAudioTrack", aud); store_set("enableDefaultAudioTrack", "true"); }
  if (cJSON_GetObjectItemCaseSensitive(s, "subtitles_size") || cJSON_GetObjectItemCaseSensitive(s, "subtitlesSize")) {
    char v[8]; snprintf(v, sizeof v, "%d", mt_size_index((int)num_of(s, "subtitles_size", "subtitlesSize", 100)));
    store_set("subtitleSize", v);
  }
  if (cJSON_GetObjectItemCaseSensitive(s, "subtitles_offset") || cJSON_GetObjectItemCaseSensitive(s, "subtitlesOffset")) {
    double off = num_of(s, "subtitles_offset", "subtitlesOffset", 0);
    char v[16]; snprintf(v, sizeof v, "%.0f", off); store_set("subsOffset", v);
    if (off >= 2 && off <= 30) { char p[8]; snprintf(p, sizeof p, "%d", (int)off); store_set("subsPosPct", p); }
  }
  const char *tc = js_either(s, "subtitles_text_color", "subtitlesTextColor", NULL);
  if (tc && *tc) store_set("subsColor", tc);
  const char *oc = js_either(s, "subtitles_outline_color", "subtitlesOutlineColor", NULL);
  if (oc && *oc) store_set("subsOutlineColor", oc);
  if (cJSON_GetObjectItemCaseSensitive(s, "subtitles_bold") || cJSON_GetObjectItemCaseSensitive(s, "subtitlesBold"))
    store_set("subsBold", flag_of(s, "subtitles_bold", "subtitlesBold", 0) ? "true" : "false");
  int bgOn = flag_of(s, "subtitles_background_enabled", "subtitlesBackgroundEnabled", -1);
  const char *bgStyle = js_either(s, "subtitles_background_style", "subtitlesBackgroundStyle", NULL);
  double opac = num_of(s, "subtitles_background_opacity", "subtitlesBackgroundOpacity", -1);
  const char *bgCol = js_either(s, "subtitles_background_color", "subtitlesBackgroundColor", NULL);
  if (bgCol && *bgCol) store_set("subsBgColor", bgCol);
  if (opac >= 0) { char v[16]; snprintf(v, sizeof v, "%.2f", opac > 1 ? opac / 100.0 : opac); store_set("subsBgOpacity", v); }
  if (bgOn == 0) store_set("subsBgStyle", "0");
  else if (bgOn == 1 || bgStyle) {
    if (bgStyle && (strstr(bgStyle, "box") || strstr(bgStyle, "solid") || !strcmp(bgStyle, ".6"))) store_set("subsBgStyle", ".6");
    else if (bgOn == 1) store_set("subsBgStyle", opac >= 0.5 ? ".6" : "1");
  }
  applying = 0;
  store_flush();
}

static void snapshot_settings(void) {
  snprintf(lastSet, sizeof lastSet, "%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s",
    store_get("uiLang", ""), store_get("subsPref1", ""), store_get("subsPref2", ""), store_get("subsPref3", ""),
    store_get("subsOnlyPref", ""), store_get("subsContSync", ""), store_get("defaultAudioTrack", ""),
    store_get("subtitleSize", ""), store_get("subsPosPct", ""), store_get("subsColor", ""), store_get("subsOutlineColor", ""),
    store_get("subsBold", ""), store_get("subsBgStyle", ""), store_get("subsBgColor", ""), store_get("subsBgOpacity", ""),
    store_get("subsOffset", ""));
}

static void meta_addon_put(cJSON *out) {
  char url[240]; mt_meta_manifest(url, sizeof url);
  if (!out || !url[0]) return;
  cJSON *a; int at = 0;
  cJSON_ArrayForEach(a, out) {
    if (mt_is_meta_addon(a)) {
      cJSON_ReplaceItemInObjectCaseSensitive(a, "transportUrl", cJSON_CreateString(url));
      cJSON *man = cJSON_GetObjectItemCaseSensitive(a, "manifest");
      if (cJSON_IsObject(man)) cJSON_ReplaceItemInObjectCaseSensitive(man, "name", cJSON_CreateString("MovieTime Meta"));
      if (at > 0) { cJSON *keep = cJSON_DetachItemViaPointer(out, a); cJSON_InsertItemInArray(out, 0, keep); }
      store_set("adOn_app.movietime.meta", "true");
      return;
    }
    at++;
  }
  cJSON *man = cJSON_CreateObject();
  cJSON_AddStringToObject(man, "id", "app.movietime.meta");
  cJSON_AddStringToObject(man, "name", "MovieTime Meta");
  cJSON_AddStringToObject(man, "version", "1.0.0");
  cJSON *res = cJSON_CreateArray(); cJSON_AddItemToArray(res, cJSON_CreateString("meta"));
  cJSON_AddItemToObject(man, "resources", res);
  cJSON *types = cJSON_CreateArray(); cJSON_AddItemToArray(types, cJSON_CreateString("movie")); cJSON_AddItemToArray(types, cJSON_CreateString("series"));
  cJSON_AddItemToObject(man, "types", types);
  cJSON *ad = cJSON_CreateObject();
  cJSON_AddStringToObject(ad, "transportUrl", url);
  cJSON_AddItemToObject(ad, "manifest", man);
  cJSON_InsertItemInArray(out, 0, ad);
  store_set("adOn_app.movietime.meta", "true");
}
static void plugins_finish(PlugLoad *L) {
  if (!L || L != plugLoad) { if (L) { if (L->addons) cJSON_Delete(L->addons); free(L); } return; }
  plugLoad = NULL;
  if (L->addons) {
    meta_addon_put(L->addons);
    store_set_node("addons", L->addons);
    L->addons = NULL;
    store_flush();
    sb_addons_replaced();
    fprintf(stderr, "[movietime] plugins installed: %d\n", cJSON_GetArraySize(store_node("addons")));
  }
  lib_invalidate();
  board_invalidate();
  bootBusy = 0;
  if (L->cb) L->cb(1, NULL, L->ud);
  free(L);
}

static void addon_put(cJSON *out, const char *url, cJSON *man, int on) {
  if (!out || !url || !*url || !man) { if (man) cJSON_Delete(man); return; }
  cJSON *ad = cJSON_CreateObject();
  cJSON_AddStringToObject(ad, "transportUrl", url);
  cJSON_AddItemToObject(ad, "manifest", man);
  cJSON_AddItemToArray(out, ad);
  const char *id = js_str(man, "id", url);
  char key[180]; snprintf(key, sizeof key, "adOn_%s", id);
  store_set(key, on ? "true" : "false");
}

typedef struct { unsigned gen; int idx; char url[1024]; int on; } ManBox;
static void on_manifest(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; ManBox *m = ud; PlugLoad *L = plugLoad;
  if (L && L->gen == m->gen && st == 200 && body) {
    cJSON *man = net_json(body);
    if (man && cJSON_IsObject(man)) addon_put(L->addons, m->url, man, m->on);
    else if (man) net_json_free(man);
  }
  if (L && L->gen == m->gen && --L->pending <= 0) plugins_finish(L);
  free(m);
}

static void start_plugins(const cJSON *arr, MtCb cb, void *ud) {
  if (plugLoad) { PlugLoad *old = plugLoad; plugLoad = NULL; if (old->addons) cJSON_Delete(old->addons); free(old); }
  PlugLoad *L = calloc(1, sizeof *L);
  L->gen = ++plugGen; L->addons = cJSON_CreateArray(); L->cb = cb; L->ud = ud; plugLoad = L;
  if (!cJSON_IsArray(arr)) { cJSON_Delete(L->addons); L->addons = NULL; plugins_finish(L); return; }
  const cJSON *p;
  cJSON_ArrayForEach(p, arr) {
    const char *url = js_either(p, "manifest_url", "manifestUrl", NULL);
    if (!url || !*url) url = js_str(p, "transportUrl", NULL);
    if (!url || !*url) continue;
    int on = flag_of(p, "enabled", "enabled", 1);
    const cJSON *man = js_obj(p, "manifest");
    if (man) { addon_put(L->addons, url, cJSON_Duplicate(man, 1), on); continue; }
    ManBox *m = calloc(1, sizeof *m);
    m->gen = L->gen; m->on = on; snprintf(m->url, sizeof m->url, "%s", url);
    L->pending++;
    { char hdr[80]; mt_profile_hdr(hdr, sizeof hdr);
      if (hdr[0] && strstr(url, "movietime-sync.vercel.app")) net_get_hdr(url, hdr, on_manifest, m);
      else net_get(url, on_manifest, m); }
  }
  if (L->pending <= 0) plugins_finish(L);
}

static void lib_put_hist(const cJSON *h) {
  const char *id = js_either(h, "item_id", "itemId", NULL);
  if (!id || !*id) return;
  cJSON *lib = store_node("lib");
  if (!cJSON_IsObject(lib)) { lib = cJSON_CreateObject(); store_set_node("lib", lib); lib = store_node("lib"); }
  cJSON *it = cJSON_GetObjectItemCaseSensitive(lib, id);
  if (!it) {
    it = cJSON_CreateObject();
    cJSON_AddStringToObject(it, "_id", id);
    cJSON_AddBoolToObject(it, "removed", 1);
    cJSON_AddBoolToObject(it, "temp", 1);
    cJSON_AddItemToObject(lib, id, it);
  }
  const char *type = js_either(h, "item_type", "itemType", "movie");
  const char *name = js_str(h, "name", "");
  const char *poster = js_str(h, "poster", "");
  cJSON_DeleteItemFromObjectCaseSensitive(it, "type"); cJSON_AddStringToObject(it, "type", type);
  if (name && *name) { cJSON_DeleteItemFromObjectCaseSensitive(it, "name"); cJSON_AddStringToObject(it, "name", name); }
  if (poster && *poster) { cJSON_DeleteItemFromObjectCaseSensitive(it, "poster"); cJSON_AddStringToObject(it, "poster", poster); }
  cJSON *st = cJSON_GetObjectItemCaseSensitive(it, "state");
  if (!st) { st = cJSON_CreateObject(); cJSON_AddItemToObject(it, "state", st); }
  const char *vid = js_either(h, "video_id", "videoId", id);
  double off = num_of(h, "time_offset", "timeOffset", 0);
  double dur = num_of(h, "duration", "duration", 0);
  int times = (int)num_of(h, "times_watched", "timesWatched", num_of(h, "watch_count", "watchCount", 0));
  const char *ws = js_either(h, "watch_status", "watchStatus", "");
  int done = flag_of(h, "completed", "completed", 0) || (ws && !strcmp(ws, "completed"));
  if (done) { off = 0; if (times < 1) times = 1; }
  cJSON_DeleteItemFromObjectCaseSensitive(st, "timeOffset"); cJSON_AddNumberToObject(st, "timeOffset", off);
  cJSON_DeleteItemFromObjectCaseSensitive(st, "duration"); cJSON_AddNumberToObject(st, "duration", dur);
  cJSON_DeleteItemFromObjectCaseSensitive(st, "video_id"); cJSON_AddStringToObject(st, "video_id", vid ? vid : id);
  cJSON_DeleteItemFromObjectCaseSensitive(st, "timesWatched"); cJSON_AddNumberToObject(st, "timesWatched", times);
  lib_invalidate();
  store_set_node("lib", lib);
}

static void apply_history(const cJSON *arr) {
  if (!cJSON_IsArray(arr)) return;
  applying = 1;
  const cJSON *h; cJSON_ArrayForEach(h, arr) lib_put_hist(h);
  applying = 0;
  store_flush();
}

static int b64_val(unsigned char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}
static size_t b64_decode(const char *s, unsigned char *out, size_t cap) {
  unsigned v = 0; int bits = 0; size_t n = 0;
  for (; s && *s; s++) {
    if (*s == '=' || *s == '\n' || *s == '\r' || *s == ' ') continue;
    int d = b64_val((unsigned char)*s); if (d < 0) return 0;
    v = (v << 6) | (unsigned)d; bits += 6;
    if (bits >= 8) { bits -= 8; if (n >= cap) return 0; out[n++] = (unsigned char)(v >> bits); }
  }
  return n;
}
static void avatar_keep_image(const char *dataUrl) {
  avatar_drop_file();
  if (!dataUrl) return;
  const char *comma = strchr(dataUrl, ',');
  if (!comma || strncmp(dataUrl, "data:image/", 11)) return;
  const char *ext = "img";
  if (strstr(dataUrl, "image/png")) ext = "png";
  else if (strstr(dataUrl, "image/jpeg") || strstr(dataUrl, "image/jpg")) ext = "jpg";
  else if (strstr(dataUrl, "image/webp")) ext = "webp";
  unsigned char *raw = malloc(160 * 1024);
  if (!raw) return;
  size_t n = b64_decode(comma + 1, raw, 160 * 1024);
  if (!n) { free(raw); return; }
  char path[600];
  snprintf(path, sizeof path, "%s/mt-avatar-%u.%s", plat_data_dir(), ++profGen, ext);
  FILE *f = fopen(path, "wb");
  if (f) { fwrite(raw, 1, n, f); fclose(f); snprintf(avFile, sizeof avFile, "file://%s", path); store_root_set("mtAvPath", avFile); }
  free(raw);
}
static void apply_public_profile(const cJSON *prof) {
  if (!prof) return;
  const char *canon = js_either(prof, "user_profile_id", "userProfileId", NULL);
  if (canon && *canon) store_root_set("mtProfile", canon);
  const char *nm = js_either(prof, "display_name", "displayName", NULL);
  if (nm) store_root_set("mtName", nm);
  { const cJSON *rs = js_arr(prof, "rating_sources"); if (!rs) rs = js_arr(prof, "ratingSources");
    if (!rs) { const cJSON *st = js_obj(prof, "settings"); rs = js_arr(st, "rating_sources"); if (!rs) rs = js_arr(st, "ratingSources"); }
    if (rs) { const char *ids[10]; int n = 0; const cJSON *x; cJSON_ArrayForEach(x, rs) if (n < 10 && cJSON_IsString(x) && x->valuestring) ids[n++] = x->valuestring;
      extern void mt_rating_sources_set_local(const char *const *ids, int n); if (n) mt_rating_sources_set_local(ids, n); } }
  const cJSON *av = cJSON_GetObjectItemCaseSensitive(prof, "avatar");
  if (!av || cJSON_IsNull(av)) {
    store_root_set("mtAvKind", ""); store_root_set("mtAvId", ""); avatar_drop_file();
  } else if (cJSON_IsObject(av)) {
    const char *kind = js_str(av, "kind", "");
    if (!strcmp(kind, "preset")) {
      const char *id = js_str(av, "id", "");
      store_root_set("mtAvKind", "preset"); store_root_set("mtAvId", id); avatar_drop_file();
    } else if (!strcmp(kind, "image")) {
      const char *url = js_str(av, "data_url", NULL); if (!url) url = js_str(av, "dataUrl", "");
      store_root_set("mtAvKind", "image"); store_root_set("mtAvId", ""); avatar_keep_image(url);
    }
  }
  profGen++;
  store_flush();
}

static void apply_bootstrap(cJSON *j, MtCb cb, void *ud) {
  const cJSON *prof = js_obj(j, "profile");
  allowEdits = flag_of(prof, "allow_user_plugin_edits", "allowUserPluginEdits", 1);
  store_root_set("mtAllowEdits", allowEdits ? "true" : "false");
  apply_public_profile(prof);
  apply_settings(js_obj(j, "settings"));
  apply_history(js_arr(j, "history"));
  snapshot_settings();
  start_plugins(js_arr(j, "plugins"), cb, ud);
}

typedef struct { MtCb cb; void *ud; char id[40]; } BootBox;
static void on_boot(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; BootBox *b = ud;
  cJSON *j = (st == 200 && body) ? net_json(body) : NULL;
  if (st == 200 && j && js_obj(j, "profile")) {
    store_root_set("mtProfile", b->id);
    fprintf(stderr, "[movietime] bootstrap ok\n");
    apply_bootstrap(j, b->cb, b->ud);
  } else {
    bootBusy = 0;
    const char *err = st == 404 ? "Profile not found" : st == 403 ? "Profile is disabled" : st == 0 ? "Could not connect" : "Could not connect";
    if (j) { const char *e = js_str(j, "error", NULL); if (e && *e) err = e; }
    if (st == 404 || st == 403) sessionBad = st == 403 ? 2 : 1;
    fprintf(stderr, "[movietime] bootstrap failed (%d)\n", st);
    if (b->cb) b->cb(0, err, b->ud);
  }
  if (j) net_json_free(j);
  free(b);
}

void mt_bootstrap(const char *profileId, MtCb cb, void *ud) {
  char id[40];
  if (!mt_canon_id(profileId, id, sizeof id)) { if (cb) cb(0, "Enter your profile ID", ud); return; }
  if (bootBusy) { if (cb) cb(0, "Connecting…", ud); return; }
  bootBusy = 1;
  char url[240], hdr[80]; snprintf(url, sizeof url, MT_BASE "/api/v1/profiles/%s/bootstrap", id);
  snprintf(hdr, sizeof hdr, "X-MovieTime-Profile: %s", id);
  BootBox *b = calloc(1, sizeof *b); b->cb = cb; b->ud = ud; snprintf(b->id, sizeof b->id, "%s", id);
  net_get_hdr(url, hdr, on_boot, b);
}

static void on_refresh_done(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; (void)ud;
  cJSON *j = st == 200 && body ? net_json(body) : NULL;
  if (st == 200 && j && js_obj(j, "profile")) apply_bootstrap(j, NULL, NULL);
  else {
    bootBusy = 0;
    if (st == 404 || st == 403) sessionBad = st == 403 ? 2 : 1;
  }
  if (j) net_json_free(j);
}

void mt_refresh(void) {
  if (!mt_connected() || bootBusy) return;
  bootBusy = 1;
  char url[240], hdr[80]; url_profile(url, sizeof url, "/bootstrap"); mt_profile_hdr(hdr, sizeof hdr);
  if (hdr[0]) net_get_hdr(url, hdr, on_refresh_done, NULL); else net_get(url, on_refresh_done, NULL);
}

static cJSON *settings_body(void) {
  static const int SZ[] = { 72, 80, 100, 120, 140, 160, 180, 200, 225, 250, 300 };
  int si = atoi(store_get("subtitleSize", "2")); if (si < 0 || si > 10) si = 2;
  cJSON *o = cJSON_CreateObject();
  const char *ui = store_get("uiLang", "en");
  cJSON_AddStringToObject(o, "interface_language", !strcmp(ui, "ro") ? "ron" : !strcmp(ui, "en") ? "eng" : ui);
  cJSON *langs = cJSON_CreateArray();
  const char *pk[3] = { "subsPref1", "subsPref2", "subsPref3" };
  for (int i = 0; i < 3; i++) { const char *v = store_get(pk[i], ""); if (v[0]) cJSON_AddItemToArray(langs, cJSON_CreateString(v)); }
  cJSON_AddItemToObject(o, "preferred_subtitle_languages", langs);
  cJSON_AddBoolToObject(o, "only_preferred_subtitles", !strcmp(store_get("subsOnlyPref", "false"), "true"));
  cJSON_AddBoolToObject(o, "continuous_subtitle_autosync", !strcmp(store_get("subsContSync", "false"), "true"));
  cJSON_AddStringToObject(o, "default_audio_language", store_get("defaultAudioTrack", "orig"));
  cJSON_AddNumberToObject(o, "subtitles_size", SZ[si]);
  const char *off = store_get("subsOffset", "");
  cJSON_AddNumberToObject(o, "subtitles_offset", off[0] ? atof(off) : atof(store_get("subsPosPct", "8")));
  cJSON_AddStringToObject(o, "subtitles_text_color", store_get("subsColor", "#ffffff"));
  cJSON_AddBoolToObject(o, "subtitles_bold", !strcmp(store_get("subsBold", "false"), "true"));
  cJSON_AddStringToObject(o, "subtitles_outline_color", store_get("subsOutlineColor", "#000000"));
  const char *bg = store_get("subsBgStyle", "0");
  cJSON_AddBoolToObject(o, "subtitles_background_enabled", strcmp(bg, "0") != 0);
  cJSON_AddStringToObject(o, "subtitles_background_style", !strcmp(bg, ".6") ? "box" : !strcmp(bg, "1") ? "outline" : "none");
  cJSON_AddStringToObject(o, "subtitles_background_color", store_get("subsBgColor", "#000000"));
  const char *op = store_get("subsBgOpacity", "");
  cJSON_AddNumberToObject(o, "subtitles_background_opacity", op[0] ? atof(op) : (!strcmp(bg, ".6") ? 0.6 : !strcmp(bg, "1") ? 1 : 0));
  return o;
}

static void on_settings_put(int st, const unsigned char *body, size_t len, void *ud) {
  (void)body; (void)len; (void)ud; setBusy = 0;
  if (st >= 200 && st < 300) snapshot_settings();
  else setDue = 0; /* try again on the next change */
}

void mt_push_settings(void) {
  if (!mt_connected() || applying || setBusy) return;
  setBusy = 1;
  cJSON *o = settings_body(); char *body = cJSON_PrintUnformatted(o); cJSON_Delete(o);
  char url[240], hdr[160]; url_profile(url, sizeof url, "/settings");
  snprintf(hdr, sizeof hdr, "Content-Type: application/json\nX-MovieTime-Profile: %s", mt_profile_id());
  net_send("PUT", url, hdr, body, body ? strlen(body) : 0, 20000, on_settings_put, NULL);
  free(body);
}

void mt_note_setting(const char *key) { (void)key; if (!applying && mt_connected()) setDue = 1; }

void mt_meta_ensure(void) {
  if (!mt_connected()) return;
  char url[240]; mt_meta_manifest(url, sizeof url);
  if (!url[0]) return;
  cJSON *list = store_node("addons");
  if (cJSON_IsArray(list)) {
    const cJSON *first = cJSON_GetArrayItem(list, 0);
    if (first && mt_is_meta_addon(first) && !strcmp(js_str(first, "transportUrl", ""), url)
        && !strcmp(js_str(js_obj(first, "manifest"), "name", ""), "MovieTime Meta")) return;
  }
  if (!cJSON_IsArray(list)) { list = cJSON_CreateArray(); meta_addon_put(list); store_set_node("addons", list); sb_addons_replaced(); return; }
  meta_addon_put(list);
  store_set_node("addons", list);
  sb_addons_replaced();
}

void mt_tick(void) {
  if (!mt_connected() || applying) return;
  mt_meta_ensure();
  char now[1600];
  snprintf(now, sizeof now, "%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s",
    store_get("uiLang", ""), store_get("subsPref1", ""), store_get("subsPref2", ""), store_get("subsPref3", ""),
    store_get("subsOnlyPref", ""), store_get("subsContSync", ""), store_get("defaultAudioTrack", ""),
    store_get("subtitleSize", ""), store_get("subsPosPct", ""), store_get("subsColor", ""), store_get("subsOutlineColor", ""),
    store_get("subsBold", ""), store_get("subsBgStyle", ""), store_get("subsBgColor", ""), store_get("subsBgOpacity", ""),
    store_get("subsOffset", ""));
  if (lastSet[0] && strcmp(now, lastSet)) setDue = 1;
  if (setDue && !setBusy) { setDue = 0; mt_push_settings(); }
  allowEdits = strcmp(store_root_get("mtAllowEdits", "true"), "false") != 0;
}

void mt_watch_add(double dtSec, int playing) { if (playing && dtSec > 0 && dtSec < 2) watchMs += dtSec * 1000.0; }
long mt_watch_delta(void) { return (long)watchMs; }

static char playSubLang[24], playSubLabel[96], playAddon[96], playSource[160], playQuality[24];

static cJSON *histPend; static long histPendDelta;

static void post_history(cJSON *item, long delta);

static void on_hist(int st, const unsigned char *body, size_t len, void *ud) {
  (void)body; (void)len;
  long sent = (long)(intptr_t)ud; histBusy = 0;
  if (st >= 200 && st < 300) { watchMs -= sent; if (watchMs < 0) watchMs = 0; }
  if (histPend) {
    cJSON *next = histPend; long d = histPendDelta; histPend = NULL; histPendDelta = 0;
    cJSON_DeleteItemFromObjectCaseSensitive(next, "time_watched_delta_ms");
    cJSON_AddNumberToObject(next, "time_watched_delta_ms", mt_watch_delta());
    post_history(next, mt_watch_delta());
    (void)d;
  }
}

static void post_history(cJSON *item, long delta) {
  if (!mt_connected() || !item) { cJSON_Delete(item); return; }
  if (histBusy) {
    if (histPend) cJSON_Delete(histPend);
    histPend = item; histPendDelta = delta; return;
  }
  histBusy = 1;
  cJSON *arr = cJSON_CreateArray(); cJSON_AddItemToArray(arr, item);
  cJSON *root = cJSON_CreateObject(); cJSON_AddItemToObject(root, "items", arr);
  char *body = cJSON_PrintUnformatted(root); cJSON_Delete(root);
  char url[240], hdr[160]; url_profile(url, sizeof url, "/history/sync");
  snprintf(hdr, sizeof hdr, "Content-Type: application/json\nX-MovieTime-Profile: %s", mt_profile_id());
  net_send("POST", url, hdr, body, body ? strlen(body) : 0, 20000, on_hist, (void *)(intptr_t)delta);
  free(body);
}

void mt_note_playback(const char *subLang, const char *subLabel, const char *addon, const char *source, const char *quality) {
  snprintf(playSubLang, sizeof playSubLang, "%s", subLang ? subLang : "");
  snprintf(playSubLabel, sizeof playSubLabel, "%s", subLabel ? subLabel : "");
  snprintf(playAddon, sizeof playAddon, "%s", addon ? addon : "");
  mt_sanitize_source(source, playSource, sizeof playSource);
  snprintf(playQuality, sizeof playQuality, "%s", quality ? quality : "");
}

void mt_history_push(const cJSON *libItem, int completed, long deltaMs) {
  if (!mt_connected() || applying || !libItem) return;
  const cJSON *st = js_obj(libItem, "state");
  const char *id = js_str(libItem, "_id", "");
  if (!id[0]) return;
  const char *vid = js_str(st, "video_id", id);
  double off = js_num(st, "timeOffset", 0), dur = js_num(st, "duration", 0);
  int times = (int)js_num(st, "timesWatched", 0);
  int done = completed || (times > 0 && off <= 0);
  const char *status = done ? "completed" : off > 0 ? "in_progress" : "not_started";
  int season = 0, episode = 0; mt_parse_season_episode(vid, &season, &episode);
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "item_id", id);
  cJSON_AddStringToObject(o, "item_type", js_str(libItem, "type", "movie"));
  cJSON_AddStringToObject(o, "name", js_str(libItem, "name", ""));
  cJSON_AddStringToObject(o, "poster", js_str(libItem, "poster", ""));
  cJSON_AddStringToObject(o, "video_id", vid);
  cJSON_AddNumberToObject(o, "time_offset", off);
  cJSON_AddNumberToObject(o, "duration", dur);
  cJSON_AddStringToObject(o, "watch_status", status);
  cJSON_AddBoolToObject(o, "completed", done);
  cJSON_AddNumberToObject(o, "times_watched", times);
  if (season) cJSON_AddNumberToObject(o, "season", season);
  if (episode) cJSON_AddNumberToObject(o, "episode", episode);
  cJSON_AddNumberToObject(o, "time_watched_delta_ms", deltaMs);
  if (playSubLang[0]) cJSON_AddStringToObject(o, "subtitle_lang", playSubLang);
  if (playSubLabel[0]) cJSON_AddStringToObject(o, "subtitle_label", playSubLabel);
  if (playAddon[0]) cJSON_AddStringToObject(o, "source_addon", playAddon);
  if (playSource[0]) cJSON_AddStringToObject(o, "source_name", playSource);
  if (playQuality[0]) cJSON_AddStringToObject(o, "source_quality", playQuality);
  cJSON_AddStringToObject(o, "device_platform", MT_PLATFORM);
  post_history(o, deltaMs);
}

void mt_history_mark(const char *id, const char *type, const char *name, const char *poster,
                     const char *videoId, int season, int episode) {
  if (!mt_connected() || !id) return;
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "item_id", id);
  cJSON_AddStringToObject(o, "item_type", type ? type : "movie");
  cJSON_AddStringToObject(o, "name", name ? name : "");
  cJSON_AddStringToObject(o, "poster", poster ? poster : "");
  cJSON_AddStringToObject(o, "video_id", videoId && *videoId ? videoId : id);
  cJSON_AddNumberToObject(o, "time_offset", 0);
  cJSON_AddStringToObject(o, "watch_status", "completed");
  cJSON_AddBoolToObject(o, "completed", 1);
  { cJSON *lib = lib_get(id); int times = lib ? (int)js_num(js_obj(lib, "state"), "timesWatched", 1) : 1; if (times < 1) times = 1;
    cJSON_AddNumberToObject(o, "times_watched", times); }
  if (season) cJSON_AddNumberToObject(o, "season", season);
  if (episode) cJSON_AddNumberToObject(o, "episode", episode);
  cJSON_AddNumberToObject(o, "time_watched_delta_ms", mt_watch_delta());
  cJSON_AddStringToObject(o, "device_platform", MT_PLATFORM);
  post_history(o, mt_watch_delta());
}

void mt_subtitle_missing(const char *itemId, const char *videoId, const char *itemType, const char *title,
                         int season, int episode, const char *reason,
                         const char *const *available, int nAvailable,
                         const char *sourceAddon, const char *sourceName) {
  if (!mt_connected() || (!itemId && !videoId)) return;
  cJSON *o = cJSON_CreateObject();
  if (itemId) cJSON_AddStringToObject(o, "item_id", itemId);
  if (videoId) cJSON_AddStringToObject(o, "video_id", videoId);
  if (itemType) cJSON_AddStringToObject(o, "item_type", itemType);
  if (title) cJSON_AddStringToObject(o, "title", title);
  if (season) cJSON_AddNumberToObject(o, "season", season);
  if (episode) cJSON_AddNumberToObject(o, "episode", episode);
  cJSON_AddStringToObject(o, "reason", reason ? reason : "unknown");
  cJSON *pref = cJSON_CreateArray();
  for (int i = 0; i < preflang_count(); i++) cJSON_AddItemToArray(pref, cJSON_CreateString(preflang_at(i)));
  cJSON_AddItemToObject(o, "preferred_languages", pref);
  cJSON *av = cJSON_CreateArray();
  for (int i = 0; i < nAvailable; i++) if (available[i]) cJSON_AddItemToArray(av, cJSON_CreateString(available[i]));
  cJSON_AddItemToObject(o, "available_languages", av);
  if (sourceAddon) cJSON_AddStringToObject(o, "source_addon", sourceAddon);
  char clean[160]; mt_sanitize_source(sourceName, clean, sizeof clean);
  if (clean[0]) cJSON_AddStringToObject(o, "source_name", clean);
  cJSON_AddStringToObject(o, "device_platform", MT_PLATFORM);
  char *body = cJSON_PrintUnformatted(o); cJSON_Delete(o);
  char url[240], hdr[160]; url_profile(url, sizeof url, "/subtitle-missing");
  snprintf(hdr, sizeof hdr, "Content-Type: application/json\nX-MovieTime-Profile: %s", mt_profile_id());
  net_send("POST", url, hdr, body, body ? strlen(body) : 0, 20000, NULL, NULL);
  free(body);
}

int mt_sub_remembered(const char *itemId) {
  if (!itemId) return 0;
  cJSON *a = cJSON_Parse(store_root_get("mtSubOk", "[]"));
  int hit = 0; const cJSON *e;
  if (cJSON_IsArray(a)) cJSON_ArrayForEach(e, a) if (cJSON_IsString(e) && !strcmp(e->valuestring, itemId)) hit = 1;
  cJSON_Delete(a); return hit;
}
void mt_sub_remember(const char *itemId) {
  if (!itemId || mt_sub_remembered(itemId)) return;
  cJSON *a = cJSON_Parse(store_root_get("mtSubOk", "[]"));
  if (!cJSON_IsArray(a)) { cJSON_Delete(a); a = cJSON_CreateArray(); }
  cJSON_AddItemToArray(a, cJSON_CreateString(itemId));
  char *s = cJSON_PrintUnformatted(a); cJSON_Delete(a);
  if (s) { store_root_set("mtSubOk", s); store_flush(); free(s); }
}

static void on_cine(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; (void)ud; cineBusy = 0;
  nCine = 0;
  cJSON *j = st == 200 && body ? net_json(body) : NULL;
  const cJSON *metas = j ? js_arr(j, "metas") : NULL, *m;
  if (metas) cJSON_ArrayForEach(m, metas) {
    if (nCine >= 40) break;
    const char *id = js_str(m, "id", "");
    if (strncmp(id, "tt", 2)) continue;
    Item *it = &cine[nCine++]; memset(it, 0, sizeof *it);
    snprintf(it->id, sizeof it->id, "%s", id);
    snprintf(it->type, sizeof it->type, "%s", js_str(m, "type", "movie"));
    snprintf(it->name, sizeof it->name, "%s", js_str(m, "name", ""));
    snprintf(it->poster, sizeof it->poster, "%s", js_str(m, "poster", ""));
    snprintf(it->background, sizeof it->background, "%s", js_str(m, "background", ""));
    snprintf(it->description, sizeof it->description, "%s", js_str(m, "description", ""));
    const char *st = js_either(m, "digital_status", "digitalStatus", "unknown");
    const char *dt = js_either(m, "digital_release_date", "digitalReleaseDate", "");
    snprintf(cineSt[nCine - 1], sizeof cineSt[0], "%s", st && *st ? st : "unknown");
    snprintf(cineDt[nCine - 1], sizeof cineDt[0], "%s", dt ? dt : "");
  }
  if (j) net_json_free(j);
  cineGen++;
}

void mt_cinema_ensure(void) {
  static double at;
  double now = (double)time(NULL);
  if (cineBusy || (nCine && now - at < 1800) || (!nCine && at && now - at < 60)) return;
  cineBusy = 1; at = now;
  { char hdr[80]; mt_profile_hdr(hdr, sizeof hdr); if (hdr[0]) net_get_hdr(MT_BASE "/api/v1/catalog/in-cinema", hdr, on_cine, NULL); else net_get(MT_BASE "/api/v1/catalog/in-cinema", on_cine, NULL); }
}
int mt_cinema_items(ItemList *out) {
  memset(out, 0, sizeof *out);
  if (nCine <= 0) return 0;
  out->items = malloc(sizeof(Item) * (size_t)nCine);
  if (!out->items) return 0;
  memcpy(out->items, cine, sizeof(Item) * (size_t)nCine);
  out->n = nCine; out->total = nCine; return nCine;
}
unsigned mt_cinema_gen(void) { return cineGen; }

int mt_cinema_cached(const char *imdbId, char *status, size_t statusCap, char *date, size_t dateCap) {
  if (status && statusCap) status[0] = 0;
  if (date && dateCap) date[0] = 0;
  if (!imdbId) return 0;
  for (int i = 0; i < nCine; i++) if (!strcmp(cine[i].id, imdbId)) {
    if (status && statusCap) snprintf(status, statusCap, "%s", cineSt[i]);
    if (date && dateCap) snprintf(date, dateCap, "%s", cineDt[i]);
    return 1;
  }
  return 0;
}

typedef struct { MtCinemaCb cb; void *ud; char id[24]; } CineAsk;
static void on_cine_one(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; CineAsk *a = ud;
  cJSON *j = body ? net_json(body) : NULL;
  int found = -1; char status[16] = "", date[16] = "";
  if (st == 404) found = 0;
  else if (st == 200 && j) {
    found = 1;
    const char *s = js_either(j, "digital_status", "digitalStatus", "unknown");
    const char *d = js_either(j, "digital_release_date", "digitalReleaseDate", "");
    snprintf(status, sizeof status, "%s", s && *s ? s : "unknown");
    snprintf(date, sizeof date, "%s", d ? d : "");
    for (int i = 0; i < nCine; i++) if (!strcmp(cine[i].id, a->id)) {
      snprintf(cineSt[i], sizeof cineSt[0], "%s", status);
      snprintf(cineDt[i], sizeof cineDt[0], "%s", date);
    }
  }
  if (j) net_json_free(j);
  if (a->cb) a->cb(found, status, date, a->ud);
  free(a);
}
void mt_cinema_ask(const char *imdbId, MtCinemaCb cb, void *ud) {
  if (!imdbId || strncmp(imdbId, "tt", 2)) { if (cb) cb(0, "", "", ud); return; }
  char url[240]; snprintf(url, sizeof url, MT_BASE "/api/v1/catalog/in-cinema/%s", imdbId);
  CineAsk *a = calloc(1, sizeof *a); if (!a) { if (cb) cb(-1, "", "", ud); return; }
  a->cb = cb; a->ud = ud; snprintf(a->id, sizeof a->id, "%s", imdbId);
  { char hdr[80]; mt_profile_hdr(hdr, sizeof hdr); if (hdr[0]) net_get_hdr(url, hdr, on_cine_one, a); else net_get(url, on_cine_one, a); }
}

typedef struct { MtCb cb; void *ud; } ProfAsk;
static void on_prof_patch(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; ProfAsk *a = ud; profBusy = 0;
  cJSON *j = body ? net_json(body) : NULL;
  if (st == 200 && j && (js_str(j, "display_name", NULL) || js_str(j, "displayName", NULL) || cJSON_GetObjectItemCaseSensitive(j, "avatar") || js_str(j, "user_profile_id", NULL) || js_arr(j, "rating_sources") || js_arr(j, "ratingSources"))) {
    apply_public_profile(j);
    if (a->cb) a->cb(1, NULL, a->ud);
  } else {
    const char *err = st == 0 ? "Could not connect" : "Could not save the profile";
    if (j) { const char *e = js_str(j, "error", NULL); if (e && *e) err = e; }
    if (a->cb) a->cb(0, err, a->ud);
  }
  if (j) net_json_free(j);
  free(a);
}
static void patch_profile(cJSON *body, MtCb cb, void *ud) {
  if (!mt_connected()) { cJSON_Delete(body); if (cb) cb(0, "Could not connect", ud); return; }
  if (profBusy) { cJSON_Delete(body); if (cb) cb(0, "Could not save the profile", ud); return; }
  char *s = cJSON_PrintUnformatted(body); cJSON_Delete(body);
  if (!s) { if (cb) cb(0, "Could not save the profile", ud); return; }
  profBusy = 1;
  ProfAsk *a = calloc(1, sizeof *a); a->cb = cb; a->ud = ud;
  char url[240], hdr[160]; url_profile(url, sizeof url, "");
  snprintf(hdr, sizeof hdr, "Content-Type: application/json\nX-MovieTime-Profile: %s", mt_profile_id());
  net_send("PATCH", url, hdr, s, strlen(s), 20000, on_prof_patch, a);
  free(s);
}
void mt_set_display_name(const char *name, MtCb cb, void *ud) {
  char clean[96];
  if (!mt_display_name_ok(name, clean, sizeof clean)) { if (cb) cb(0, "The name must be 1 to 32 characters", ud); return; }
  cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "display_name", clean);
  patch_profile(o, cb, ud);
}
void mt_set_rating_sources(const char *const *ids, int n, MtCb cb, void *ud) {
  cJSON *o = cJSON_CreateObject(), *arr = cJSON_CreateArray();
  for (int i = 0; i < n && ids && ids[i]; i++) cJSON_AddItemToArray(arr, cJSON_CreateString(ids[i]));
  cJSON_AddItemToObject(o, "rating_sources", arr);
  extern void mt_rating_sources_set_local(const char *const *ids, int n);
  mt_rating_sources_set_local(ids, n);
  patch_profile(o, cb, ud);
}
void mt_set_avatar_preset(const char *id, MtCb cb, void *ud) {
  if (!id || !mt_avatar_preset_known(id)) { if (cb) cb(0, "Could not save the profile", ud); return; }
  cJSON *o = cJSON_CreateObject(), *av = cJSON_CreateObject();
  cJSON_AddStringToObject(av, "kind", "preset"); cJSON_AddStringToObject(av, "id", id);
  cJSON_AddItemToObject(o, "avatar", av);
  patch_profile(o, cb, ud);
}
void mt_clear_avatar(MtCb cb, void *ud) {
  cJSON *o = cJSON_CreateObject(); cJSON_AddNullToObject(o, "avatar");
  patch_profile(o, cb, ud);
}
