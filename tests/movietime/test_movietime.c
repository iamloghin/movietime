/* MovieTime sync client: bootstrap parsing, status errors, settings, history, plugin lock. */
#include "core/movietime_json.h"
#include "core/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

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
  ok(one && !strcmp(js_str(one, "watch_status", ""), "in_progress"), "partial playback is in_progress");
  ok(one && cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(one, "completed")), "partial playback is not completed");
  ok(one && js_num(one, "times_watched", -1) == 0, "partial playback keeps times_watched at 0");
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
                                     "continued_without_subtitle", "android_phone", "Pixel", "1.2.2", 1, 2);
    ok(!strcmp(js_str(miss, "item_id", ""), "tt1234567"), "missing-subtitle item id");
    ok(!strcmp(js_str(miss, "video_id", ""), "tt1234567:1:2"), "missing-subtitle video id");
    ok(!strcmp(js_str(miss, "action", ""), "continued_without_subtitle"), "missing-subtitle action");
    ok(!strcmp(js_str(miss, "reason", ""), "only_non_preferred_languages"), "missing-subtitle reason");
    ok(js_num(miss, "total_subtitles_returned", -1) == 4, "missing-subtitle total");
    ok(!strcmp(js_str(miss, "device_platform", ""), "android_phone"), "missing-subtitle platform");
    ok(js_num(miss, "season", -1) == 1 && js_num(miss, "episode", -1) == 2, "missing-subtitle season and episode");
    ok(cJSON_GetArraySize(js_arr(miss, "found_languages")) == 2, "missing-subtitle found languages");
    ok(!strstr(js_str(miss, "source_name", ""), "http") && !strstr(js_str(miss, "source_name", ""), "token"), "source name drops the stream address");
    ok(strstr(js_str(miss, "source_name", ""), "1080p") != NULL, "source name keeps the release label");
    cJSON_Delete(miss); }
  { const char *pref[] = { "rum", "eng" }; const char *none[] = { NULL };
    cJSON *empty = mt_submiss_payload("tt555", "tt555:2:5", "series", "O săptămână nebună", pref, 2, none, 0, 0, none, 0,
                                      "torbox-fallback", "1080p", "no_subtitles_returned",
                                      "missing_preferred_subtitle", "android_phone", "Pixel", "1.2.2", 2, 5);
    ok(!strcmp(js_str(empty, "reason", ""), "no_subtitles_returned"), "a series with zero subtitles reports no subtitles");
    ok(js_num(empty, "season", -1) == 2 && js_num(empty, "episode", -1) == 5, "a series episode is logged with season and episode");
    ok(cJSON_GetArraySize(js_arr(empty, "found_languages")) == 0, "zero subtitles logs an empty found-language list");
    ok(!strcmp(mt_submiss_reason(0, 1), "addon_error_or_timeout"), "a subtitle timeout still reports a failure");
    cJSON_Delete(empty); }

  p.allow_plugin_edits = 1;
  ok(!mt_plugins_locked(&p), "plugin edits allowed when the profile says so");

  cJSON *marked = cJSON_Parse("{\"ttm\":{\"_id\":\"ttm\",\"type\":\"movie\",\"name\":\"Marked\",\"updatedAt\":\"2026-04-01T00:00:00.000Z\","
                              "\"state\":{\"timeOffset\":0,\"duration\":0,\"timesWatched\":1,\"flaggedWatched\":0}}}");
  cJSON *markedPayload = mt_history_payload(marked);
  const cJSON *markedItem = cJSON_GetArrayItem(js_arr(markedPayload, "items"), 0);
  ok(markedItem && !strcmp(js_str(markedItem, "watch_status", ""), "completed"), "mark as watched is completed");
  ok(markedItem && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(markedItem, "completed")), "mark as watched sets completed");
  ok(markedItem && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(markedItem, "watched")), "mark as watched sets watched");
  ok(markedItem && js_num(markedItem, "times_watched", 0) >= 1, "mark as watched sends times_watched");
  ok(markedItem && js_num(markedItem, "time_offset", -1) == 0 && js_num(markedItem, "duration", -1) == 0, "mark as watched keeps a zero place");
  ok(markedItem && js_num(markedItem, "time_watched_delta_ms", -1) == 0, "history items always carry time_watched_delta_ms");
  mt_watch_add("ttm", 1500);
  mt_watch_add("ttm", 400);
  ok(mt_watch_delta("ttm") == 1900, "active playback milliseconds accumulate");
  mt_watch_stamp(markedPayload);
  ok(js_num(cJSON_GetArrayItem(js_arr(markedPayload, "items"), 0), "time_watched_delta_ms", -1) == 1900, "history sync stamps the watch-time delta");
  mt_watch_take();
  ok(mt_watch_delta("ttm") == 0, "a sync in flight clears the local delta");
  mt_watch_add("ttm", 250);
  mt_watch_rollback();
  ok(mt_watch_delta("ttm") == 2150, "a failed sync puts the in-flight delta back");
  mt_watch_take();
  mt_watch_commit();
  ok(mt_watch_delta("ttm") == 0, "a successful sync resets the watch-time delta");
  ok(mt_foryou_title("For You") && mt_foryou_title("Pentru dvs.") && mt_foryou_title("Recommended for you"), "For you row titles are hidden");
  ok(!mt_foryou_title("În cinema") && !mt_foryou_title("Popular"), "other Home rows stay visible");
  { cJSON *cine = cJSON_Parse("{\"title\":\"În cinema\",\"metas\":[{\"id\":\"tt1234567\",\"type\":\"movie\",\"name\":\"Movie Title\"}]}");
    const cJSON *metas = mt_cinema_metas(cine);
    ok(metas && cJSON_GetArraySize(metas) == 1 && !strcmp(js_str(cJSON_GetArrayItem(metas, 0), "id", ""), "tt1234567"), "in-cinema metas parse");
    cJSON_Delete(cine); }
  { cJSON *emptyCine = cJSON_Parse("{\"title\":\"În cinema\",\"metas\":[]}");
    ok(mt_cinema_metas(emptyCine) && cJSON_GetArraySize(mt_cinema_metas(emptyCine)) == 0, "an empty in-cinema list has no items");
    cJSON_Delete(emptyCine); }
  ok(mt_cinema_metas(NULL) == NULL, "a failed in-cinema answer has no metas");

  cJSON *fresh = cJSON_Parse("{\"ttn\":{\"_id\":\"ttn\",\"type\":\"movie\",\"updatedAt\":\"2026-04-01T00:00:00.000Z\","
                             "\"state\":{\"timeOffset\":0,\"duration\":100000,\"timesWatched\":0}}}");
  cJSON *freshPayload = mt_history_payload(fresh);
  const cJSON *freshItem = cJSON_GetArrayItem(js_arr(freshPayload, "items"), 0);
  ok(freshItem && !strcmp(js_str(freshItem, "watch_status", ""), "not_started"), "an untouched title is not_started");
  ok(freshItem && cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(freshItem, "completed")), "an untouched title is not completed");

  cJSON *nearEnd = cJSON_Parse("{\"ttp\":{\"_id\":\"ttp\",\"type\":\"movie\",\"updatedAt\":\"2026-04-01T00:00:00.000Z\","
                               "\"state\":{\"timeOffset\":90000,\"duration\":100000,\"timesWatched\":0}}}");
  cJSON *nearPayload = mt_history_payload(nearEnd);
  const cJSON *nearItem = cJSON_GetArrayItem(js_arr(nearPayload, "items"), 0);
  ok(nearItem && !strcmp(js_str(nearItem, "watch_status", ""), "completed"), "playback at 90 percent is completed");

  unsigned char bits[1] = { 1 }, comp[64]; uLongf cn = sizeof comp;
  compress(comp, &cn, bits, 1);
  static const char *B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  char b64[96]; int bo = 0;
  for (uLongf i = 0; i < cn; i += 3) {
    unsigned v = (comp[i] << 16) | (i + 1 < cn ? comp[i + 1] << 8 : 0) | (i + 2 < cn ? comp[i + 2] : 0);
    b64[bo++] = B64[(v >> 18) & 63]; b64[bo++] = B64[(v >> 12) & 63];
    b64[bo++] = i + 1 < cn ? B64[(v >> 6) & 63] : '='; b64[bo++] = i + 2 < cn ? B64[v & 63] : '=';
  }
  b64[bo] = 0;
  char seriesJson[512];
  snprintf(seriesJson, sizeof seriesJson,
           "{\"tts\":{\"_id\":\"tts\",\"type\":\"series\",\"updatedAt\":\"2026-04-02T00:00:00.000Z\","
           "\"state\":{\"timeOffset\":0,\"duration\":0,\"timesWatched\":0,\"watched\":\"tt1:1:%s\"}}}", b64);
  cJSON *series = cJSON_Parse(seriesJson);
  cJSON *seriesPayload = mt_history_payload(series);
  const cJSON *seriesItem = cJSON_GetArrayItem(js_arr(seriesPayload, "items"), 0);
  ok(seriesItem && !strcmp(js_str(seriesItem, "watch_status", ""), "completed"), "a marked series episode is completed");
  ok(seriesItem && js_num(seriesItem, "times_watched", 0) >= 1, "a marked series sends times_watched");

  cJSON *remoteMark = cJSON_Parse("[{\"item_id\":\"ttw\",\"item_type\":\"movie\",\"name\":\"Seen\",\"time_offset\":0,\"duration\":0,"
                                  "\"watch_status\":\"completed\",\"completed\":true,\"times_watched\":2,\"watched\":true,"
                                  "\"updated_at\":\"2026-04-03T00:00:00.000Z\"}]");
  cJSON *remoteLib = mt_history_merge(NULL, remoteMark);
  const cJSON *remoteItem = cJSON_GetObjectItemCaseSensitive(remoteLib, "ttw");
  ok(remoteItem && js_num(js_obj(remoteItem, "state"), "timesWatched", 0) == 2, "completed history restores times_watched");
  cJSON *remoteAgain = mt_history_payload(remoteLib);
  const cJSON *remoteOut = cJSON_GetArrayItem(js_arr(remoteAgain, "items"), 0);
  ok(remoteOut && !strcmp(js_str(remoteOut, "watch_status", ""), "completed"), "restored mark encodes as completed");

  cJSON *look = cJSON_CreateObject();
  cJSON_AddStringToObject(look, "subtitleSize", "3");
  cJSON_AddStringToObject(look, "subsPosPct", "12");
  cJSON_AddStringToObject(look, "subsColor", "#ffe600");
  cJSON_AddStringToObject(look, "subsOutlineColor", "#ffffff");
  cJSON_AddStringToObject(look, "subsBgStyle", ".6");
  cJSON_AddStringToObject(look, "subsBold", "true");
  cJSON *lookOut = mt_settings_from_prefs(look);
  ok(js_num(lookOut, "subtitles_size", 0) == 120, "subtitle size syncs as a percent");
  ok(js_num(lookOut, "subtitles_offset", 0) == 12, "subtitle offset syncs");
  ok(!strcmp(js_str(lookOut, "subtitles_text_color", ""), "#FFE600FF"), "subtitle text color syncs as RGBA");
  ok(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(lookOut, "subtitles_bold")), "subtitle bold syncs");
  ok(!strcmp(js_str(lookOut, "subtitles_outline_color", ""), "#FFFFFFFF"), "subtitle outline color syncs as RGBA");
  ok(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(lookOut, "subtitles_background_enabled")), "a visible subtitle background is enabled");
  ok(!strcmp(js_str(lookOut, "subtitles_background_style", ""), "semi-transparent"), "semi-transparent background style");
  ok(!strcmp(js_str(lookOut, "subtitles_background_color", ""), "#00000099"), "semi-transparent background color");
  ok(js_num(lookOut, "subtitles_background_opacity", -1) == 60, "semi-transparent background opacity");

  cJSON *solid = cJSON_CreateObject();
  cJSON_AddStringToObject(solid, "subsBgStyle", "1");
  cJSON *solidOut = mt_settings_from_prefs(solid);
  ok(!strcmp(js_str(solidOut, "subtitles_background_style", ""), "solid"), "solid background style");
  ok(js_num(solidOut, "subtitles_background_opacity", -1) == 100, "solid background opacity");
  ok(!strcmp(js_str(solidOut, "subtitles_background_color", ""), "#000000FF"), "solid background color");

  cJSON *none = cJSON_CreateObject();
  cJSON_AddStringToObject(none, "subsBgStyle", "0");
  cJSON *noneOut = mt_settings_from_prefs(none);
  ok(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(noneOut, "subtitles_background_enabled")), "no subtitle background is disabled");
  ok(!strcmp(js_str(noneOut, "subtitles_background_style", ""), "none"), "no background style");
  ok(!strcmp(js_str(noneOut, "subtitles_background_color", ""), "#00000000"), "transparent background color");
  ok(js_num(noneOut, "subtitles_background_opacity", -1) == 0, "transparent background opacity");

  cJSON *remoteLook = cJSON_Parse("{\"subtitles_size\":125,\"subtitles_offset\":18,\"subtitles_text_color\":\"#00E5FFFF\","
                                  "\"subtitles_bold\":true,\"subtitles_outline_color\":\"#000000FF\","
                                  "\"subtitles_background_enabled\":true,\"subtitles_background_style\":\"solid\","
                                  "\"subtitles_background_color\":\"#000000FF\",\"subtitles_background_opacity\":100}");
  cJSON *applied = cJSON_CreateObject();
  ok(mt_settings_apply(applied, remoteLook) >= 6, "bootstrap subtitle appearance applies");
  ok(!strcmp(js_str(applied, "subtitleSize", ""), "3"), "125 percent maps to the nearest subtitle size");
  ok(!strcmp(js_str(applied, "subsPosPct", ""), "18"), "bootstrap subtitle offset applies");
  ok(!strcmp(js_str(applied, "subsColor", ""), "#00e5ff"), "bootstrap subtitle text color applies");
  ok(!strcmp(js_str(applied, "subsBold", ""), "true"), "bootstrap subtitle bold applies");
  ok(!strcmp(js_str(applied, "subsOutlineColor", ""), "#000000"), "bootstrap subtitle outline applies");
  ok(!strcmp(js_str(applied, "subsBgStyle", ""), "1"), "bootstrap solid background applies");
  cJSON *round = mt_settings_from_prefs(applied);
  ok(js_num(round, "subtitles_size", 0) == 120, "applied subtitle size serializes again");
  ok(!strcmp(js_str(round, "subtitles_text_color", ""), "#00E5FFFF"), "applied subtitle color serializes again");
  ok(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(round, "subtitles_bold")), "applied subtitle bold serializes again");

  cJSON_Delete(j); cJSON_Delete(prefs); cJSON_Delete(out); cJSON_Delete(addons); cJSON_Delete(back);
  cJSON_Delete(local); cJSON_Delete(merged); cJSON_Delete(olderLocal); cJSON_Delete(merged2); cJSON_Delete(payload);
  cJSON_Delete(rich); cJSON_Delete(richPayload); cJSON_Delete(incoming); cJSON_Delete(decoded); cJSON_Delete(again);
  cJSON_Delete(marked); cJSON_Delete(markedPayload); cJSON_Delete(fresh); cJSON_Delete(freshPayload);
  cJSON_Delete(nearEnd); cJSON_Delete(nearPayload); cJSON_Delete(series); cJSON_Delete(seriesPayload);
  cJSON_Delete(remoteMark); cJSON_Delete(remoteLib); cJSON_Delete(remoteAgain);
  cJSON_Delete(look); cJSON_Delete(lookOut); cJSON_Delete(solid); cJSON_Delete(solidOut);
  cJSON_Delete(none); cJSON_Delete(noneOut); cJSON_Delete(remoteLook); cJSON_Delete(applied); cJSON_Delete(round);
  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all passed\n");
  return 0;
}
