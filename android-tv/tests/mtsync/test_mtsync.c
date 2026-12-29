#include "core/mtsync.h"
#include "core/json.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
static void ok(int c, const char *m) { if (!c) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); }

/* store / platform stubs so mtsync.c links */
static char ids[64], url[128] = "https://movietime-sync.vercel.app", allow[8] = "true", name[64] = "Alex";
static char kvk[48][40], kvv[48][80]; static int nkv;
static const char *kv_get(const char *k) { for (int i = 0; i < nkv; i++) if (kvk[i][0] && !strcmp(kvk[i], k)) return kvv[i]; return NULL; }
static void kv_set(const char *k, const char *v) {
  for (int i = 0; i < nkv; i++) if (!strcmp(kvk[i], k)) { snprintf(kvv[i], sizeof kvv[i], "%s", v ? v : ""); return; }
  if (nkv < 48) { snprintf(kvk[nkv], sizeof kvk[nkv], "%s", k); snprintf(kvv[nkv], sizeof kvv[nkv], "%s", v ? v : ""); nkv++; }
}
const char *store_get(const char *k, const char *d) {
  const char *s = kv_get(k); if (s) return s;
  if (!strcmp(k, "mtProfileId")) return ids;
  if (!strcmp(k, "mtSyncUrl")) return url;
  if (!strcmp(k, "mtAllowPluginEdits")) return allow;
  if (!strcmp(k, "mtDisplayName")) return name;
  if (!strcmp(k, "uiLang")) return "ro";
  if (!strcmp(k, "bingeWatch")) return "true";
  if (!strcmp(k, "defaultAudioTrack")) return "eng";
  return d;
}
void store_set(const char *k, const char *v) {
  if (!strcmp(k, "mtProfileId")) snprintf(ids, sizeof ids, "%s", v);
  if (!strcmp(k, "mtSyncUrl")) snprintf(url, sizeof url, "%s", v);
  kv_set(k, v);
}
void store_set_node(const char *k, cJSON *n) { (void)k; cJSON_Delete(n); }
cJSON *store_node(const char *k) { (void)k; return NULL; }
void store_flush(void) {}
void store_remove(const char *k) {
  if (!strcmp(k, "mtProfileId")) ids[0] = 0;
  for (int i = 0; i < nkv; i++) if (!strcmp(kvk[i], k)) { kvv[i][0] = 0; kvk[i][0] = 0; }
}
const char *plat_asset_dir(void) { return "."; }
const char *plat_data_dir(void) { return "/tmp"; }
const char *plat_device_name(void) { return "Android TV test"; }
const char *plat_device_model(void) { return "SHIELD"; }
int i18n_init(const char *a, const char *l) { (void)a; (void)l; return 1; }
void profiles_account_enter(const char *a) { (void)a; }
void profiles_set_ask_at_start(int on) { (void)on; }
void lib_invalidate(void) {}
void sb_addons_replaced(void) {}
void sb_forget_local(void) { ids[0] = 0; }
void sb_meta_system_sync(void) {}
void ratings_pref_apply(const char *csv) { (void)csv; }
const char *prefsubs_at(int i) { return i == 0 ? "ron" : i == 1 ? "eng" : ""; }
int prefsubs_only(void) { return 1; }
int contsync_enabled(void) { return 1; }
void contsync_set(int on) { (void)on; }
const char *update_current(void) { return "1.2.1"; }
unsigned net_get(const char *u, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) { (void)u; (void)cb; (void)ud; return 1; }
static int lastTimeout; static char lastUrl[512], lastBody[4096], lastMethod[8];
static void (*sendCb)(int, const unsigned char *, size_t, void *); static void *sendUd;
unsigned net_send(const char *m, const char *u, const char *h, const void *b, size_t n, int t, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) {
  (void)h;
  sendCb = cb; sendUd = ud;
  lastTimeout = t; snprintf(lastMethod, sizeof lastMethod, "%s", m ? m : "");
  snprintf(lastUrl, sizeof lastUrl, "%s", u ? u : "");
  size_t k = n < sizeof lastBody - 1 ? n : sizeof lastBody - 1; memcpy(lastBody, b ? b : "", k); lastBody[k] = 0;
  return 1;
}
static int patchOk; static char patchErr[160];
static void on_patch_test(int ok, const char *err, void *ud) { (void)ud; patchOk = ok; snprintf(patchErr, sizeof patchErr, "%s", err ? err : ""); }
unsigned net_post_json(const char *u, const char *j, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) {
  lastTimeout = 0; snprintf(lastMethod, sizeof lastMethod, "POST");
  snprintf(lastUrl, sizeof lastUrl, "%s", u ? u : "");
  snprintf(lastBody, sizeof lastBody, "%s", j ? j : "");
  if (cb) cb(200, (const unsigned char *)"{}", 2, ud);
  return 1;
}
cJSON *net_json(const unsigned char *b) { return cJSON_Parse((const char *)b); }
void net_json_free(cJSON *j) { cJSON_Delete(j); }
unsigned char *cache_read(const char *k, long age, size_t *n) { (void)k; (void)age; if (n) *n = 0; return NULL; }
void cache_write(const char *k, const unsigned char *d, size_t n) { (void)k; (void)d; (void)n; }

int main(void) {
  char id[64], host[128], poster[256];
  ok(mtsync_norm_id("test01", id, sizeof id) && !strcmp(id, "TEST01"), "profile id is case-insensitive");
  ok(mtsync_norm_id("  TEST01\r\n", id, sizeof id) && !strcmp(id, "TEST01"), "profile id trims spaces and IME CR/LF");
  ok(mtsync_norm_id("\tTEST01\n", id, sizeof id) && !strcmp(id, "TEST01"), "profile id trims tabs and trailing newline");
  ok(!mtsync_norm_id(" \r\n\t", id, sizeof id), "profile id empty after trim is rejected");
  ok(!mtsync_norm_id("bad id!", id, sizeof id), "profile id rejects punctuation");
  { char nm[64];
    ok(mtsync_norm_name("  Ana  ", nm, sizeof nm) && !strcmp(nm, "Ana"), "display name trims");
    ok(!mtsync_norm_name("   ", nm, sizeof nm), "display name empty after trim is rejected");
    ok(!mtsync_norm_name("abcdefghijklmnopqrstuvwxyz1234567", nm, sizeof nm), "display name longer than 32 is rejected");
    ok(mtsync_norm_name("abcdefghijklmnopqrstuvwxyz123456", nm, sizeof nm), "display name of 32 is kept");
  }
  char idsWas[64]; snprintf(idsWas, sizeof idsWas, "%s", ids);
  snprintf(ids, sizeof ids, "TEST01");
  { cJSON *p = cJSON_Parse("{\"display_name\":\"Ana\",\"avatar\":{\"kind\":\"preset\",\"id\":\"fox\"}}");
    mtsync_apply_public_profile(p); cJSON_Delete(p);
    ok(!strcmp(mtsync_display_name(), "Ana"), "bootstrap name is kept");
    ok(!strcmp(mtsync_avatar_kind(), "preset") && !strcmp(mtsync_avatar_id(), "fox"), "preset avatar is kept");
  }
  { cJSON *p = cJSON_Parse("{\"avatar\":{\"kind\":\"image\",\"data_url\":\"data:image/png;base64,aGVsbG8=\"}}");
    mtsync_apply_public_profile(p); cJSON_Delete(p);
    ok(!strcmp(mtsync_avatar_kind(), "image") && mtsync_avatar_path()[0], "phone image avatar is stored");
    FILE *f = fopen(mtsync_avatar_path(), "rb"); char got[8] = ""; if (f) { size_t n = fread(got, 1, 5, f); got[n] = 0; fclose(f); }
    ok(!strcmp(got, "hello"), "image avatar bytes are decoded");
  }
  { cJSON *p = cJSON_Parse("{\"avatar\":null}");
    mtsync_apply_public_profile(p); cJSON_Delete(p);
    ok(!mtsync_avatar_kind()[0], "null avatar clears the picture");
  }
  patchOk = -1; lastMethod[0] = 0;
  mtsync_set_display_name("  Mara ", on_patch_test, NULL);
  ok(!strcmp(lastMethod, "PATCH") && strstr(lastUrl, "/api/v1/profiles/TEST01") && strstr(lastBody, "\"display_name\":\"Mara\""), "display name is patched");
  if (sendCb) sendCb(400, (const unsigned char *)"{\"error\":\"name taken\"}", 22, sendUd);
  ok(patchOk == 0 && !strcmp(patchErr, "name taken"), "server error is shown");
  ok(!strcmp(mtsync_display_name(), "Ana"), "failed save keeps the old name");
  mtsync_set_avatar_preset("owl", on_patch_test, NULL);
  ok(strstr(lastBody, "\"kind\":\"preset\"") && strstr(lastBody, "\"id\":\"owl\""), "preset avatar is patched");
  if (sendCb) sendCb(200, (const unsigned char *)"{\"display_name\":\"Mara\",\"avatar\":{\"kind\":\"preset\",\"id\":\"owl\"}}", 62, sendUd);
  ok(patchOk == 1 && !strcmp(mtsync_display_name(), "Mara") && !strcmp(mtsync_avatar_id(), "owl"), "successful patch applies the public profile");
  mtsync_clear_avatar(on_patch_test, NULL);
  ok(!strcmp(lastBody, "{\"avatar\":null}"), "remove avatar patches null");
  if (sendCb) sendCb(200, (const unsigned char *)"{\"display_name\":\"Mara\",\"avatar\":null}", 38, sendUd);
  ok(!mtsync_avatar_kind()[0], "removed avatar is cleared");
  store_remove("mtProfileId"); store_remove("mtDisplayName"); store_remove("mtAvatarKind");
  snprintf(ids, sizeof ids, "%s", idsWas);
  ok(!strcmp(mtsync_status_msg(404), "Invalid User Profile ID"), "404 message");
  ok(!strcmp(mtsync_status_msg(403), "This profile is disabled"), "403 message");
  ok(!strcmp(mtsync_boot_err(404, 0), "Invalid User Profile ID"), "only HTTP 404 is an invalid profile");
  ok(!strcmp(mtsync_boot_err(200, 0), "Invalid server response"), "HTTP 200 parse failure is not an invalid profile");
  ok(!strcmp(mtsync_boot_err(0, 0), "Connection error (HTTP 0)"), "network failure reports HTTP 0");
  ok(!strcmp(mtsync_boot_err(500, 0), "Connection error (HTTP 500)"), "other HTTP errors keep the status code");
  ok(!strcmp(mtsync_boot_err(403, 0), "This profile is disabled"), "403 stays a disabled profile");

  mtsync_source_host("https://user:tok@cdn.example.com:443/path/file.mkv?token=SECRET&x=1", host, sizeof host);
  ok(!strcmp(host, "cdn.example.com"), "source_host is hostname only");
  mtsync_source_host("https://real-debrid.com/d/ABCDEF/movie.mkv?token=abc", host, sizeof host);
  ok(!strcmp(host, "real-debrid.com") && !strstr(host, "ABCDEF") && !strstr(host, "token"), "debrid path and token stripped");
  mtsync_strip_query("https://images.metahub.space/poster/small/tt1/img?x=1", poster, sizeof poster);
  ok(!strchr(poster, '?'), "poster query stripped");

  const char *boot =
    "{\"profile\":{\"user_profile_id\":\"TEST01\",\"display_name\":\"Alex\",\"allow_user_plugin_edits\":false},"
    "\"settings\":{\"interface_language\":\"ro\",\"preferred_subtitle_languages\":[\"ron\",\"eng\"],\"only_preferred_subtitles\":true,\"continuous_subtitle_autosync\":true},"
    "\"plugins\":["
    "{\"sort_order\":1,\"transportUrl\":\"https://aio.example/manifest.json\",\"manifest\":{\"id\":\"aio\",\"name\":\"AIOStreams\",\"resources\":[{\"name\":\"stream\",\"types\":[\"movie\"]}],\"types\":[\"movie\"]}},"
    "{\"sort_order\":0,\"manifest_url\":\"https://v3-cinemeta.strem.io/manifest.json\",\"manifest\":{\"id\":\"cinemeta\",\"name\":\"Cinemeta\",\"resources\":[\"catalog\",\"meta\"],\"types\":[\"movie\"]}}"
    "],\"history\":[{\"item_id\":\"tt1\",\"item_type\":\"movie\",\"name\":\"Film\",\"poster\":\"https://img/p.jpg?tok=1\",\"time_offset\":1000,\"duration\":2000,\"watched\":false,\"in_library\":true,\"updated_at\":\"2026-01-02T00:00:00Z\",\"video_id\":\"tt1\"}]}";
  cJSON *j = cJSON_Parse(boot), *plugins = NULL, *history = NULL;
  ok(mtsync_parse_bootstrap(j, &plugins, &history), "bootstrap parses");
  cJSON *addons = mtsync_plugins_to_addons(plugins);
  ok(cJSON_GetArraySize(addons) == 2, "two plugins kept");
  ok(!strcmp(js_str(cJSON_GetArrayItem(addons, 0), "transportUrl", ""), "https://v3-cinemeta.strem.io/manifest.json"), "plugins sorted by sort_order");
  const cJSON *man = js_obj(cJSON_GetArrayItem(addons, 1), "manifest");
  const cJSON *res = js_arr(man, "resources");
  ok(res && cJSON_IsObject(cJSON_GetArrayItem(res, 0)), "AIOStreams object resources kept");
  cJSON *lib = mtsync_history_to_lib_item(cJSON_GetArrayItem(history, 0));
  ok(lib && !strcmp(js_str(lib, "_id", ""), "tt1") && !strchr(js_str(lib, "poster", ""), '?'), "history maps to library item");
  ok(mtsync_lww_remote_wins("2026-02-01T00:00:00Z", "2026-01-01T00:00:00Z"), "LWW remote newer wins");
  ok(!mtsync_lww_remote_wins("2026-01-01T00:00:00Z", "2026-02-01T00:00:00Z"), "LWW local newer kept");

  MtHist h; memset(&h, 0, sizeof h);
  snprintf(h.item_id, sizeof h.item_id, "tt1"); snprintf(h.item_type, sizeof h.item_type, "movie");
  snprintf(h.name, sizeof h.name, "Film"); snprintf(h.poster, sizeof h.poster, "https://img/p.jpg?x=1");
  snprintf(h.video_id, sizeof h.video_id, "tt1"); h.time_offset = 12; h.duration = 100;
  snprintf(h.subtitle_source, sizeof h.subtitle_source, "external"); h.subtitle_delay = 1.4;
  snprintf(h.subtitle_sync_mode, sizeof h.subtitle_sync_mode, "Ref sub");
  snprintf(h.source_host, sizeof h.source_host, "https://u:p@cdn.host/file.mkv?token=zz");
  snprintf(h.device_platform, sizeof h.device_platform, "android-tv");
  snprintf(h.device_name, sizeof h.device_name, "SHIELD"); snprintf(h.app_version, sizeof h.app_version, "1.2.1");
  cJSON *hj = mtsync_history_item_json(&h);
  ok(!strcmp(js_str(hj, "source_host", ""), "cdn.host"), "telemetry source_host sanitised");
  ok(!strchr(js_str(hj, "poster", ""), '?'), "telemetry poster query stripped");
  ok(!strcmp(js_str(hj, "device_platform", ""), "android-tv"), "device_platform android-tv");
  ok(cJSON_GetObjectItemCaseSensitive(hj, "time_watched_delta_ms") != NULL, "history JSON has time_watched_delta_ms");
  ok(!strcmp(js_str(hj, "subtitle_sync_mode", ""), "Ref sub"), "subtitle_sync_mode Ref sub");
  cJSON *put = mtsync_settings_put_body();
  ok(js_arr(put, "preferred_subtitle_languages") != NULL, "settings PUT body has preferred languages");

  /* Mark as Watched: offset 0 and duration 0 still go out as completed */
  {
    MtHist w; memset(&w, 0, sizeof w);
    snprintf(w.item_id, sizeof w.item_id, "tt9"); snprintf(w.item_type, sizeof w.item_type, "movie");
    snprintf(w.name, sizeof w.name, "Marked"); w.time_offset = 0; w.duration = 0;
    w.times_watched = 1; w.watched = 1;
    ok(!strcmp(mtsync_watch_status(&w), "completed"), "Mark as Watched is completed");
    ok(mtsync_watch_completed(&w) && mtsync_times_watched(&w) >= 1, "Mark as Watched sets completed and times_watched");
    cJSON *wj = mtsync_history_item_json(&w);
    ok(!strcmp(js_str(wj, "watch_status", ""), "completed"), "history JSON watch_status completed");
    ok(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(wj, "completed")), "history JSON completed true");
    ok((int)js_num(wj, "times_watched", 0) >= 1, "history JSON times_watched >= 1");
    cJSON_Delete(wj);

    MtHist p; memset(&p, 0, sizeof p);
    snprintf(p.item_id, sizeof p.item_id, "tt8"); p.time_offset = 120000; p.duration = 600000;
    ok(!strcmp(mtsync_watch_status(&p), "in_progress"), "partial playback is in_progress");
    cJSON *pj = mtsync_history_item_json(&p);
    ok(!strcmp(js_str(pj, "watch_status", ""), "in_progress"), "history JSON watch_status in_progress");
    ok(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(pj, "completed")), "partial playback completed false");
    cJSON_Delete(pj);

    MtHist n; memset(&n, 0, sizeof n);
    ok(!strcmp(mtsync_watch_status(&n), "not_started"), "untouched item is not_started");
    cJSON *nj = mtsync_history_item_json(&n);
    ok(!strcmp(js_str(nj, "watch_status", ""), "not_started"), "history JSON watch_status not_started");
    ok(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(nj, "completed")), "not_started completed false");
    cJSON_Delete(nj);

    MtHist f; memset(&f, 0, sizeof f); f.flagged_watched = 1; f.time_offset = 0; f.duration = 0;
    ok(!strcmp(mtsync_watch_status(&f), "completed") && mtsync_times_watched(&f) >= 1, "flagged_watched with offset 0 is completed");

    MtHist e; memset(&e, 0, sizeof e); e.time_offset = 900; e.duration = 1000;
    ok(!strcmp(mtsync_watch_status(&e), "completed"), "playback at 90% is completed");

    snprintf(ids, sizeof ids, "TEST01");
    lastUrl[0] = lastBody[0] = 0;
    mtsync_watch_reset(); mtsync_watch_add(1500); mtsync_watch_add(250);
    mtsync_note_play(&w); mtsync_history_soon(1);
    ok(strstr(lastUrl, "/api/v1/profiles/TEST01/history/sync") != NULL, "Mark as Watched posts history/sync at once");
    ok(strstr(lastBody, "\"watch_status\":\"completed\"") != NULL, "immediate history/sync body has watch_status completed");
    ok(strstr(lastBody, "\"completed\":true") != NULL, "immediate history/sync body has completed true");
    ok(strstr(lastBody, "\"times_watched\":1") != NULL, "immediate history/sync body has times_watched");
    ok(strstr(lastBody, "\"time_watched_delta_ms\":1750") != NULL, "history/sync body has active time_watched_delta_ms");
    ok(mtsync_watch_ms() == 0, "successful history sync resets the watch-time accumulator");
    lastBody[0] = 0; mtsync_history_soon(1);
    ok(strstr(lastBody, "\"time_watched_delta_ms\":0") != NULL, "next history/sync starts from a zero delta");

    cJSON *rh = cJSON_Parse("{\"item_id\":\"tt9\",\"item_type\":\"movie\",\"name\":\"Marked\",\"time_offset\":0,\"duration\":0,\"watch_status\":\"completed\",\"completed\":true,\"times_watched\":1}");
    cJSON *rl = mtsync_history_to_lib_item(rh);
    const cJSON *rs = js_obj(rl, "state");
    ok(rl && (int)js_num(rs, "timesWatched", 0) >= 1 && (int)js_num(rs, "flaggedWatched", 0) == 1, "bootstrap history completed maps to watched library state");
    cJSON_Delete(rh); cJSON_Delete(rl);
  }

  /* full subtitle appearance: PUT body and apply from bootstrap settings */
  {
    store_set("subtitleSize", "4"); store_set("subsPosPct", "12");
    store_set("subsColor", "#ffe600"); store_set("subsBold", "true");
    store_set("subsOutlineColor", "#112233"); store_set("subsBgStyle", ".6");
    store_set("subsBgColor", "#000000");
    cJSON *sp = mtsync_settings_put_body();
    ok((int)js_num(sp, "subtitles_size", 0) == 140, "PUT subtitles_size is the percent");
    ok((int)js_num(sp, "subtitles_offset", 0) == 12, "PUT subtitles_offset");
    ok(!strcmp(js_str(sp, "subtitles_text_color", ""), "#ffe600"), "PUT subtitles_text_color");
    ok(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(sp, "subtitles_bold")), "PUT subtitles_bold");
    ok(!strcmp(js_str(sp, "subtitles_outline_color", ""), "#112233"), "PUT subtitles_outline_color");
    ok(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(sp, "subtitles_background_enabled")), "PUT background enabled for semi-transparent");
    ok(!strcmp(js_str(sp, "subtitles_background_style", ""), "semi-transparent"), "PUT background style semi-transparent");
    ok(!strcmp(js_str(sp, "subtitles_background_color", ""), "#000000"), "PUT subtitles_background_color");
    ok((int)js_num(sp, "subtitles_background_opacity", -1) == 60, "PUT background opacity 60");
    cJSON_Delete(sp);

    store_set("subsBgStyle", "0");
    sp = mtsync_settings_put_body();
    ok(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(sp, "subtitles_background_enabled")), "PUT background disabled when none");
    ok(!strcmp(js_str(sp, "subtitles_background_style", ""), "none"), "PUT background style none");
    ok((int)js_num(sp, "subtitles_background_opacity", -1) == 0, "PUT background opacity 0");
    cJSON_Delete(sp);

    store_set("subsBgStyle", "1");
    sp = mtsync_settings_put_body();
    ok(!strcmp(js_str(sp, "subtitles_background_style", ""), "solid"), "PUT background style solid");
    ok((int)js_num(sp, "subtitles_background_opacity", -1) == 100, "PUT background opacity 100");
    cJSON_Delete(sp);

    cJSON *bootset = cJSON_Parse(
      "{\"subtitles_size\":125,\"subtitles_offset\":18,\"subtitles_text_color\":\"#00e5ff\","
      "\"subtitles_bold\":true,\"subtitles_outline_color\":\"#abcdef\","
      "\"subtitles_background_enabled\":true,\"subtitles_background_style\":\"semi-transparent\","
      "\"subtitles_background_color\":\"#101010\",\"subtitles_background_opacity\":60}");
    mtsync_apply_settings(bootset);
    ok(!strcmp(store_get("subtitleSize", ""), "3"), "bootstrap subtitles_size 125 maps to 120%");
    ok(!strcmp(store_get("subsPosPct", ""), "18"), "bootstrap subtitles_offset applied");
    ok(!strcmp(store_get("subsColor", ""), "#00e5ff"), "bootstrap text colour applied");
    ok(!strcmp(store_get("subsBold", ""), "true"), "bootstrap bold applied");
    ok(!strcmp(store_get("subsOutlineColor", ""), "#abcdef"), "bootstrap outline colour applied");
    ok(!strcmp(store_get("subsBgStyle", ""), ".6"), "bootstrap semi-transparent background applied");
    ok(!strcmp(store_get("subsBgColor", ""), "#101010"), "bootstrap background colour applied");
    cJSON_Delete(bootset);

    cJSON *off = cJSON_Parse("{\"subtitles_background_enabled\":false,\"subtitles_background_style\":\"none\",\"subtitles_background_opacity\":0}");
    mtsync_apply_settings(off);
    ok(!strcmp(store_get("subsBgStyle", ""), "0"), "bootstrap background none turns the box off");
    cJSON_Delete(off);

    snprintf(ids, sizeof ids, "TEST01");
    lastUrl[0] = lastBody[0] = lastMethod[0] = 0;
    mtsync_push_settings();
    ok(!strcmp(lastMethod, "PUT"), "settings change is a PUT");
    ok(strstr(lastUrl, "/api/v1/profiles/TEST01/settings") != NULL, "settings PUT hits the profile endpoint");
    ok(strstr(lastBody, "\"subtitles_size\"") && strstr(lastBody, "\"subtitles_offset\"") &&
       strstr(lastBody, "\"subtitles_text_color\"") && strstr(lastBody, "\"subtitles_bold\"") &&
       strstr(lastBody, "\"subtitles_outline_color\"") && strstr(lastBody, "\"subtitles_background_enabled\"") &&
       strstr(lastBody, "\"subtitles_background_style\"") && strstr(lastBody, "\"subtitles_background_color\"") &&
       strstr(lastBody, "\"subtitles_background_opacity\""), "settings PUT body has every subtitle appearance field");
  }

  /* a bootstrap larger than 64 KB must still parse: five plugins, settings, profile */
  {
    size_t cap = 80 * 1024; char *big = malloc(cap); size_t n = 0;
    n += (size_t)snprintf(big + n, cap - n,
      "{\"profile\":{\"user_profile_id\":\"TEST01\",\"display_name\":\"Alex\",\"allow_user_plugin_edits\":false},"
      "\"settings\":{\"interface_language\":\"ro\",\"preferred_subtitle_languages\":[\"ron\",\"eng\"]},"
      "\"plugins\":[");
    for (int i = 0; i < 5; i++) {
      n += (size_t)snprintf(big + n, cap - n,
        "%s{\"sort_order\":%d,\"name\":\"Plugin%d\",\"transportUrl\":\"https://cdn.example/p%d/manifest.json\","
        "\"manifest\":{\"id\":\"p%d\",\"name\":\"Plugin%d\",\"description\":\"",
        i ? "," : "", i, i, i, i, i);
      while (n + 64 < cap && n < 72000) big[n++] = 'x';
      n += (size_t)snprintf(big + n, cap - n, "\"}}");
    }
    n += (size_t)snprintf(big + n, cap - n, "],\"history\":[]}");
    big[n] = 0;
    ok(n > 65536, "large bootstrap fixture exceeds 64 KB");
    cJSON *bj = cJSON_Parse(big), *bp = NULL, *bh = NULL;
    ok(mtsync_parse_bootstrap(bj, &bp, &bh), "large bootstrap parses");
    ok(bp && cJSON_GetArraySize(bp) == 5, "large bootstrap keeps all 5 plugins");
    const cJSON *prof = js_obj(bj, "profile");
    ok(prof && !strcmp(js_str(prof, "user_profile_id", ""), "TEST01"), "large bootstrap keeps profile");
    ok(js_obj(bj, "settings") != NULL, "large bootstrap keeps settings");
    cJSON *ba = mtsync_plugins_to_addons(bp);
    ok(cJSON_GetArraySize(ba) == 5, "large bootstrap maps 5 addons");
    cJSON_Delete(bj); cJSON_Delete(bp); cJSON_Delete(bh); cJSON_Delete(ba); free(big);
  }

  {
    char safe[80];
    mtsync_safe_source_name("1080p BluRay", "AIOStreams", safe, sizeof safe);
    ok(!strcmp(safe, "1080p BluRay"), "subtitle-missing keeps a plain source name");
    mtsync_safe_source_name("https://cdn.example/file.mkv?token=SECRET", "AIOStreams", safe, sizeof safe);
    ok(!strcmp(safe, "AIOStreams") && !strstr(safe, "SECRET"), "subtitle-missing source_name drops debrid URLs and tokens");

    MtSubMiss e; memset(&e, 0, sizeof e);
    snprintf(e.item_id, sizeof e.item_id, "tt1234567");
    snprintf(e.video_id, sizeof e.video_id, "tt1234567:1:2");
    snprintf(e.item_type, sizeof e.item_type, "series");
    snprintf(e.title, sizeof e.title, "Show");
    e.season = 1; e.episode = 2;
    snprintf(e.preferred[0], sizeof e.preferred[0], "ron"); snprintf(e.preferred[1], sizeof e.preferred[1], "rum"); e.npref = 2;
    snprintf(e.available[0], sizeof e.available[0], "eng"); snprintf(e.available[1], sizeof e.available[1], "spa"); e.navail = 2;
    e.total_subtitles = 4;
    snprintf(e.addons[0], sizeof e.addons[0], "OpenSubtitles v3"); e.naddons = 1;
    snprintf(e.source_addon, sizeof e.source_addon, "AIOStreams");
    snprintf(e.source_name, sizeof e.source_name, "https://real-debrid.com/d/XX/a.mkv?token=zz");
    snprintf(e.reason, sizeof e.reason, "only_non_preferred_languages");
    snprintf(e.action, sizeof e.action, "continued_without_subtitle");
    snprintf(e.device_platform, sizeof e.device_platform, "android_tv");
    snprintf(e.device_name, sizeof e.device_name, "SHIELD");
    snprintf(e.app_version, sizeof e.app_version, "1.2.1");
    cJSON *sj = mtsync_subtitle_missing_json(&e);
    ok(!strcmp(js_str(sj, "item_id", ""), "tt1234567"), "subtitle-missing item_id");
    ok(!strcmp(js_str(sj, "video_id", ""), "tt1234567:1:2"), "subtitle-missing video_id");
    ok((int)js_num(sj, "season", 0) == 1 && (int)js_num(sj, "episode", 0) == 2, "subtitle-missing season and episode");
    ok(!strcmp(js_str(sj, "device_platform", ""), "android_tv"), "subtitle-missing device_platform android_tv");
    ok(cJSON_GetArraySize(js_arr(sj, "found_languages")) == 2, "subtitle-missing found_languages");
    ok(!strcmp(js_str(sj, "reason", ""), "only_non_preferred_languages"), "subtitle-missing reason");
    ok(!strcmp(js_str(sj, "action", ""), "continued_without_subtitle"), "subtitle-missing action");
    ok(cJSON_GetArraySize(js_arr(sj, "preferred_languages")) == 2, "subtitle-missing preferred_languages");
    ok(cJSON_GetArraySize(js_arr(sj, "available_languages")) == 2, "subtitle-missing available_languages");
    ok((int)js_num(sj, "total_subtitles_returned", 0) == 4, "subtitle-missing total_subtitles_returned");
    ok(!strcmp(js_str(sj, "source_name", ""), "AIOStreams"), "subtitle-missing JSON sanitises source_name");
    { char *printed = cJSON_PrintUnformatted(sj); ok(printed && !strstr(printed, "token="), "subtitle-missing JSON has no token"); free(printed); }
    cJSON_Delete(sj);

    snprintf(ids, sizeof ids, "TEST01");
    lastTimeout = 0; lastUrl[0] = lastBody[0] = 0;
    mtsync_subtitle_missing(&e);
    ok(!strcmp(lastMethod, "POST"), "subtitle-missing is a POST");
    ok(strstr(lastUrl, "https://movietime-sync.vercel.app/api/v1/profiles/TEST01/subtitle-missing") != NULL, "subtitle-missing hits the profile endpoint");
    ok(lastTimeout == 5000, "subtitle-missing uses a 5 s timeout");
    ok(strstr(lastBody, "continued_without_subtitle") != NULL, "subtitle-missing body is sent without waiting");
    ok(!strstr(lastBody, "token="), "subtitle-missing POST body has no debrid token");

    MtSubMiss z; memset(&z, 0, sizeof z);
    snprintf(z.item_id, sizeof z.item_id, "tt7654321");
    snprintf(z.video_id, sizeof z.video_id, "tt7654321:2:5");
    snprintf(z.item_type, sizeof z.item_type, "series");
    snprintf(z.title, sizeof z.title, "O saptamana nebuna");
    z.season = 2; z.episode = 5;
    snprintf(z.preferred[0], sizeof z.preferred[0], "rum"); snprintf(z.preferred[1], sizeof z.preferred[1], "eng"); z.npref = 2;
    z.total_subtitles = 0;
    snprintf(z.source_addon, sizeof z.source_addon, "torbox-fallback");
    snprintf(z.source_name, sizeof z.source_name, "https://real-debrid.com/d/XX/ep.mkv?token=zz");
    snprintf(z.reason, sizeof z.reason, "no_subtitles_returned");
    snprintf(z.action, sizeof z.action, "missing_preferred_subtitles");
    lastTimeout = 0; lastUrl[0] = lastBody[0] = 0;
    mtsync_subtitle_missing(&z);
    ok(strstr(lastUrl, "/api/v1/profiles/TEST01/subtitle-missing") != NULL, "series episode with 0 subtitles posts subtitle-missing");
    ok(lastTimeout == 5000, "series subtitle-missing uses a 5 s timeout");
    ok(strstr(lastBody, "\"season\":2") && strstr(lastBody, "\"episode\":5"), "series subtitle-missing body has season and episode");
    ok(strstr(lastBody, "\"found_languages\":[]") != NULL, "series subtitle-missing found_languages is empty");
    ok(strstr(lastBody, "\"device_platform\":\"android_tv\"") != NULL, "series subtitle-missing device_platform is android_tv");
    ok(strstr(lastBody, "torbox-fallback") != NULL, "series subtitle-missing keeps the source addon");
    ok(!strstr(lastBody, "token=") && !strstr(lastBody, "real-debrid"), "series subtitle-missing sanitises the debrid source name");
    ok(strstr(lastBody, "no_subtitles_returned") != NULL, "empty series subtitle response is logged");
  }

  cJSON_Delete(j); cJSON_Delete(plugins); cJSON_Delete(history); cJSON_Delete(addons); cJSON_Delete(lib); cJSON_Delete(hj); cJSON_Delete(put);
  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all mtsync tests passed\n");
  return 0;
}
