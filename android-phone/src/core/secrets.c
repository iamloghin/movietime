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
static unsigned req;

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

static void on_get(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; (void)ud;
  req = 0; flight = 0; ready = 1;
  if (st == 200 && body && secrets_parse((const char *)body)) { missing = 0; return; }
  missing = 1;
  fprintf(stderr, "[secrets] list status %d\n", st);
}

void secrets_refresh(void) {
  if (!mt_active() || flight) return;
  char url[400];
  mt_api_url(mt_base_url(), mt_profile_id(), "/secrets", url, sizeof url);
  flight = 1;
  req = net_get(url, on_get, NULL);
  if (!req) { flight = 0; ready = 1; missing = 1; }
}
void secrets_tick(void) { (void)req; }
void secrets_forget(void) {
  memset(tab, 0, sizeof tab);
  ready = 0;
  missing = 0;
  flight = 0;
}

typedef struct { SecretsCb cb; void *ud; char provider[16]; int del; } Box;

static void on_mut(int st, const unsigned char *body, size_t len, void *ud) {
  Box *x = ud;
  int ok = st == 200 || st == 204;
  if (ok) {
    int i = prov_at(x->provider);
    if (i >= 0 && x->del) memset(&tab[i], 0, sizeof tab[i]);
    secrets_refresh();
  }
  const char *err = NULL;
  if (!ok) err = st == 404 ? "Keys are not available on this server yet" : st == 0 ? "No connection. Check your internet and try again." : "Could not save the key. Try again.";
  (void)body; (void)len;
  if (x->cb) x->cb(ok, err, x->ud);
  free(x);
}

static int provider_ok(const char *p) { return prov_at(p) >= 0; }

void secrets_put(const char *provider, char *value, SecretsCb cb, void *ud) {
  if (!mt_active() || !provider_ok(provider) || !value || !value[0]) {
    if (value) secrets_wipe(value, strlen(value));
    if (cb) cb(0, "Sign in with a profile to save a key", ud);
    return;
  }
  char url[440];
  char path[48];
  snprintf(path, sizeof path, "/secrets/%s", provider);
  mt_api_url(mt_base_url(), mt_profile_id(), path, url, sizeof url);
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "value", value);
  secrets_wipe(value, strlen(value));
  char *s = cJSON_PrintUnformatted(o);
  /* drop the plaintext from the JSON tree before the request leaves */
  cJSON *v = cJSON_GetObjectItemCaseSensitive(o, "value");
  if (v && v->valuestring) secrets_wipe(v->valuestring, strlen(v->valuestring));
  cJSON_Delete(o);
  if (!s) { if (cb) cb(0, "Could not save the key. Try again.", ud); return; }
  Box *x = calloc(1, sizeof *x);
  if (!x) { secrets_wipe(s, strlen(s)); free(s); if (cb) cb(0, "Could not save the key. Try again.", ud); return; }
  x->cb = cb; x->ud = ud; snprintf(x->provider, sizeof x->provider, "%s", provider);
  net_send("PUT", url, "Content-Type: application/json", s, strlen(s), 15000, on_mut, x);
  secrets_wipe(s, strlen(s));
  free(s);
}

void secrets_remove(const char *provider, SecretsCb cb, void *ud) {
  if (!mt_active() || !provider_ok(provider)) { if (cb) cb(0, "Sign in with a profile to save a key", ud); return; }
  char url[440], path[48];
  snprintf(path, sizeof path, "/secrets/%s", provider);
  mt_api_url(mt_base_url(), mt_profile_id(), path, url, sizeof url);
  Box *x = calloc(1, sizeof *x);
  if (!x) { if (cb) cb(0, "Could not save the key. Try again.", ud); return; }
  x->cb = cb; x->ud = ud; x->del = 1; snprintf(x->provider, sizeof x->provider, "%s", provider);
  net_send("DELETE", url, NULL, "", 0, 15000, on_mut, x);
}
