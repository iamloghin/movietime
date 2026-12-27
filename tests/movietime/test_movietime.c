/* MovieTime sync client: bootstrap parsing, status errors, settings, history, plugin lock. */
#include "core/movietime_json.h"
#include "core/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
static void ok(int cond, const char *msg) { if (!cond) { fprintf(stderr, "FAIL %s\n", msg); fails++; } else printf("ok %s\n", msg); }

int main(void) {
  ok(mt_profile_id_ok("Alex01"), "alphanumeric profile id");
  ok(!mt_profile_id_ok("bad id"), "spaces rejected");
  ok(!mt_profile_id_ok(""), "empty id rejected");
  ok(mt_base_url_ok(MT_DEFAULT_URL), "default sync url");
  ok(!mt_base_url_ok("ftp://example"), "non-http url rejected");
  char url[300];
  mt_api_url(MT_DEFAULT_URL "/", "Demo1", "/bootstrap", url, sizeof url);
  ok(!strcmp(url, "https://movietime-sync.vercel.app/api/v1/profiles/Demo1/bootstrap"), "bootstrap url");
  char migrated[260];
  ok(mt_migrate_base("https://movietime-sync.apps.grok.bot/", migrated, sizeof migrated) && !strcmp(migrated, MT_DEFAULT_URL), "legacy sync url migrates");
  ok(mt_migrate_base("https://movietime-sync.apps.grok.bot", migrated, sizeof migrated) && !strcmp(migrated, MT_DEFAULT_URL), "legacy sync url without a slash migrates");
  ok(!mt_migrate_base("https://sync.example.test", migrated, sizeof migrated), "a custom sync url is kept");
  ok(!mt_migrate_base(MT_DEFAULT_URL, migrated, sizeof migrated), "the current default is left as it is");
  ok(!strcmp(mt_status_message(404), "Invalid User Profile ID"), "404 message");
  ok(!strcmp(mt_status_message(403), "This profile is disabled"), "403 message");

  const char *boot =
    "{\"profile\":{\"userProfileId\":\"Demo1\",\"display_name\":\"Alex\",\"allow_user_plugin_edits\":false},"
    "\"settings\":{\"interface_language\":\"ro\",\"preferred_subtitle_languages\":[\"rum\",\"eng\"],"
    "\"only_preferred_subtitles\":true,\"continuous_subtitle_autosync\":true,"
    "\"subtitle_appearance\":{\"subtitleSize\":\"3\"},\"playback\":{\"enableNextVideo\":\"false\"}},"
    "\"plugins\":[{\"sort_order\":2,\"transportUrl\":\"https://b.example/manifest.json\",\"manifest\":{\"id\":\"b\",\"name\":\"B\"}},"
    "{\"sort_order\":1,\"transportUrl\":\"https://a.example/manifest.json\",\"manifest\":{\"id\":\"a\",\"name\":\"A\"}}],"
    "\"history\":[{\"_id\":\"tt1\",\"name\":\"Film\",\"updatedAt\":\"2026-01-02T00:00:00.000Z\",\"state\":{\"timeOffset\":40}}]}";
  cJSON *j = cJSON_Parse(boot);
  MtProfile p; const cJSON *settings, *plugins, *history;
  ok(mt_parse_bootstrap(j, &p, &settings, &plugins, &history), "bootstrap parses");
  ok(!strcmp(p.id, "Demo1") && !strcmp(p.name, "Alex"), "profile id and display name");
  ok(mt_plugins_locked(&p), "admin-locked plugins by default");
  ok(settings && plugins && history, "settings plugins history present");

  cJSON *prefs = cJSON_CreateObject();
  cJSON_AddStringToObject(prefs, "uiLang", "en");
  cJSON_AddStringToObject(prefs, "subsPrefLangs", "eng");
  cJSON_AddStringToObject(prefs, "subsOnlyPref", "false");
  cJSON_AddStringToObject(prefs, "subsContSync", "false");
  ok(mt_settings_apply(prefs, settings) >= 4, "settings applied");
  ok(!strcmp(js_str(prefs, "uiLang", ""), "ro"), "interface language");
  ok(!strcmp(js_str(prefs, "subsPrefLangs", ""), "rum,eng"), "preferred subtitle languages");
  ok(!strcmp(js_str(prefs, "subsOnlyPref", ""), "true"), "strict preferred subtitles");
  ok(!strcmp(js_str(prefs, "subsContSync", ""), "true"), "continuous subtitle auto-sync");
  ok(!strcmp(js_str(prefs, "subtitleSize", ""), "3"), "subtitle appearance");
  ok(!strcmp(js_str(prefs, "enableNextVideo", ""), "false"), "playback toggle");
  cJSON *out = mt_settings_from_prefs(prefs);
  ok(!strcmp(js_str(out, "interface_language", ""), "ro"), "settings sync body language");
  ok(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(out, "continuous_subtitle_autosync")), "settings sync body autosync");
  ok(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(out, "preferred_subtitle_languages")) == 2, "settings sync body languages");

  cJSON *addons = mt_plugins_to_addons(plugins);
  ok(cJSON_GetArraySize(addons) == 2, "two plugins");
  ok(!strcmp(js_str(cJSON_GetArrayItem(addons, 0), "transportUrl", ""), "https://a.example/manifest.json"), "plugins sorted by sort_order");
  cJSON *back = mt_addons_to_plugins(addons);
  ok(js_num(cJSON_GetArrayItem(back, 1), "sort_order", -1) == 1, "plugin sync keeps sort_order");

  cJSON *local = cJSON_Parse("{\"tt1\":{\"_id\":\"tt1\",\"updatedAt\":\"2026-01-03T00:00:00.000Z\",\"state\":{\"timeOffset\":90}},"
                             "\"tt2\":{\"_id\":\"tt2\",\"updatedAt\":\"2026-01-01T00:00:00.000Z\"}}");
  cJSON *merged = mt_history_merge(local, history);
  ok(js_num(js_obj(cJSON_GetObjectItemCaseSensitive(merged, "tt1"), "state"), "timeOffset", 0) == 90, "newer local watch progress wins");
  cJSON *olderLocal = cJSON_Parse("{\"tt1\":{\"_id\":\"tt1\",\"updatedAt\":\"2026-01-01T00:00:00.000Z\",\"state\":{\"timeOffset\":10}}}");
  cJSON *merged2 = mt_history_merge(olderLocal, history);
  ok(js_num(js_obj(cJSON_GetObjectItemCaseSensitive(merged2, "tt1"), "state"), "timeOffset", 0) == 40, "newer remote watch progress wins");
  cJSON *payload = mt_history_payload(merged);
  const cJSON *items = js_arr(payload, "items");
  ok(items && cJSON_GetArraySize(items) == 2, "history sync payload");
  ok(js_str(cJSON_GetArrayItem(items, 0), "updatedAt", "")[0] != 0, "history items carry updatedAt");

  char host[128];
  mt_source_host("https://cdn.torbox.app/dl/file.mkv?token=SECRETTOKEN&expires=1", host, sizeof host);
  ok(!strcmp(host, "cdn.torbox.app"), "source_host keeps the hostname only");
  mt_source_host("https://user:pass@cdn.torbox.app/path?api_key=SECRETTOKEN", host, sizeof host);
  ok(!strcmp(host, "cdn.torbox.app"), "source_host drops userinfo, path and query");
  mt_source_host("https://CDN.Torbox.App:443/x", host, sizeof host);
  ok(!strcmp(host, "cdn.torbox.app"), "source_host drops the port");
  mt_source_host("p2p://abcdef/0", host, sizeof host);
  ok(host[0] == 0, "a torrent address has no source host");
  mt_source_host("cdn.torbox.app", host, sizeof host);
  ok(!strcmp(host, "cdn.torbox.app"), "an already clean hostname is kept");
  char quality[48];
  mt_source_quality("SELection 2160p Remux HDR", quality, sizeof quality);
  ok(!strcmp(quality, "2160p Remux HDR"), "source quality keeps resolution, remux and hdr");
  char cleaned[160];
  mt_clean_label("  Film   https://cdn.torbox.app/dl?token=SECRETTOKEN  1080p ", cleaned, sizeof cleaned);
  ok(!strcmp(cleaned, "Film 1080p"), "source name drops embedded stream urls");
  char poster[200];
  mt_public_url("https://images.example/p.jpg?token=SECRETTOKEN", poster, sizeof poster);
  ok(!strcmp(poster, "https://images.example/p.jpg"), "poster urls drop the query");

  mt_history_device("android-phone", "Nothing Phone (4a)", "1.2.2");
  cJSON *rich = cJSON_Parse("{\"tt9\":{\"_id\":\"tt9\",\"type\":\"series\",\"name\":\"Show\",\"poster\":\"https://img.example/p.jpg?sig=SECRETTOKEN\","
                            "\"removed\":false,\"updatedAt\":\"2026-02-01T00:00:00.000Z\","
                            "\"state\":{\"timeOffset\":125000,\"duration\":2400000,\"video_id\":\"tt9:1:3\",\"timesWatched\":0},"
                            "\"mt\":{\"video_id\":\"tt9:1:3\",\"subtitle_lang\":\"ron\",\"subtitle_label\":\"Romanian - OpenSubtitles\","
                            "\"subtitle_source\":\"external\",\"subtitle_delay\":1.4,\"subtitle_sync_mode\":\"Manual\","
                            "\"audio_lang\":\"eng\",\"audio_track\":\"English (EAC3 5.1)\",\"source_name\":\"AIOStreams 1080p\","
                            "\"source_addon\":\"AIOStreams\",\"source_quality\":\"1080p\","
                            "\"source_host\":\"https://cdn.torbox.app/file/abc?token=SECRETTOKEN\","
                            "\"device_platform\":\"android-phone\",\"device_name\":\"Nothing Phone (4a)\",\"app_version\":\"1.2.2\"}}}");
  cJSON *richPayload = mt_history_payload(rich);
  const cJSON *richItems = js_arr(richPayload, "items");
  const cJSON *one = richItems ? cJSON_GetArrayItem(richItems, 0) : NULL;
  ok(one && !strcmp(js_str(one, "item_id", ""), "tt9"), "history item_id");
  ok(one && !strcmp(js_str(one, "item_type", ""), "series"), "history item_type");
  ok(one && !strcmp(js_str(one, "name", ""), "Show"), "history name");
  ok(one && js_num(one, "time_offset", 0) == 125000, "history time_offset stays in milliseconds");
  ok(one && js_num(one, "duration", 0) == 2400000, "history duration stays in milliseconds");
  ok(one && cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(one, "watched")), "in-progress item is not watched");
  ok(one && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(one, "in_library")), "library item stays in the library");
  ok(one && !strcmp(js_str(one, "updated_at", ""), "2026-02-01T00:00:00.000Z"), "history updated_at");
  ok(one && !strcmp(js_str(one, "poster", ""), "https://img.example/p.jpg"), "history poster drops the query");
  ok(one && !strcmp(js_str(one, "video_id", ""), "tt9:1:3"), "history video_id");
  ok(one && !strcmp(js_str(one, "subtitle_lang", ""), "ron"), "history subtitle_lang");
  ok(one && !strcmp(js_str(one, "subtitle_label", ""), "Romanian - OpenSubtitles"), "history subtitle_label");
  ok(one && !strcmp(js_str(one, "subtitle_source", ""), "external"), "history subtitle_source");
  ok(one && js_num(one, "subtitle_delay", 0) == 1.4, "history subtitle_delay");
  ok(one && !strcmp(js_str(one, "subtitle_sync_mode", ""), "Manual"), "history subtitle_sync_mode");
  ok(one && !strcmp(js_str(one, "audio_lang", ""), "eng"), "history audio_lang");
  ok(one && !strcmp(js_str(one, "audio_track", ""), "English (EAC3 5.1)"), "history audio_track");
  ok(one && !strcmp(js_str(one, "source_name", ""), "AIOStreams 1080p"), "history source_name");
  ok(one && !strcmp(js_str(one, "source_addon", ""), "AIOStreams"), "history source_addon");
  ok(one && !strcmp(js_str(one, "source_quality", ""), "1080p"), "history source_quality");
  ok(one && !strcmp(js_str(one, "source_host", ""), "cdn.torbox.app"), "history source_host is the hostname");
  ok(one && !strcmp(js_str(one, "device_platform", ""), "android-phone"), "history device_platform");
  ok(one && !strcmp(js_str(one, "device_name", ""), "Nothing Phone (4a)"), "history device_name");
  ok(one && !strcmp(js_str(one, "app_version", ""), "1.2.2"), "history app_version");
  char *printed = cJSON_PrintUnformatted(richPayload);
  ok(printed && !strstr(printed, "SECRETTOKEN") && !strstr(printed, "token=") && !strstr(printed, "/file/abc"), "history payload never carries a stream token or path");
  free(printed);

  cJSON *incoming = cJSON_Parse("[{\"item_id\":\"tt8\",\"item_type\":\"movie\",\"name\":\"Film\",\"poster\":\"https://img.example/f.jpg\","
                                "\"time_offset\":40000,\"duration\":100000,\"watched\":false,\"in_library\":true,"
                                "\"updated_at\":\"2026-03-01T00:00:00.000Z\",\"video_id\":\"tt8\",\"subtitle_lang\":\"eng\","
                                "\"subtitle_source\":\"embedded\",\"subtitle_delay\":0,\"subtitle_sync_mode\":\"Audio\","
                                "\"audio_lang\":\"ron\",\"source_host\":\"cdn.torbox.app\",\"device_platform\":\"android-phone\"}]");
  cJSON *decoded = mt_history_merge(NULL, incoming);
  const cJSON *backItem = cJSON_GetObjectItemCaseSensitive(decoded, "tt8");
  ok(backItem && !strcmp(js_str(backItem, "_id", ""), "tt8"), "snake_case history decodes the title id");
  ok(backItem && js_num(js_obj(backItem, "state"), "timeOffset", 0) == 40000, "snake_case history restores the watch place");
  ok(backItem && !strcmp(js_str(js_obj(backItem, "state"), "video_id", ""), "tt8"), "snake_case history restores the video id");
  ok(backItem && !strcmp(js_str(js_obj(backItem, "mt"), "subtitle_lang", ""), "eng"), "snake_case history keeps subtitle telemetry");
  ok(backItem && !strcmp(js_str(js_obj(backItem, "mt"), "subtitle_sync_mode", ""), "Audio"), "snake_case history keeps the auto-sync mode");
  cJSON *again = mt_history_payload(decoded);
  const cJSON *againItem = cJSON_GetArrayItem(js_arr(again, "items"), 0);
  ok(againItem && !strcmp(js_str(againItem, "subtitle_sync_mode", ""), "Audio"), "decoded telemetry encodes again");
  ok(againItem && !strcmp(js_str(againItem, "source_host", ""), "cdn.torbox.app"), "decoded source_host stays a hostname");

  mt_api_url(MT_DEFAULT_URL, "Demo1", "/subtitle-missing", url, sizeof url);
  ok(!strcmp(url, "https://movietime-sync.vercel.app/api/v1/profiles/Demo1/subtitle-missing"), "subtitle-missing url");
  ok(!strcmp(mt_submiss_reason(0, 0), "no_subtitles_returned"), "zero subtitles");
  ok(!strcmp(mt_submiss_reason(4, 0), "only_non_preferred_languages"), "other languages only");
  ok(!strcmp(mt_submiss_reason(0, 1), "addon_error_or_timeout"), "lookup failure with no subtitles");
  ok(!strcmp(mt_submiss_reason(3, 1), "only_non_preferred_languages"), "a partial failure still reports the languages found");
  { const char *pref[] = { "rum", "eng" }; const char *avail[] = { "eng", "spa" }; const char *ads[] = { "OpenSubtitles v3" };
    cJSON *miss = mt_submiss_payload("tt1234567", "tt1234567:1:2", "series", "Show", pref, 2, avail, 2, 4, ads, 1,
                                     "AIOStreams", "https://cdn.example/file?token=secret 1080p BluRay", "only_non_preferred_languages",
                                     "continued_without_subtitle", "android-phone", "Pixel", "1.2.2");
    ok(!strcmp(js_str(miss, "item_id", ""), "tt1234567"), "missing-subtitle item id");
    ok(!strcmp(js_str(miss, "video_id", ""), "tt1234567:1:2"), "missing-subtitle video id");
    ok(!strcmp(js_str(miss, "action", ""), "continued_without_subtitle"), "missing-subtitle action");
    ok(!strcmp(js_str(miss, "reason", ""), "only_non_preferred_languages"), "missing-subtitle reason");
    ok(js_num(miss, "total_subtitles_returned", -1) == 4, "missing-subtitle total");
    ok(!strstr(js_str(miss, "source_name", ""), "http") && !strstr(js_str(miss, "source_name", ""), "token"), "source name drops the stream address");
    ok(strstr(js_str(miss, "source_name", ""), "1080p") != NULL, "source name keeps the release label");
    cJSON_Delete(miss); }

  p.allow_plugin_edits = 1;
  ok(!mt_plugins_locked(&p), "plugin edits allowed when the profile says so");

  cJSON_Delete(j); cJSON_Delete(prefs); cJSON_Delete(out); cJSON_Delete(addons); cJSON_Delete(back);
  cJSON_Delete(local); cJSON_Delete(merged); cJSON_Delete(olderLocal); cJSON_Delete(merged2); cJSON_Delete(payload);
  cJSON_Delete(rich); cJSON_Delete(richPayload); cJSON_Delete(incoming); cJSON_Delete(decoded); cJSON_Delete(again);
  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all passed\n");
  return 0;
}
