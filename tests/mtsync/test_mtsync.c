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
const char *store_get(const char *k, const char *d) {
  if (!strcmp(k, "mtProfileId")) return ids;
  if (!strcmp(k, "mtSyncUrl")) return url;
  if (!strcmp(k, "mtAllowPluginEdits")) return allow;
  if (!strcmp(k, "mtDisplayName")) return name;
  if (!strcmp(k, "uiLang")) return "ro";
  if (!strcmp(k, "bingeWatch")) return "true";
  if (!strcmp(k, "defaultAudioTrack")) return "eng";
  return d;
}
void store_set(const char *k, const char *v) { if (!strcmp(k, "mtProfileId")) snprintf(ids, sizeof ids, "%s", v); if (!strcmp(k, "mtSyncUrl")) snprintf(url, sizeof url, "%s", v); }
void store_set_node(const char *k, cJSON *n) { (void)k; cJSON_Delete(n); }
cJSON *store_node(const char *k) { (void)k; return NULL; }
void store_flush(void) {}
void store_remove(const char *k) { if (!strcmp(k, "mtProfileId")) ids[0] = 0; }
const char *plat_asset_dir(void) { return "."; }
const char *plat_device_name(void) { return "Android TV test"; }
const char *plat_device_model(void) { return "SHIELD"; }
int i18n_init(const char *a, const char *l) { (void)a; (void)l; return 1; }
void profiles_account_enter(const char *a) { (void)a; }
void profiles_set_ask_at_start(int on) { (void)on; }
void lib_invalidate(void) {}
void sb_addons_replaced(void) {}
void sb_forget_local(void) { ids[0] = 0; }
const char *prefsubs_at(int i) { return i == 0 ? "ron" : i == 1 ? "eng" : ""; }
int prefsubs_only(void) { return 1; }
int contsync_enabled(void) { return 1; }
void contsync_set(int on) { (void)on; }
const char *update_current(void) { return "1.2.1"; }
unsigned net_get(const char *u, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) { (void)u; (void)cb; (void)ud; return 1; }
static int lastTimeout; static char lastUrl[512], lastBody[4096], lastMethod[8];
unsigned net_send(const char *m, const char *u, const char *h, const void *b, size_t n, int t, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) {
  (void)h; (void)cb; (void)ud;
  lastTimeout = t; snprintf(lastMethod, sizeof lastMethod, "%s", m ? m : "");
  snprintf(lastUrl, sizeof lastUrl, "%s", u ? u : "");
  size_t k = n < sizeof lastBody - 1 ? n : sizeof lastBody - 1; memcpy(lastBody, b ? b : "", k); lastBody[k] = 0;
  return 1;
}
unsigned net_post_json(const char *u, const char *j, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) { (void)u;(void)j;(void)cb;(void)ud; return 1; }
cJSON *net_json(const unsigned char *b) { return cJSON_Parse((const char *)b); }
void net_json_free(cJSON *j) { cJSON_Delete(j); }

int main(void) {
  char id[64], host[128], poster[256];
  ok(mtsync_norm_id("alex01", id, sizeof id) && !strcmp(id, "ALEX01"), "profile id is case-insensitive");
  ok(mtsync_norm_id("  ALEX01\r\n", id, sizeof id) && !strcmp(id, "ALEX01"), "profile id trims spaces and IME CR/LF");
  ok(mtsync_norm_id("\tALEX01\n", id, sizeof id) && !strcmp(id, "ALEX01"), "profile id trims tabs and trailing newline");
  ok(!mtsync_norm_id(" \r\n\t", id, sizeof id), "profile id empty after trim is rejected");
  ok(!mtsync_norm_id("bad id!", id, sizeof id), "profile id rejects punctuation");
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
    "{\"profile\":{\"user_profile_id\":\"ALEX01\",\"display_name\":\"Alex\",\"allow_user_plugin_edits\":false},"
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
  ok(!strcmp(js_str(hj, "subtitle_sync_mode", ""), "Ref sub"), "subtitle_sync_mode Ref sub");
  cJSON *put = mtsync_settings_put_body();
  ok(js_arr(put, "preferred_subtitle_languages") != NULL, "settings PUT body has preferred languages");

  /* a bootstrap larger than 64 KB must still parse: five plugins, settings, profile */
  {
    size_t cap = 80 * 1024; char *big = malloc(cap); size_t n = 0;
    n += (size_t)snprintf(big + n, cap - n,
      "{\"profile\":{\"user_profile_id\":\"ALEX01\",\"display_name\":\"Alex\",\"allow_user_plugin_edits\":false},"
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
    ok(prof && !strcmp(js_str(prof, "user_profile_id", ""), "ALEX01"), "large bootstrap keeps profile");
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
    snprintf(e.preferred[0], sizeof e.preferred[0], "ron"); snprintf(e.preferred[1], sizeof e.preferred[1], "rum"); e.npref = 2;
    snprintf(e.available[0], sizeof e.available[0], "eng"); snprintf(e.available[1], sizeof e.available[1], "spa"); e.navail = 2;
    e.total_subtitles = 4;
    snprintf(e.addons[0], sizeof e.addons[0], "OpenSubtitles v3"); e.naddons = 1;
    snprintf(e.source_addon, sizeof e.source_addon, "AIOStreams");
    snprintf(e.source_name, sizeof e.source_name, "https://real-debrid.com/d/XX/a.mkv?token=zz");
    snprintf(e.reason, sizeof e.reason, "only_non_preferred_languages");
    snprintf(e.action, sizeof e.action, "continued_without_subtitle");
    snprintf(e.device_platform, sizeof e.device_platform, "android-tv");
    snprintf(e.device_name, sizeof e.device_name, "SHIELD");
    snprintf(e.app_version, sizeof e.app_version, "1.2.1");
    cJSON *sj = mtsync_subtitle_missing_json(&e);
    ok(!strcmp(js_str(sj, "item_id", ""), "tt1234567"), "subtitle-missing item_id");
    ok(!strcmp(js_str(sj, "video_id", ""), "tt1234567:1:2"), "subtitle-missing video_id");
    ok(!strcmp(js_str(sj, "reason", ""), "only_non_preferred_languages"), "subtitle-missing reason");
    ok(!strcmp(js_str(sj, "action", ""), "continued_without_subtitle"), "subtitle-missing action");
    ok(cJSON_GetArraySize(js_arr(sj, "preferred_languages")) == 2, "subtitle-missing preferred_languages");
    ok(cJSON_GetArraySize(js_arr(sj, "available_languages")) == 2, "subtitle-missing available_languages");
    ok((int)js_num(sj, "total_subtitles_returned", 0) == 4, "subtitle-missing total_subtitles_returned");
    ok(!strcmp(js_str(sj, "source_name", ""), "AIOStreams"), "subtitle-missing JSON sanitises source_name");
    { char *printed = cJSON_PrintUnformatted(sj); ok(printed && !strstr(printed, "token="), "subtitle-missing JSON has no token"); free(printed); }
    cJSON_Delete(sj);

    snprintf(ids, sizeof ids, "ALEX01");
    lastTimeout = 0; lastUrl[0] = lastBody[0] = 0;
    mtsync_subtitle_missing(&e);
    ok(!strcmp(lastMethod, "POST"), "subtitle-missing is a POST");
    ok(strstr(lastUrl, "https://movietime-sync.vercel.app/api/v1/profiles/ALEX01/subtitle-missing") != NULL, "subtitle-missing hits the profile endpoint");
    ok(lastTimeout == 5000, "subtitle-missing uses a 5 s timeout");
    ok(strstr(lastBody, "continued_without_subtitle") != NULL, "subtitle-missing body is sent without waiting");
    ok(!strstr(lastBody, "token="), "subtitle-missing POST body has no debrid token");
  }

  cJSON_Delete(j); cJSON_Delete(plugins); cJSON_Delete(history); cJSON_Delete(addons); cJSON_Delete(lib); cJSON_Delete(hj); cJSON_Delete(put);
  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all mtsync tests passed\n");
  return 0;
}
