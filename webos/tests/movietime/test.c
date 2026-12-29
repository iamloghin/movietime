#include "core/movietime.h"
#include "core/store.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* transportUrl of an addon, for the torbox check */
static const char *js_check(const cJSON *a) {
  const cJSON *u = cJSON_GetObjectItemCaseSensitive(a, "transportUrl");
  return cJSON_IsString(u) ? u->valuestring : "";
}

static int fails;
#define CHECK(c, m) do { if (!(c)) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); } while (0)

static char kv[64][2][256]; static int nk;
static cJSON *nodes[16]; static char nk_[16][32]; static int nn;
static int fk(const char *k) { for (int i = 0; i < nk; i++) if (!strcmp(kv[i][0], k)) return i; return -1; }
const char *store_get(const char *k, const char *d) { int i = fk(k); return i < 0 ? d : kv[i][1]; }
void store_set(const char *k, const char *v) { int i = fk(k); if (i < 0) { i = nk++; snprintf(kv[i][0], 256, "%s", k); } snprintf(kv[i][1], 256, "%s", v ? v : ""); }
void store_remove(const char *k) { int i = fk(k); if (i >= 0) kv[i][1][0] = 0; }
void store_flush(void) {}
cJSON *store_node(const char *k) { for (int i = 0; i < nn; i++) if (!strcmp(nk_[i], k)) return nodes[i]; return NULL; }
void store_set_node(const char *k, cJSON *n) { for (int i = 0; i < nn; i++) if (!strcmp(nk_[i], k)) { nodes[i] = n; return; } snprintf(nk_[nn], 32, "%s", k); nodes[nn++] = n; }
static char lastGet[256], lastPatchUrl[256], lastPatchBody[512];
static int patchOk;
static void on_patch_test(int ok, const char *err, void *ud) { (void)err; (void)ud; patchOk = ok; }
unsigned net_get(const char *url, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) {
  snprintf(lastGet, sizeof lastGet, "%s", url ? url : "");
  if (cb && url && strstr(url, "/in-cinema/tt0111161")) { const char *e = "{\"error\":\"Movie not found in the current cinema catalog\"}"; cb(404, (const unsigned char *)e, strlen(e), ud); }
  else if (cb && url && strstr(url, "/in-cinema/tt21357150")) { const char *e = "{\"id\":\"tt21357150\",\"digital_status\":\"unknown\",\"digital_release_date\":null}"; cb(200, (const unsigned char *)e, strlen(e), ud); }
  return 1;
}
static char lastHdr[80];
unsigned net_get_hdr(const char *url, const char *hdr, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) {
  snprintf(lastHdr, sizeof lastHdr, "%s", hdr ? hdr : "");
  return net_get(url, cb, ud);
}
unsigned net_post_json(const char *url, const char *json, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) { (void)url; (void)json; (void)cb; (void)ud; return 1; }
unsigned net_post_hdr_t(const char *url, const char *body, const char *ct, const char *headers, int timeoutMs, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) {
  (void)url; (void)body; (void)ct; (void)timeoutMs; snprintf(lastHdr, sizeof lastHdr, "%s", headers ? headers : "");
  if (cb) cb(200, (const unsigned char *)"{}", 2, ud); return 1;
}
unsigned net_send(const char *method, const char *url, const char *headers, const void *body, size_t len, int timeoutMs, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) {
  (void)headers; (void)len; (void)timeoutMs;
  if (method && !strcmp(method, "PATCH")) {
    snprintf(lastPatchUrl, sizeof lastPatchUrl, "%s", url ? url : "");
    snprintf(lastPatchBody, sizeof lastPatchBody, "%s", body ? (const char *)body : "");
    snprintf(lastHdr, sizeof lastHdr, "%s", headers ? headers : "");
    if (cb) {
      const char *ok = strstr(lastPatchBody, "display_name")
        ? "{\"display_name\":\"Alex Pop\",\"avatar\":{\"kind\":\"preset\",\"id\":\"fox\"},\"updated_at\":\"2026-12-29T00:00:00Z\"}"
        : strstr(lastPatchBody, "\"avatar\":null")
          ? "{\"display_name\":\"Alex Pop\",\"avatar\":null,\"updated_at\":\"2026-12-29T00:00:00Z\"}"
          : "{\"display_name\":\"Alex Pop\",\"avatar\":{\"kind\":\"preset\",\"id\":\"owl\"},\"updated_at\":\"2026-12-29T00:00:00Z\"}";
      cb(200, (const unsigned char *)ok, strlen(ok), ud);
    }
  }
  return 1;
}
struct cJSON *net_json(const unsigned char *body) { return body ? cJSON_Parse((const char *)body) : NULL; }
void net_json_free(struct cJSON *j) { cJSON_Delete(j); }
const char *i18n_lang(void) { return "en"; }

int main(void) {
  char id[32];
  CHECK(mt_norm_id("demo01", id, sizeof id) && !strcmp(id, "DEMO01"), "profile id uppercased");
  CHECK(mt_norm_id("DeMo-01!", id, sizeof id) && !strcmp(id, "DEMO01"), "non-alnum stripped");
  CHECK(!mt_norm_id("@@@", id, sizeof id), "empty after strip rejected");
  CHECK(mt_lang_match("ro", "ron") && mt_lang_match("rum", "ro") && mt_lang_match("en", "eng"), "ro/ron/rum and en/eng");
  CHECK(!mt_lang_match("ro", "eng"), "different languages do not match");
  char san[80];
  mt_sanitize_source("TorBox 1080p", san, sizeof san); CHECK(!strcmp(san, "TorBox 1080p"), "plain source kept");
  mt_sanitize_source("https://cdn.example/file?token=SECRET", san, sizeof san); CHECK(!strcmp(san, "stream"), "debrid URL stripped");
  mt_sanitize_source("file.mkv?token=abc", san, sizeof san); CHECK(!strchr(san, '?'), "query stripped");

  const char *boot =
    "{\"profile\":{\"user_profile_id\":\"demo1\",\"display_name\":\"Demo\",\"allow_user_plugin_edits\":false},"
    "\"settings\":{\"interface_language\":\"ro\",\"preferred_subtitle_languages\":[\"ron\",\"eng\"],"
    "\"only_preferred_subtitles\":true,\"continuous_subtitle_autosync\":true,\"default_audio_language\":\"ron\","
    "\"subtitles_size\":130,\"subtitles_offset\":10,\"subtitles_text_color\":\"#FFFFFF\",\"subtitles_bold\":true,"
    "\"subtitles_outline_color\":\"#000000\",\"subtitles_background_enabled\":true,\"subtitles_background_style\":\"semi-transparent\","
    "\"subtitles_background_opacity\":60},"
    "\"plugins\":["
    "{\"manifest_url\":\"https://v3-cinemeta.strem.io/manifest.json\",\"name\":\"Cinemeta\",\"enabled\":true,\"sort_order\":0,\"manifest\":{\"name\":\"Cinemeta\",\"id\":\"cinemeta\"}},"
    "{\"manifest_url\":\"https://example.test/torbox-fallback/manifest.json\",\"name\":\"torbox-fallback\",\"enabled\":true,\"sort_order\":9,\"manifest\":{\"name\":\"torbox-fallback\",\"id\":\"torbox-fallback\"}},"
    "{\"manifest_url\":\"https://example.test/off/manifest.json\",\"name\":\"Off\",\"enabled\":false,\"sort_order\":1}"
    "],"
    "\"history\":[{\"item_id\":\"tt0111161\",\"item_type\":\"movie\",\"name\":\"Demo Film\",\"watch_status\":\"in_progress\",\"time_offset\":120000,\"duration\":8000000,\"times_watched\":0,\"video_id\":\"tt0111161\"}]"
    "}";
  cJSON *j = cJSON_Parse(boot);
  CHECK(j && mt_apply_bootstrap(j), "bootstrap applied");
  CHECK(!strcmp(store_get("uiLang", ""), "ro"), "interface language");
  CHECK(!strcmp(store_get("prefSub1", ""), "ron") && !strcmp(store_get("prefSub2", ""), "eng"), "preferred subtitle languages");
  CHECK(!strcmp(store_get("prefSubOnly", ""), "true") && !strcmp(store_get("subsContSync", ""), "true"), "subtitle flags");
  CHECK(!strcmp(store_get("subsBold", ""), "true") && !strcmp(store_get("subsColor", ""), "#FFFFFF"), "subtitle appearance");
  CHECK(!strcmp(store_get("mtAllowPluginEdits", ""), "false") && !mt_allow_plugin_edits(), "plugin edits locked");
  CHECK(!strcmp(mt_display_name(), "Demo") && !strcmp(mt_profile_id(), "DEMO1"), "bootstrap display name and id");
  cJSON *ads = store_node("addons");
  CHECK(ads && cJSON_GetArraySize(ads) == 2, "enabled plugins loaded, disabled skipped");
  int sawTor = 0; const cJSON *a; if (ads) cJSON_ArrayForEach(a, ads) if (strstr(js_check(a), "torbox-fallback")) sawTor = 1;
  CHECK(sawTor, "torbox-fallback kept");
  cJSON *lib = store_node("lib"); cJSON *it = lib ? cJSON_GetObjectItemCaseSensitive(lib, "tt0111161") : NULL;
  CHECK(it && cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(it, "state"), "timeOffset")->valuedouble == 120000, "history seeded Continue Watching");
  cJSON_Delete(j);

  const char *cin =
    "{\"title\":\"În cinema\",\"metas\":["
    "{\"id\":\"tt37281055\",\"type\":\"movie\",\"name\":\"Buddy\",\"digital_status\":\"released\",\"digital_release_date\":\"2026-10-13\"},"
    "{\"id\":\"tt38785098\",\"type\":\"movie\",\"name\":\"Diary\",\"digitalStatus\":\"announced\",\"digitalReleaseDate\":\"2027-07-02\"},"
    "{\"id\":\"tt21357150\",\"type\":\"movie\",\"name\":\"Doomsday\",\"digital_status\":\"unknown\"}"
    "]}";
  cJSON *cj = cJSON_Parse(cin); ItemList list; memset(&list, 0, sizeof list);
  CHECK(mt_parse_cinema(cj, &list) == 3 && !strcmp(list.items[0].id, "tt37281055"), "in-cinema catalog parsed");
  free(list.items); cJSON_Delete(cj);
  char lab[160];
  CHECK(mt_cinema_label("tt37281055", 1, lab, sizeof lab) && !strcmp(lab, "În cinematografe · disponibil digital din 13 oct. 2026"), "RO released label");
  CHECK(mt_cinema_label("tt38785098", 1, lab, sizeof lab) && !strcmp(lab, "În cinematografe · lansare digitală pe 2 iul. 2027"), "RO announced label");
  CHECK(mt_cinema_label("tt21357150", 1, lab, sizeof lab) && !strcmp(lab, "În cinematografe · lansare digitală neanunțată"), "RO unknown label");
  CHECK(mt_cinema_label("tt37281055", 0, lab, sizeof lab) && strstr(lab, "13 Oct 2026"), "EN released label");
  CHECK(!strstr(lab, "fără") && !strstr(lab, "Fără") && !strstr(lab, "No Digital"), "never the old digital-release phrase");
  mt_cinema_lookup("tt0111161");
  CHECK(!mt_cinema_label("tt0111161", 1, lab, sizeof lab), "404 hides the cinema label");
  CHECK(mt_cinema_label("tt37281055", 1, lab, sizeof lab), "released label stays after later lookups");

  char nm[96];
  CHECK(mt_name_ok("  Alex  ", nm, sizeof nm) && !strcmp(nm, "Alex"), "display name trimmed");
  CHECK(!mt_name_ok("   ", nm, sizeof nm), "blank display name rejected");
  CHECK(!mt_name_ok("123456789012345678901234567890123", nm, sizeof nm), "display name over 32 rejected");
  CHECK(mt_name_ok("12345678901234567890123456789012", nm, sizeof nm) && !strcmp(nm, "12345678901234567890123456789012"), "display name of 32 kept");
  CHECK(mt_preset_count() == 12 && mt_preset_kind("fox") == 4 && mt_preset_kind("robot") == 15, "twelve drawn presets");
  CHECK(mt_preset_kind("origin-new") < 0 && !mt_preset_known("origin-new"), "unknown preset id accepted as unknown");

  const char *bootAv =
    "{\"profile\":{\"user_profile_id\":\"demo1\",\"display_name\":\"Demo\",\"avatar\":{\"kind\":\"preset\",\"id\":\"fox\"}}}";
  cJSON *ja = cJSON_Parse(bootAv); CHECK(ja && mt_apply_bootstrap(ja), "bootstrap with avatar");
  CHECK(mt_avatar_kind() == MT_AV_PRESET && !strcmp(mt_avatar_id(), "fox"), "preset avatar from bootstrap");
  cJSON_Delete(ja);
  const char *bootImg =
    "{\"profile\":{\"user_profile_id\":\"demo1\",\"display_name\":\"Demo\",\"avatar\":{\"kind\":\"image\",\"data_url\":\"data:image/png;base64,AAAA\"}}}";
  cJSON *ji = cJSON_Parse(bootImg); CHECK(ji && mt_apply_bootstrap(ji), "bootstrap with image avatar");
  CHECK(mt_avatar_kind() == MT_AV_IMAGE && strstr(mt_avatar_data_url(), "data:image/png"), "image avatar from phone");
  cJSON_Delete(ji);

  patchOk = 0; mt_patch_name("  Alex Pop  ", on_patch_test, NULL);
  CHECK(patchOk && strstr(lastPatchUrl, "/api/v1/profiles/DEMO1") && strstr(lastPatchBody, "\"display_name\":\"Alex Pop\""), "PATCH display_name");
  CHECK(strstr(lastHdr, "X-MovieTime-Profile: DEMO1"), "PATCH sends profile header");
  patchOk = 0; mt_patch_rating_sources("imdb,letterboxd", on_patch_test, NULL);
  CHECK(patchOk && strstr(lastPatchBody, "\"rating_sources\"") && strstr(lastPatchBody, "letterboxd"), "PATCH rating_sources");
  CHECK(!strcmp(mt_display_name(), "Alex Pop"), "PATCH updates display name");
  patchOk = 0; mt_patch_avatar_preset("owl", on_patch_test, NULL);
  CHECK(patchOk && strstr(lastPatchBody, "\"kind\":\"preset\"") && strstr(lastPatchBody, "\"id\":\"owl\""), "PATCH preset avatar");
  CHECK(mt_avatar_kind() == MT_AV_PRESET && !strcmp(mt_avatar_id(), "owl"), "preset avatar applied");
  patchOk = 0; mt_patch_avatar_clear(on_patch_test, NULL);
  CHECK(patchOk && strstr(lastPatchBody, "\"avatar\":null"), "PATCH avatar null");
  CHECK(mt_avatar_kind() == MT_AV_NONE, "avatar cleared");

  CHECK(!mt_missing_remembered("tt0111161"), "title not remembered yet");
  mt_missing_remember("tt0111161"); CHECK(mt_missing_remembered("tt0111161"), "Da, continua remembers the title");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all ok\n"); return 0;
}
