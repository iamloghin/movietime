#include "core/person.h"
#include "core/json.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

int person_id_ok(const char *id) {
  if (!id || !id[0] || strlen(id) >= 24) return 0;
  if (id[0] == 'n' && id[1] == 'm') {
    if (!id[2]) return 0;
    for (const char *p = id + 2; *p; p++) if (*p < '0' || *p > '9') return 0;
    return 1;
  }
  for (const char *p = id; *p; p++) if (*p < '0' || *p > '9') return 0;
  return id[0] != 0;
}

static void copy(char *d, size_t cap, const char *s) {
  if (!cap) return;
  if (!s) { d[0] = 0; return; }
  size_t n = strlen(s); if (n >= cap) n = cap - 1;
  memcpy(d, s, n); d[n] = 0;
}

static int take_credits(const cJSON *arr, PersonCredit *out, int max) {
  int n = 0;
  const cJSON *c;
  if (!arr) return 0;
  cJSON_ArrayForEach(c, arr) {
    if (n >= max) break;
    const char *id = js_str(c, "imdb_id", js_str(c, "imdbId", js_str(c, "id", "")));
    if (!id[0] || id[0] != 't' || id[1] != 't') continue;
    PersonCredit *d = &out[n];
    memset(d, 0, sizeof *d);
    copy(d->it.id, sizeof d->it.id, id);
    const char *ty = js_str(c, "type", "movie");
    copy(d->it.type, sizeof d->it.type, !strcmp(ty, "series") || !strcmp(ty, "tv") || !strcmp(ty, "show") ? "series" : "movie");
    copy(d->it.name, sizeof d->it.name, js_str(c, "name", js_str(c, "title", "")));
    copy(d->it.poster, sizeof d->it.poster, js_str(c, "poster", ""));
    if (!d->it.poster[0]) snprintf(d->it.poster, sizeof d->it.poster, "https://images.metahub.space/poster/small/%s/img", id);
    int year = (int)js_numstr(c, "year", 0);
    d->year = year;
    d->popularity = js_numstr(c, "popularity", 0);
    if (year > 0) snprintf(d->it.metaLine, sizeof d->it.metaLine, "%d", year);
    copy(d->character, sizeof d->character, js_str(c, "character", ""));
    copy(d->job, sizeof d->job, js_str(c, "job", ""));
    if (!d->it.name[0]) continue;
    n++;
  }
  return n;
}

int person_parse(const char *json, PersonPage *out) {
  if (!out) return 0;
  memset(out, 0, sizeof *out);
  if (!json) return 0;
  cJSON *j = cJSON_Parse(json);
  if (!j || !cJSON_IsObject(j)) { cJSON_Delete(j); return 0; }
  const cJSON *p = js_obj(j, "person"); if (!p) p = j;
  if (cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(p, "id")))
    snprintf(out->id, sizeof out->id, "%d", (int)js_num(p, "id", 0));
  else copy(out->id, sizeof out->id, js_str(p, "id", ""));
  copy(out->imdb, sizeof out->imdb, js_str(p, "imdb_id", js_str(p, "imdbId", "")));
  copy(out->name, sizeof out->name, js_str(p, "name", ""));
  copy(out->photo, sizeof out->photo, js_str(p, "photo", js_str(p, "profile", "")));
  copy(out->bio, sizeof out->bio, js_str(p, "biography", js_str(p, "bio", "")));
  copy(out->birthday, sizeof out->birthday, js_str(p, "birthday", ""));
  copy(out->deathday, sizeof out->deathday, js_str(p, "deathday", ""));
  copy(out->place, sizeof out->place, js_str(p, "place_of_birth", js_str(p, "placeOfBirth", "")));
  copy(out->dept, sizeof out->dept, js_str(p, "known_for_department", js_str(p, "knownForDepartment", "")));
  const cJSON *cr = js_obj(p, "credits");
  if (cr) {
    out->nActing = take_credits(js_arr(cr, "acting"), out->acting, PERSON_CRED);
    out->nDirecting = take_credits(js_arr(cr, "directing"), out->directing, PERSON_CRED);
    out->nWriting = take_credits(js_arr(cr, "writing"), out->writing, PERSON_CRED);
    out->nCreator = take_credits(js_arr(cr, "creator"), out->creator, PERSON_CRED);
    if (!out->nCreator) out->nCreator = take_credits(js_arr(cr, "creators"), out->creator, PERSON_CRED);
  }
  cJSON_Delete(j);
  return out->name[0] || out->id[0] || out->imdb[0];
}

static int cred_before(const PersonCredit *a, const PersonCredit *b) {
  if (a->popularity != b->popularity) return a->popularity > b->popularity;
  if (a->year != b->year) return a->year > b->year;
  return strcmp(a->it.name, b->it.name) < 0;
}

int person_merge(const PersonPage *p, Item *out, int max) {
  if (!p || !out || max < 1) return 0;
  PersonCredit *all = calloc(PERSON_CRED * 4, sizeof *all);
  if (!all) return 0;
  int n = 0;
  const PersonCredit *src[4] = { p->acting, p->directing, p->writing, p->creator };
  int ns[4] = { p->nActing, p->nDirecting, p->nWriting, p->nCreator };
  for (int s = 0; s < 4; s++) for (int i = 0; i < ns[s] && n < PERSON_CRED * 4; i++) {
    const PersonCredit *c = &src[s][i];
    if (!c->it.id[0]) continue;
    int dup = -1;
    for (int k = 0; k < n; k++) if (!strcmp(all[k].it.id, c->it.id)) { dup = k; break; }
    if (dup >= 0) { if (c->popularity > all[dup].popularity) all[dup].popularity = c->popularity; continue; }
    all[n++] = *c;
  }
  for (int i = 1; i < n; i++) {
    PersonCredit t = all[i]; int j = i;
    while (j > 0 && cred_before(&t, &all[j - 1])) { all[j] = all[j - 1]; j--; }
    all[j] = t;
  }
  if (n > max) n = max;
  for (int i = 0; i < n; i++) out[i] = all[i].it;
  free(all);
  return n;
}
