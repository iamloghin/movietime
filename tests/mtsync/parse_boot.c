/* Parse a bootstrap JSON file and print profile / settings / plugin names only. */
#include "core/mtsync.h"
#include "core/json.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *store_get(const char *k, const char *d) { (void)k; return d; }
void store_set(const char *k, const char *v) { (void)k; (void)v; }
void store_set_node(const char *k, cJSON *n) { (void)k; cJSON_Delete(n); }
cJSON *store_node(const char *k) { (void)k; return NULL; }
void store_flush(void) {}
void store_remove(const char *k) { (void)k; }
const char *plat_asset_dir(void) { return "."; }
const char *plat_data_dir(void) { return "/tmp"; }
const char *plat_device_name(void) { return "test"; }
const char *plat_device_model(void) { return "test"; }
int i18n_init(const char *a, const char *l) { (void)a; (void)l; return 1; }
void profiles_account_enter(const char *a) { (void)a; }
void profiles_set_ask_at_start(int on) { (void)on; }
void lib_invalidate(void) {}
void sb_addons_replaced(void) {}
void sb_forget_local(void) {}
void sb_meta_system_sync(void) {}
void ratings_pref_apply(const char *csv) { (void)csv; }
const char *prefsubs_at(int i) { (void)i; return ""; }
int prefsubs_only(void) { return 0; }
int contsync_enabled(void) { return 0; }
void contsync_set(int on) { (void)on; }
const char *update_current(void) { return "1.2.1"; }
unsigned net_get(const char *u, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) { (void)u; (void)cb; (void)ud; return 1; }
unsigned net_send(const char *m, const char *u, const char *h, const void *b, size_t n, int t, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) { (void)m; (void)u; (void)h; (void)b; (void)n; (void)t; (void)cb; (void)ud; return 1; }
unsigned net_post_json(const char *u, const char *j, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) { (void)u; (void)j; (void)cb; (void)ud; return 1; }
cJSON *net_json(const unsigned char *b) { return b ? cJSON_Parse((const char *)b) : NULL; }
void net_json_free(cJSON *j) { cJSON_Delete(j); }
unsigned char *cache_read(const char *k, long age, size_t *n) { (void)k; (void)age; if (n) *n = 0; return NULL; }
void cache_write(const char *k, const unsigned char *d, size_t n) { (void)k; (void)d; (void)n; }

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage: parse_boot <bootstrap.json>\n"); return 2; }
  FILE *f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 1; }
  fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
  if (n <= 0) { fprintf(stderr, "empty bootstrap\n"); fclose(f); return 1; }
  char *b = malloc((size_t)n + 1); if (!b) return 1;
  if (fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return 1; }
  b[n] = 0; fclose(f);
  printf("bytes %ld\n", n);
  cJSON *j = cJSON_Parse(b);
  cJSON *plugins = NULL, *history = NULL;
  int ok = mtsync_parse_bootstrap(j, &plugins, &history);
  const cJSON *p = j ? js_obj(j, "profile") : NULL;
  const cJSON *st = j ? js_obj(j, "settings") : NULL;
  const char *id = p ? js_str(p, "user_profile_id", js_str(p, "userProfileId", "")) : "";
  const char *dn = p ? js_str(p, "display_name", js_str(p, "displayName", "")) : "";
  printf("parse %s\n", ok ? "ok" : "FAIL");
  printf("profile_id %s\n", id);
  printf("display_name %s\n", dn);
  printf("settings %s\n", st ? "yes" : "no");
  printf("plugins %d\n", plugins ? cJSON_GetArraySize(plugins) : 0);
  printf("history %d\n", history ? cJSON_GetArraySize(history) : 0);
  if (plugins) {
    cJSON *addons = mtsync_plugins_to_addons(plugins);
    printf("addons %d\n", cJSON_GetArraySize(addons));
    for (int i = 0; i < cJSON_GetArraySize(plugins); i++) {
      const cJSON *pl = cJSON_GetArrayItem(plugins, i);
      printf("plugin %d name %s\n", i, js_str(pl, "name", "?"));
    }
    cJSON_Delete(addons);
  }
  int good = ok && id[0] && st && plugins && cJSON_GetArraySize(plugins) == 5;
  cJSON_Delete(j); cJSON_Delete(plugins); cJSON_Delete(history); free(b);
  return good ? 0 : 3;
}
