#include "core/person.h"
#include "core/mtsync.h"
#include "core/net.h"
#include "core/json.h"
#include "core/stremio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int person_id_ok(const char *id) {
  if (!id || !id[0] || strlen(id) > 20) return 0;
  if (id[0] == 'n' && id[1] == 'm') {
    for (const char *p = id + 2; *p; p++) if (*p < '0' || *p > '9') return 0;
    return id[2] != 0;
  }
  for (const char *p = id; *p; p++) if (*p < '0' || *p > '9') return 0;
  return 1;
}

static void take_credits(PersonPage *o, int row, const cJSON *arr) {
  const cJSON *c;
  if (!arr || row < 0 || row >= PERSON_ROWS) return;
  cJSON_ArrayForEach(c, arr) {
    if (o->n[row] >= PERSON_CRED) break;
    const char *id = js_str(c, "imdb_id", js_str(c, "imdb", js_str(c, "id", "")));
    if (!sb_is_imdb(id)) continue;
    PersonCred *d = &o->row[row][o->n[row]++];
    memset(d, 0, sizeof *d);
    snprintf(d->id, sizeof d->id, "%s", id);
    const char *ty = js_str(c, "type", "movie");
    snprintf(d->type, sizeof d->type, "%s", !strcmp(ty, "series") || !strcmp(ty, "tv") ? "series" : "movie");
    snprintf(d->name, sizeof d->name, "%s", js_str(c, "name", js_str(c, "title", "")));
    snprintf(d->poster, sizeof d->poster, "%s", js_str(c, "poster", ""));
    snprintf(d->role, sizeof d->role, "%s", js_str(c, "character", js_str(c, "job", "")));
    d->year = (int)js_num(c, "year", 0);
    d->popularity = (float)js_num(c, "popularity", 0);
    if (!d->poster[0]) snprintf(d->poster, sizeof d->poster, "https://images.metahub.space/poster/small/%s/img", id);
  }
}

int person_parse(const char *json, PersonPage *out) {
  memset(out, 0, sizeof *out);
  if (!json) return 0;
  cJSON *j = cJSON_Parse(json);
  if (!j || !cJSON_IsObject(j)) { cJSON_Delete(j); return 0; }
  const char *id = js_str(j, "id", "");
  if (cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(j, "id"))) {
    static char num[24]; snprintf(num, sizeof num, "%.0f", js_num(j, "id", 0)); id = num;
  }
  snprintf(out->id, sizeof out->id, "%s", id);
  snprintf(out->imdb, sizeof out->imdb, "%s", js_str(j, "imdb_id", ""));
  snprintf(out->name, sizeof out->name, "%s", js_str(j, "name", ""));
  snprintf(out->photo, sizeof out->photo, "%s", js_str(j, "photo", js_str(j, "profile_path", "")));
  snprintf(out->bio, sizeof out->bio, "%s", js_str(j, "biography", ""));
  snprintf(out->birthday, sizeof out->birthday, "%s", js_str(j, "birthday", ""));
  snprintf(out->deathday, sizeof out->deathday, "%s", js_str(j, "deathday", ""));
  snprintf(out->place, sizeof out->place, "%s", js_str(j, "place_of_birth", ""));
  snprintf(out->dept, sizeof out->dept, "%s", js_str(j, "known_for_department", ""));
  const cJSON *cr = js_obj(j, "credits");
  if (cr) {
    take_credits(out, 0, js_arr(cr, "acting"));
    take_credits(out, 1, js_arr(cr, "directing"));
    take_credits(out, 2, js_arr(cr, "writing"));
    take_credits(out, 3, js_arr(cr, "creator"));
    if (!out->n[3]) take_credits(out, 3, js_arr(cr, "creators"));
  }
  out->ok = out->name[0] != 0;
  cJSON_Delete(j);
  return out->ok;
}

static int cred_before(const PersonCred *a, const PersonCred *b) {
  if (a->popularity != b->popularity) return a->popularity > b->popularity;
  if (a->year != b->year) return a->year > b->year;
  return strcmp(a->name, b->name) < 0;
}

int person_flat(const PersonPage *p, PersonCred *out, int max) {
  int n = 0;
  if (!p || !out || max <= 0) return 0;
  for (int row = 0; row < PERSON_ROWS; row++) {
    for (int i = 0; i < p->n[row]; i++) {
      const PersonCred *c = &p->row[row][i];
      int at = -1;
      for (int k = 0; k < n; k++) if (!strcmp(out[k].id, c->id)) { at = k; break; }
      if (at >= 0) { if (c->popularity > out[at].popularity) out[at] = *c; continue; }
      if (n < max) out[n++] = *c;
    }
  }
  for (int i = 1; i < n; i++) {
    PersonCred t = out[i]; int j = i;
    while (j > 0 && cred_before(&t, &out[j - 1])) { out[j] = out[j - 1]; j--; }
    out[j] = t;
  }
  return n;
}

typedef struct { void (*cb)(const PersonPage *, void *); void *ud; char id[24]; } PReq;
static void on_person(int st, const unsigned char *body, size_t len, void *ud) {
  PReq *r = ud; (void)len;
  PersonPage page; memset(&page, 0, sizeof page);
  if (st == 200 && body && person_parse((const char *)body, &page)) {
    if (r->cb) r->cb(&page, r->ud);
  } else {
    page.missing = 1;
    fprintf(stderr, "[person] status %d\n", st);
    if (r->cb) r->cb(&page, r->ud);
  }
  free(r);
}
void person_fetch(const char *id, void (*cb)(const PersonPage *p, void *ud), void *ud) {
  if (!person_id_ok(id) || !mtsync_signed_in()) { PersonPage miss; memset(&miss, 0, sizeof miss); miss.missing = 1; if (cb) cb(&miss, ud); return; }
  char url[420], hdr[120];
  snprintf(url, sizeof url, "%s/api/v1/person/%s", mtsync_sync_url(), id);
  snprintf(hdr, sizeof hdr, "X-MovieTime-Profile: %s", mtsync_profile_id());
  PReq *r = calloc(1, sizeof *r);
  if (!r) { PersonPage miss; memset(&miss, 0, sizeof miss); miss.missing = 1; if (cb) cb(&miss, ud); return; }
  r->cb = cb; r->ud = ud; snprintf(r->id, sizeof r->id, "%s", id);
  if (!net_get_hdr(url, hdr, on_person, r)) { free(r); PersonPage miss; memset(&miss, 0, sizeof miss); miss.missing = 1; if (cb) cb(&miss, ud); }
}
