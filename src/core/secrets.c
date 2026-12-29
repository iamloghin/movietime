#include "core/secrets.h"
#include "core/movietime.h"
#include "core/movietime_json.h"
#include "core/net.h"
#include "core/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const PROV[] = { "mdblist", "refract", "trakt", "tmdb", "rpdb", NULL };
static const char *const LABEL[] = { "MDBList", "Refract", "Trakt", "TMDB", "RPDB", NULL };

typedef struct { int present; char last4[8]; char updated[40]; } Sec;
static Sec tab[5];
static int ready, missing, flight;

void secrets_wipe(char *s, size_t n) {
  if (!s || !n) return;
  volatile char *p = s;
  while (n--) *p++ = 0;
}

int secrets_provider_count(void) { return 5; }
const char *secrets_provider_id(int i) { return i >= 0 && i < 5 ? PROV[i] : ""; }
const char *secrets_provider_label(int i) { return i >= 0 && i < 5 ? LABEL[i] : ""; }
static int prov_at(const char *p) {
  if (!p) return -1;
  for (int i = 0; i < 5; i++) if (!strcmp(PROV[i], p)) return i;
  return -1;
}
int secrets_ready(void) { return ready; }
int secrets_unavailable(void) { return missing; }
int secrets_present(const char *provider) { int i = prov_at(provider); return i >= 0 && tab[i].present; }
const char *secrets_last4(const char *provider) { int i = prov_at(provider); return i >= 0 ? tab[i].last4 : ""; }
const char *secrets_updated(const char *provider) { int i = prov_at(provider); return i >= 0 ? tab[i].updated : ""; }

static void take_one(const char *provider, const cJSON *o) {
  int i = prov_at(provider);
  if (i < 0 || !o) return;
  memset(&tab[i], 0, sizeof tab[i]);
  if (cJSON_IsBool(o)) { tab[i].present = cJSON_IsTrue(o); return; }
  if (!cJSON_IsObject(o)) return;
  tab[i].present = js_bool(o, "present", js_bool(o, "set", js_bool(o, "has", 0)));
  const char *l4 = js_str(o, "last4", js_str(o, "last_4", js_str(o, "masked", "")));
  if (l4 && l4[0]) {
    size_t n = strlen(l4);
    const char *tail = n > 4 ? l4 + n - 4 : l4;
    snprintf(tab[i].last4, sizeof tab[i].last4, "%s", tail);
    tab[i].present = 1;
  }
  snprintf(tab[i].updated, sizeof tab[i].updated, "%s", js_str(o, "updated_at", js_str(o, "updatedAt", "")));
  if (tab[i].updated[0]) tab[i].present = 1;
}

int secrets_parse(const char *json) {
  if (!json) return 0;
  cJSON *j = cJSON_Parse(json);
  if (!j) return 0;
  memset(tab, 0, sizeof tab);
  const cJSON *arr = js_arr(j, "secrets");
  if (!arr) arr = js_arr(j, "items");
  if (!arr && cJSON_IsArray(j)) arr = j;
  if (arr) {
    const cJSON *it;
    cJSON_ArrayForEach(it, arr) {
      const char *p = js_str(it, "provider", js_str(it, "id", js_str(it, "name", "")));
      take_one(p, it);
    }
  } else if (cJSON_IsObject(j)) {
    const cJSON *wrap = js_obj(j, "secrets");
    const cJSON *src = wrap ? wrap : j;
    for (int i = 0; i < 5; i++) {
      const cJSON *o = cJSON_GetObjectItemCaseSensitive(src, PROV[i]);
      if (o) take_one(PROV[i], o);
    }
  }
  cJSON_Delete(j);
  return 1;
}

void secrets_refresh(void) {
  /* Keys are admin-only. The app never calls /secrets. */
  ready = 1;
  missing = 1;
}
void secrets_tick(void) {}
void secrets_forget(void) {
  memset(tab, 0, sizeof tab);
  ready = 0;
  missing = 0;
  flight = 0;
}

void secrets_put(const char *provider, char *value, SecretsCb cb, void *ud) {
  (void)provider;
  if (value) secrets_wipe(value, strlen(value));
  if (cb) cb(0, "Keys are managed by the administrator", ud);
}

void secrets_remove(const char *provider, SecretsCb cb, void *ud) {
  (void)provider;
  if (cb) cb(0, "Keys are managed by the administrator", ud);
}
