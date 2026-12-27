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

  p.allow_plugin_edits = 1;
  ok(!mt_plugins_locked(&p), "plugin edits allowed when the profile says so");

  cJSON_Delete(j); cJSON_Delete(prefs); cJSON_Delete(out); cJSON_Delete(addons); cJSON_Delete(back);
  cJSON_Delete(local); cJSON_Delete(merged); cJSON_Delete(olderLocal); cJSON_Delete(merged2); cJSON_Delete(payload);
  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all passed\n");
  return 0;
}
