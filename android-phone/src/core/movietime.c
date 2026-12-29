#include "core/movietime.h"
#include "core/movietime_json.h"
#include "core/movietime_avatar.h"
#include "core/store.h"
#include "core/stremio.h"
#include "core/net.h"
#include "core/json.h"
#include "core/i18n.h"
#include "platform/plat.h"
#include "core/update.h"
#include "core/subpref.h"
#include "core/ratings.h"
#include "core/secrets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL.h>

#if defined(SB_PHONE) && defined(__ANDROID__)
extern const char *pplat_device_model(void) __attribute__((weak));
#endif

static void send_json(const char *method, const char *path, cJSON *body);
static void push_history(void);
static void mt_avatar_apply_json(const cJSON *body);
static void mt_avatar_forget(void);

static int applying, settingsDirty, historyDirty, pluginsDirty, lost, busy, historyFlight;
static Uint32 settingsAt, historyAt, pluginsAt, bootOkAt;
static char baseBuf[260];

static const char *const PREF_KEYS[] = {
  "uiLang", "subsPrefLangs", "subsOnlyPref", "subsContSync", "subsLang", "subsMode",
  "subtitleSize", "subsFont", "subsFontAr", "subsColor", "subsOutlineColor", "subsBgStyle",
  "subsBold", "subsBright", "subsPosPct", "subsPosition", "subsAssStyle",
  "seekStep", "bingeWatch", "enableNextVideo", "nextCard", "showChapters", "seekPreviews",
  "seekPreviewsWait", "skipIntro", "aspectMode", "trailerPlace", "bgTrailer", "bgTrailerVol",
  "defaultAudioTrack", "enableDefaultAudioTrack", NULL
};

void mt_init(void) {
  const char *saved = store_get("mtSyncUrl", NULL);
  char migrated[260];
  if (saved && mt_migrate_base(saved, migrated, sizeof migrated)) {
    store_set("mtSyncUrl", migrated);
    store_flush();
    saved = migrated;
  }
  mt_normalize_base(saved && saved[0] ? saved : MT_DEFAULT_URL, baseBuf, sizeof baseBuf);
#ifdef SB_PHONE
  const char *model = plat_device_name();
#if defined(__ANDROID__)
  if (pplat_device_model) model = pplat_device_model();
#endif
  mt_history_device("android-phone", model, update_current());
#endif
  sb_meta_system_sync();
}
int mt_active(void) { const char *id = store_get("mtProfileId", ""); return id && id[0]; }
const char *mt_profile_id(void) { return store_get("mtProfileId", ""); }
const char *mt_display_name(void) { return store_get("mtDisplayName", ""); }
const char *mt_avatar_kind(void) { return store_get("mtAvatarKind", ""); }
const char *mt_avatar_id(void) { return store_get("mtAvatarId", ""); }
const char *mt_avatar_file(void) {
  static char path[1100];
  if (strcmp(mt_avatar_kind(), "image")) { path[0] = 0; return path; }
  snprintf(path, sizeof path, "%s/mt-avatar-%s.jpg", store_data_dir(), store_get("mtAvatarGen", "0"));
  return path;
}
const char *mt_base_url(void) { if (!baseBuf[0]) mt_init(); return baseBuf; }
void mt_set_base_url(const char *url) {
  char b[260];
  if (!mt_base_url_ok(url)) return;
  if (!mt_migrate_base(url, b, sizeof b)) mt_normalize_base(url, b, sizeof b);
  snprintf(baseBuf, sizeof baseBuf, "%s", b);
  store_set("mtSyncUrl", baseBuf);
  store_flush();
}
int mt_plugins_editable(void) { return mt_active() && !strcmp(store_get("mtAllowPlugins", "false"), "true"); }
int mt_session_lost_take(void) { int v = lost; lost = 0; return v; }

static int pref_key(const char *k) {
  if (!k) return 0;
  for (int i = 0; PREF_KEYS[i]; i++) if (!strcmp(PREF_KEYS[i], k)) return 1;
  return 0;
}
void mt_note_pref(const char *key) { if (applying || !mt_active() || !pref_key(key)) return; settingsDirty = 1; settingsAt = SDL_GetTicks(); }
void mt_note_history(void) { if (applying || !mt_active()) return; historyDirty = 1; historyAt = SDL_GetTicks(); }
void mt_sync_history_now(void) {
  if (applying || !mt_active()) return;
  push_history();
}
void mt_note_plugins(void) { if (applying || !mt_plugins_editable()) return; pluginsDirty = 1; pluginsAt = SDL_GetTicks(); }

static cJSON *prefs_snapshot(void) {
  cJSON *o = cJSON_CreateObject();
  for (int i = 0; PREF_KEYS[i]; i++) {
    const char *v = store_get(PREF_KEYS[i], NULL);
    if (v) cJSON_AddStringToObject(o, PREF_KEYS[i], v);
  }
  return o;
}

static void apply_settings(const cJSON *settings) {
  if (!settings) return;
  cJSON *prefs = prefs_snapshot();
  mt_settings_apply(prefs, settings);
  applying = 1;
  for (int i = 0; PREF_KEYS[i]; i++) {
    const char *v = js_str(prefs, PREF_KEYS[i], NULL);
    if (v) store_set(PREF_KEYS[i], v);
  }
  applying = 0;
  const char *lang = store_get("uiLang", "auto");
  i18n_init(plat_asset_dir(), lang);
  cJSON_Delete(prefs);
}

static void apply_plugins(const cJSON *plugins) {
  if (!plugins) return;
  cJSON *addons = mt_plugins_to_addons(plugins);
  applying = 1;
  store_set_node("addons", addons);
  applying = 0;
}

static void apply_history(const cJSON *history, int replace) {
  if (!history && !replace) return;
  cJSON *local = replace ? NULL : store_node("lib");
  cJSON *merged = mt_history_merge(local, history);
  applying = 1;
  store_set_node("lib", merged);
  applying = 0;
  lib_invalidate();
}

typedef struct { MtCb cb; void *ud; int connect; char id[80]; } BootBox;

static void finish(BootBox *x, int ok, const char *err) {
  busy = 0;
  if (x->cb) x->cb(ok, err, x->ud);
  free(x);
}

static void on_boot(int st, const unsigned char *b, size_t n, void *ud) {
  (void)n;
  BootBox *x = ud;
  if (st == 403) {
    if (!x->connect) { mt_sign_out(); lost = 1; }
    finish(x, 0, mt_status_message(403));
    return;
  }
  if (st == 404) { finish(x, 0, mt_status_message(404)); return; }
  if (st != 200) { finish(x, 0, mt_status_message(st)); return; }
  cJSON *j = net_json(b);
  MtProfile p; const cJSON *settings, *plugins, *history;
  if (!mt_parse_bootstrap(j, &p, &settings, &plugins, &history) || p.disabled) {
    net_json_free(j);
    if (p.disabled && !x->connect) { mt_sign_out(); lost = 1; }
    finish(x, 0, p.disabled ? mt_status_message(403) : "Could not reach the sync server. Try again.");
    return;
  }
  applying = 1;
  store_set("mtProfileId", x->id);
  store_set("mtDisplayName", p.name);
  store_set("mtAllowPlugins", p.allow_plugin_edits ? "true" : "false");
  if (p.avatar_present) mt_avatar_apply_json(j);
  applying = 0;
  apply_settings(settings);
  apply_plugins(plugins);
  sb_meta_system_sync();
  apply_history(history, x->connect);
  { char csv[200]; if (mt_rating_sources_csv(j, csv, sizeof csv)) ratings_pref_apply(csv); }
  secrets_refresh();
  store_flush();
  net_json_free(j);
  settingsDirty = historyDirty = pluginsDirty = 0;
  bootOkAt = SDL_GetTicks();
  finish(x, 1, NULL);
}

static void boot_get(const char *id, int connect, MtCb cb, void *ud) {
  if (busy) { if (cb) cb(0, "Could not reach the sync server. Try again.", ud); return; }
  if (!mt_profile_id_ok(id)) { if (cb) cb(0, mt_status_message(404), ud); return; }
  char url[400];
  mt_api_url(mt_base_url(), id, "/bootstrap", url, sizeof url);
  BootBox *x = calloc(1, sizeof *x);
  x->cb = cb; x->ud = ud; x->connect = connect; snprintf(x->id, sizeof x->id, "%s", id);
  busy = 1;
  net_get(url, on_boot, x);
}

void mt_connect(const char *id, MtCb cb, void *ud) { boot_get(id, 1, cb, ud); }
static void on_history(int st, const unsigned char *b, size_t n, void *ud) {
  (void)b; (void)n; (void)ud;
  if (st == 403) { mt_sign_out(); lost = 1; }
  historyFlight = 0;
  if (st == 200 || st == 204) mt_watch_commit();
  else { mt_watch_rollback(); historyDirty = 1; historyAt = SDL_GetTicks(); }
  if (st != 200 && st != 204) fprintf(stderr, "[movietime] history sync answered %d\n", st);
}

static void push_history(void) {
  if (!mt_active()) return;
  if (historyFlight) { historyDirty = 1; return; }
  historyDirty = 0;
  historyFlight = 1;
  cJSON *body = mt_history_payload(store_node("lib"));
  mt_watch_stamp(body);
  mt_watch_take();
  char url[400];
  mt_api_url(mt_base_url(), mt_profile_id(), "/history/sync", url, sizeof url);
  char *s = cJSON_PrintUnformatted(body);
  cJSON_Delete(body);
  if (!s) { historyFlight = 0; mt_watch_rollback(); return; }
  net_send("POST", url, "Content-Type: application/json", s, strlen(s), 20000, on_history, NULL);
  free(s);
}

void mt_refresh(MtCb cb, void *ud) {
  if (!mt_active()) { if (cb) cb(0, mt_status_message(404), ud); return; }
  push_history(); /* Sync Now, launch and resume: local history and its telemetry go up first */
  /* a background refresh (launch, resume) reuses a bootstrap from the last 90 s; Sync Now passes a callback and always asks */
  if (!cb && bootOkAt && SDL_GetTicks() - bootOkAt < 90000) return;
  boot_get(mt_profile_id(), 0, cb, ud);
}

void mt_sign_out(void) {
  applying = 1;
  store_remove("mtProfileId");
  store_remove("mtDisplayName");
  store_remove("mtAllowPlugins");
  secrets_forget();
  mt_avatar_forget();
  store_remove("lib");
  store_remove("addons");
  applying = 0;
  sb_meta_system_sync();
  settingsDirty = historyDirty = pluginsDirty = 0;
  bootOkAt = 0;
  lib_invalidate();
  store_flush();
}

static void on_put(int st, const unsigned char *b, size_t n, void *ud) {
  (void)b; (void)n;
  int *flag = ud;
  if (st == 403) { mt_sign_out(); lost = 1; }
  if (flag) *flag = 0;
  if (st != 200 && st != 204) fprintf(stderr, "[movietime] sync answered %d\n", st);
}

static void send_json(const char *method, const char *path, cJSON *body) {
  char url[400];
  mt_api_url(mt_base_url(), mt_profile_id(), path, url, sizeof url);
  char *s = cJSON_PrintUnformatted(body);
  cJSON_Delete(body);
  if (!s) return;
  net_send(method, url, "Content-Type: application/json", s, strlen(s), 20000, on_put, NULL);
  free(s);
}

static void on_missing(int st, const unsigned char *b, size_t n, void *ud) {
  (void)b; (void)n; (void)ud;
  if (st != 200 && st != 204) fprintf(stderr, "[movietime] subtitle-missing answered %d\n", st);
}

void mt_log_subtitle_missing_found(const char *type, const char *id, const char *vid, const char *title,
                                   const char *source_addon, const char *source_name, const char *action,
                                   const char *const *found, int nfound, int total, int failed) {
  if (!mt_active() || !id || !action) return;
  char key[SB_ID]; subpref_title_key(id, key, sizeof key);
  const char *pref[SUBPREF_MAX];
  int np = subpref_count();
  if (np > SUBPREF_MAX) np = SUBPREF_MAX;
  for (int i = 0; i < np; i++) pref[i] = subpref_code(i);
  char addonBuf[12][64];
  const char *langs[24], *addons[12];
  int nl = nfound < 0 ? 0 : nfound > 24 ? 24 : nfound;
  for (int i = 0; i < nl; i++) langs[i] = found && found[i] ? found[i] : "";
  int na = subpref_lookup_addons(vid && vid[0] ? vid : id, addonBuf, 12);
  for (int i = 0; i < na; i++) addons[i] = addonBuf[i];
  const char *shown = title && title[0] ? title : "";
  if (!shown[0]) { const cJSON *m = sb_meta_cached(type && type[0] ? type : "movie", key); shown = js_str(m, "name", ""); }
  const char *model = plat_device_name();
#if defined(SB_PHONE) && defined(__ANDROID__)
  if (pplat_device_model) model = pplat_device_model();
#endif
  int season = 0, episode = 0;
  subpref_video_episode(vid && vid[0] ? vid : key, &season, &episode);
  cJSON *body = mt_submiss_payload(key, vid && vid[0] ? vid : key, type, shown, pref, np, langs, nl, total, addons, na,
                                   source_addon, source_name, mt_submiss_reason(total, failed), action,
                                   "android_phone", model, update_current(), season, episode);
  char url[400];
  mt_api_url(mt_base_url(), mt_profile_id(), "/subtitle-missing", url, sizeof url);
  char *s = cJSON_PrintUnformatted(body);
  cJSON_Delete(body);
  if (!s) return;
  net_send("POST", url, "Content-Type: application/json", s, strlen(s), 5000, on_missing, NULL);
  free(s);
}

void mt_log_subtitle_missing(const char *type, const char *id, const char *vid, const char *title,
                             const char *source_addon, const char *source_name, const char *action) {
  char langBuf[24][8];
  const char *langs[24];
  int nl = subpref_lookup_langs(vid && vid[0] ? vid : id, langBuf, 24);
  for (int i = 0; i < nl; i++) langs[i] = langBuf[i];
  mt_log_subtitle_missing_found(type, id, vid, title, source_addon, source_name, action, langs, nl,
                                subpref_lookup_total(vid && vid[0] ? vid : id),
                                subpref_lookup_failed(vid && vid[0] ? vid : id));
}

static void avatar_drop_file(void) {
  const char *path = mt_avatar_file();
  if (path[0]) remove(path);
}

static void mt_avatar_forget(void) {
  avatar_drop_file();
  store_remove("mtAvatarKind");
  store_remove("mtAvatarId");
  store_remove("mtAvatarGen");
}

static int avatar_write_jpeg(const unsigned char *jpg, size_t n) {
  if (!jpg || n < 4 || n > MT_AVATAR_MAX) return 0;
  int gen = atoi(store_get("mtAvatarGen", "0")) + 1;
  char old[1100]; snprintf(old, sizeof old, "%s", mt_avatar_file());
  char path[1100], gs[16];
  snprintf(gs, sizeof gs, "%d", gen);
  snprintf(path, sizeof path, "%s/mt-avatar-%d.jpg", store_data_dir(), gen);
  FILE *f = fopen(path, "wb");
  if (!f) return 0;
  int ok = fwrite(jpg, 1, n, f) == n;
  fclose(f);
  if (!ok) { remove(path); return 0; }
  store_set("mtAvatarGen", gs);
  store_set("mtAvatarKind", "image");
  store_remove("mtAvatarId");
  if (old[0] && strcmp(old, path)) remove(old);
  return 1;
}

static void mt_avatar_apply_json(const cJSON *body) {
  const cJSON *av = mt_profile_avatar(body);
  if (!av) return;
  if (cJSON_IsNull(av) || !cJSON_IsObject(av)) { mt_avatar_forget(); return; }
  const char *kind = js_str(av, "kind", js_str(av, "type", ""));
  const char *id = js_str(av, "id", js_str(av, "preset", ""));
  if (!strcmp(kind, "preset") && mt_avatar_preset_ok(id)) {
    avatar_drop_file();
    store_set("mtAvatarKind", "preset");
    store_set("mtAvatarId", id);
    store_remove("mtAvatarGen");
    return;
  }
  if (!strcmp(kind, "image")) {
    const char *url = mt_avatar_data_url_of(body);
    const char *b64 = url;
    if (!strncmp(url, "data:image/jpeg;base64,", 23)) b64 = url + 23;
    else if (!strncmp(url, "data:image/jpg;base64,", 22)) b64 = url + 22;
    else b64 = NULL;
    if (b64 && *b64) {
      size_t cap = strlen(b64);
      unsigned char *raw = malloc(cap ? cap : 1);
      size_t n = raw ? mt_b64_decode(b64, raw, cap) : 0;
      if (n >= 4 && raw[0] == 0xff && raw[1] == 0xd8 && avatar_write_jpeg(raw, n)) { free(raw); return; }
      free(raw);
    }
    if (!strcmp(mt_avatar_kind(), "image") && mt_avatar_file()[0]) return;
  }
  mt_avatar_forget();
}

static int patchBusy;
typedef struct { MtCb cb; void *ud; } PatchBox;

static void on_patch(int st, const unsigned char *b, size_t n, void *ud) {
  PatchBox *x = ud;
  patchBusy = 0;
  if (st == 200 && b) {
    cJSON *j = net_json(b);
    MtProfile p;
    if (j && mt_parse_bootstrap(j, &p, NULL, NULL, NULL)) {
      applying = 1;
      if (p.name[0]) store_set("mtDisplayName", p.name);
      if (p.avatar_present) mt_avatar_apply_json(j);
      { char csv[200]; if (mt_rating_sources_csv(j, csv, sizeof csv)) ratings_pref_apply(csv); }
      applying = 0;
      store_flush();
      net_json_free(j);
      if (x->cb) x->cb(1, NULL, x->ud);
      free(x);
      return;
    }
    net_json_free(j);
  }
  char msg[240];
  mt_patch_message(st, b, n, msg, sizeof msg);
  if (st == 403) { mt_sign_out(); lost = 1; }
  if (x->cb) x->cb(0, msg, x->ud);
  free(x);
}

static void patch_profile(cJSON *body, MtCb cb, void *ud) {
  if (!mt_active() || !body) { cJSON_Delete(body); if (cb) cb(0, "Could not reach the sync server. Try again.", ud); return; }
  if (patchBusy) { cJSON_Delete(body); if (cb) cb(0, "Could not reach the sync server. Try again.", ud); return; }
  char url[400];
  mt_api_url(mt_base_url(), mt_profile_id(), "", url, sizeof url);
  char *s = cJSON_PrintUnformatted(body);
  cJSON_Delete(body);
  if (!s) { if (cb) cb(0, "Could not reach the sync server. Try again.", ud); return; }
  PatchBox *x = calloc(1, sizeof *x);
  if (!x) { free(s); if (cb) cb(0, "Could not reach the sync server. Try again.", ud); return; }
  x->cb = cb; x->ud = ud;
  patchBusy = 1;
  net_send("PATCH", url, "Content-Type: application/json", s, strlen(s), 20000, on_patch, x);
  free(s);
}

void mt_set_rating_sources(const char *csv, MtCb cb, void *ud) {
  patch_profile(mt_patch_rating_sources_body(csv), cb, ud);
}
void mt_set_display_name(const char *name, MtCb cb, void *ud) {
  char clean[80];
  if (!mt_display_name_ok(name, clean, sizeof clean)) { if (cb) cb(0, "Name must be 1 to 32 characters", ud); return; }
  patch_profile(mt_patch_name_body(clean), cb, ud);
}
void mt_set_avatar_preset(const char *id, MtCb cb, void *ud) {
  if (!mt_avatar_preset_ok(id)) { if (cb) cb(0, "That profile change was rejected", ud); return; }
  patch_profile(mt_patch_avatar_preset_body(id), cb, ud);
}
void mt_set_avatar_jpeg(const unsigned char *jpeg, size_t n, MtCb cb, void *ud) {
  size_t cap = 32 + ((n + 2) / 3) * 4 + 8;
  char *url = malloc(cap);
  if (!url || !mt_avatar_data_url(jpeg, n, url, cap)) { free(url); if (cb) cb(0, "Image is larger than 150 KB", ud); return; }
  cJSON *body = mt_patch_avatar_image_body(url);
  free(url);
  patch_profile(body, cb, ud);
}
void mt_clear_avatar(MtCb cb, void *ud) { patch_profile(mt_patch_avatar_clear_body(), cb, ud); }

void mt_tick(void) {
  if (!mt_active() || busy) return;
  Uint32 now = SDL_GetTicks();
  if (settingsDirty && now - settingsAt > 500) {
    settingsDirty = 0;
    cJSON *prefs = prefs_snapshot();
    send_json("PUT", "/settings", mt_settings_from_prefs(prefs));
    cJSON_Delete(prefs);
  }
  if (historyDirty && now - historyAt > 800) push_history();
  if (pluginsDirty && now - pluginsAt > 500 && mt_plugins_editable()) {
    pluginsDirty = 0;
    cJSON *wrap = cJSON_CreateObject();
    cJSON *ads = sb_addons() ? cJSON_Duplicate(sb_addons(), 1) : cJSON_CreateArray();
    for (int i = cJSON_GetArraySize(ads) - 1; i >= 0; i--) { const cJSON *ad = cJSON_GetArrayItem(ads, i); if (!strcmp(js_str(js_obj(ad, "manifest"), "id", ""), "app.movietime.meta")) cJSON_DeleteItemFromArray(ads, i); }
    cJSON_AddItemToObject(wrap, "plugins", mt_addons_to_plugins(ads));
    cJSON_Delete(ads);
    send_json("PUT", "/plugins", wrap);
  }
}
