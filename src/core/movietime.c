#include "core/movietime.h"
#include "core/movietime_json.h"
#include "core/store.h"
#include "core/stremio.h"
#include "core/net.h"
#include "core/json.h"
#include "core/i18n.h"
#include "platform/plat.h"
#include "core/update.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL.h>

#if defined(SB_PHONE) && defined(__ANDROID__)
extern const char *pplat_device_model(void) __attribute__((weak));
#endif

static void send_json(const char *method, const char *path, cJSON *body);

static int applying, settingsDirty, historyDirty, pluginsDirty, lost, busy;
static Uint32 settingsAt, historyAt, pluginsAt;
static char baseBuf[260];

static const char *const PREF_KEYS[] = {
  "uiLang", "subsPrefLangs", "subsOnlyPref", "subsContSync", "subsLang", "subsMode",
  "subtitleSize", "subsFont", "subsFontAr", "subsColor", "subsOutlineColor", "subsBgStyle",
  "subsBright", "subsPosPct", "subsPosition", "subsAssStyle",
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
}
int mt_active(void) { const char *id = store_get("mtProfileId", ""); return id && id[0]; }
const char *mt_profile_id(void) { return store_get("mtProfileId", ""); }
const char *mt_display_name(void) { return store_get("mtDisplayName", ""); }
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
  applying = 0;
  apply_settings(settings);
  apply_plugins(plugins);
  apply_history(history, x->connect);
  store_flush();
  net_json_free(j);
  settingsDirty = historyDirty = pluginsDirty = 0;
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
static void push_history(void) {
  if (!mt_active()) return;
  historyDirty = 0;
  send_json("POST", "/history/sync", mt_history_payload(store_node("lib")));
}

void mt_refresh(MtCb cb, void *ud) {
  if (!mt_active()) { if (cb) cb(0, mt_status_message(404), ud); return; }
  push_history(); /* Sync Now, launch and resume: local history and its telemetry go up first */
  boot_get(mt_profile_id(), 0, cb, ud);
}

void mt_sign_out(void) {
  applying = 1;
  store_remove("mtProfileId");
  store_remove("mtDisplayName");
  store_remove("mtAllowPlugins");
  store_remove("lib");
  store_remove("addons");
  applying = 0;
  settingsDirty = historyDirty = pluginsDirty = 0;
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
    cJSON_AddItemToObject(wrap, "plugins", mt_addons_to_plugins(sb_addons()));
    send_json("PUT", "/plugins", wrap);
  }
}
