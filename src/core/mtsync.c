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
  cJSON_AddNumberToObject(s, "timeWatched", off); cJSON_AddNumberToObject(s, "timeOffset", off);
  cJSON_AddNumberToObject(s, "overallTimeWatched", off); cJSON_AddNumberToObject(s, "timesWatched", jb2(h, "watched", "watched", 0) ? 1 : 0);
  cJSON_AddNumberToObject(s, "flaggedWatched", jb2(h, "watched", "watched", 0) ? 1 : 0);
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
  applying = 0;
}

void mtsync_apply_plugins(const cJSON *plugins) {
  cJSON *ad = mtsync_plugins_to_addons(plugins);
  store_set_node("addons", ad); store_flush();
  extern void sb_addons_replaced(void); sb_addons_replaced();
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

static void apply_profile(const cJSON *j) {
  const cJSON *p = js_obj(j, "profile"); if (!p) return;
  const char *id = js2(p, "user_profile_id", "userProfileId", mtsync_profile_id());
  char nid[MT_ID_MAX]; if (mtsync_norm_id(id, nid, sizeof nid)) store_set("mtProfileId", nid);
  const char *dn = js2(p, "display_name", "displayName", nid);
  store_set("mtDisplayName", dn ? dn : nid);
  int allow = jb2(p, "allow_user_plugin_edits", "allowUserPluginEdits", 1);
  store_set("mtAllowPluginEdits", allow ? "true" : "false");
  cJSON *u = cJSON_CreateObject();
  cJSON_AddStringToObject(u, "_id", nid); cJSON_AddStringToObject(u, "email", dn ? dn : nid);
  store_set_node("user", u);
  profiles_account_enter(nid);
  profiles_set_ask_at_start(0);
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
  if (cb) cb(1, NULL, u);
}

static void start_boot(const char *id, int replace, MtCb cb, void *ud) {
  if (inflight) { if (cb) cb(0, "Sync already running", ud); return; }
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
      store_set("mtProfileId", pendingId); apply_boot(j, 1); net_json_free(j);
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

cJSON *mtsync_history_item_json(const MtHist *h) {
  cJSON *o = cJSON_CreateObject(); if (!h) return o;
  cJSON_AddStringToObject(o, "item_id", h->item_id);
  cJSON_AddStringToObject(o, "item_type", h->item_type);
  cJSON_AddStringToObject(o, "name", h->name);
  cJSON_AddNumberToObject(o, "time_offset", h->time_offset);
  cJSON_AddNumberToObject(o, "duration", h->duration);
  cJSON_AddBoolToObject(o, "watched", h->watched);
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

static void on_hist(int st, const unsigned char *b, size_t n, void *ud) {
  (void)b; (void)n; (void)ud;
  if (st == 403 && mtsync_signed_in()) { mtsync_sign_out(); disabled = 1; }
}

static void send_hist(void) {
  if (!mtsync_signed_in() || !havePlay) return;
  MtHist h = lastPlay; mtsync_fill_device(&h);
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
  cJSON *pref = cJSON_CreateArray();
  for (int i = 0; i < e->npref && i < 3; i++) if (e->preferred[i][0]) cJSON_AddItemToArray(pref, cJSON_CreateString(e->preferred[i]));
  cJSON_AddItemToObject(o, "preferred_languages", pref);
  cJSON *av = cJSON_CreateArray();
  for (int i = 0; i < e->navail && i < 24; i++) if (e->available[i][0]) cJSON_AddItemToArray(av, cJSON_CreateString(e->available[i]));
  cJSON_AddItemToObject(o, "available_languages", av);
  cJSON_AddNumberToObject(o, "total_subtitles_returned", e->total_subtitles);
  cJSON *ad = cJSON_CreateArray();
  for (int i = 0; i < e->naddons && i < 16; i++) if (e->addons[i][0]) cJSON_AddItemToArray(ad, cJSON_CreateString(e->addons[i]));
  cJSON_AddItemToObject(o, "subtitle_addons_queried", ad);
  cJSON_AddStringToObject(o, "source_addon", e->source_addon);
  char src[256]; mtsync_safe_source_name(e->source_name, e->source_addon, src, sizeof src);
  cJSON_AddStringToObject(o, "source_name", src);
  cJSON_AddStringToObject(o, "reason", e->reason);
  cJSON_AddStringToObject(o, "action", e->action);
  cJSON_AddStringToObject(o, "device_platform", e->device_platform[0] ? e->device_platform : "android-tv");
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
    if (!x.device_platform[0]) snprintf(x.device_platform, sizeof x.device_platform, "%s", h.device_platform);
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
  sb_forget_local();
}
int mtsync_disabled_take(void) { int d = disabled; disabled = 0; return d; }
