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
unsigned net_get(const char *url, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) { (void)url; (void)cb; (void)ud; return 1; }
unsigned net_post_json(const char *url, const char *json, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) { (void)url; (void)json; (void)cb; (void)ud; return 1; }
unsigned net_send(const char *method, const char *url, const char *headers, const void *body, size_t len, int timeoutMs, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) {
  (void)method; (void)url; (void)headers; (void)body; (void)len; (void)timeoutMs; (void)cb; (void)ud; return 1; }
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
  cJSON *ads = store_node("addons");
  CHECK(ads && cJSON_GetArraySize(ads) == 2, "enabled plugins loaded, disabled skipped");
  int sawTor = 0; const cJSON *a; if (ads) cJSON_ArrayForEach(a, ads) if (strstr(js_check(a), "torbox-fallback")) sawTor = 1;
  CHECK(sawTor, "torbox-fallback kept");
  cJSON *lib = store_node("lib"); cJSON *it = lib ? cJSON_GetObjectItemCaseSensitive(lib, "tt0111161") : NULL;
  CHECK(it && cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(it, "state"), "timeOffset")->valuedouble == 120000, "history seeded Continue Watching");
  cJSON_Delete(j);

  const char *cin = "{\"title\":\"În cinema\",\"metas\":[{\"id\":\"tt1375666\",\"type\":\"movie\",\"name\":\"Inception\",\"poster\":\"https://example.test/p.jpg\"}]}";
  cJSON *cj = cJSON_Parse(cin); ItemList list; memset(&list, 0, sizeof list);
  CHECK(mt_parse_cinema(cj, &list) == 1 && !strcmp(list.items[0].id, "tt1375666"), "in-cinema catalog parsed");
  free(list.items); cJSON_Delete(cj);
  CHECK(!mt_missing_remembered("tt0111161"), "title not remembered yet");
  mt_missing_remember("tt0111161"); CHECK(mt_missing_remembered("tt0111161"), "Da, continua remembers the title");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all ok\n"); return 0;
}
