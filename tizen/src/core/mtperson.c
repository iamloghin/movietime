#include "core/mtperson.h"
#include "core/movietime.h"
#include "core/net.h"
#include "core/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static MtPerson cache[6];
static int cacheN;
static unsigned askGen;

static int who_ok(const char *who) {
  if (!who || !*who) return 0;
  if (!strncmp(who, "nm", 2)) { for (const char *p = who + 2; *p; p++) if (*p < '0' || *p > '9') return 0; return who[2] != 0; }
  for (const char *p = who; *p; p++) if (*p < '0' || *p > '9') return 0;
  return 1;
}

static void copy_cred(MtCredit *out, int *n, const cJSON *arr) {
  *n = 0;
  const cJSON *c;
  cJSON_ArrayForEach(c, arr) {
    if (*n >= MT_CRED_MAX) break;
    const char *id = js_str(c, "imdb_id", js_str(c, "imdbId", ""));
    if (strncmp(id, "tt", 2)) continue;
    MtCredit *o = &out[(*n)++];
    memset(o, 0, sizeof *o);
    snprintf(o->id, sizeof o->id, "%s", id);
    const char *ty = js_str(c, "type", "movie");
    snprintf(o->type, sizeof o->type, "%s", !strcmp(ty, "series") || !strcmp(ty, "tv") ? "series" : "movie");
    snprintf(o->name, sizeof o->name, "%s", js_str(c, "name", js_str(c, "title", "")));
    snprintf(o->poster, sizeof o->poster, "%s", js_str(c, "poster", ""));
    const char *role = js_str(c, "character", js_str(c, "job", ""));
    snprintf(o->role, sizeof o->role, "%s", role);
    o->year = (int)js_num(c, "year", 0);
    o->pop = (float)js_num(c, "popularity", 0);
  }
}

static void fill_person(MtPerson *p, const cJSON *j, const char *who) {
  memset(p, 0, sizeof *p);
  snprintf(p->id, sizeof p->id, "%s", who);
  if (!j) { p->state = 3; return; }
  const cJSON *idv = cJSON_GetObjectItemCaseSensitive(j, "id");
  if (cJSON_IsNumber(idv)) snprintf(p->id, sizeof p->id, "%d", (int)idv->valuedouble);
  else if (cJSON_IsString(idv) && idv->valuestring) snprintf(p->id, sizeof p->id, "%s", idv->valuestring);
  snprintf(p->imdb, sizeof p->imdb, "%s", js_str(j, "imdb_id", js_str(j, "imdbId", "")));
  snprintf(p->name, sizeof p->name, "%s", js_str(j, "name", ""));
  snprintf(p->photo, sizeof p->photo, "%s", js_str(j, "photo", js_str(j, "profile_path", "")));
  snprintf(p->bio, sizeof p->bio, "%s", js_str(j, "biography", ""));
  snprintf(p->birthday, sizeof p->birthday, "%s", js_str(j, "birthday", ""));
  snprintf(p->deathday, sizeof p->deathday, "%s", js_str(j, "deathday", ""));
  snprintf(p->place, sizeof p->place, "%s", js_str(j, "place_of_birth", js_str(j, "placeOfBirth", "")));
  snprintf(p->dept, sizeof p->dept, "%s", js_str(j, "known_for_department", js_str(j, "knownForDepartment", "")));
  const cJSON *cr = js_obj(j, "credits");
  copy_cred(p->acting, &p->nActing, js_arr(cr, "acting"));
  copy_cred(p->directing, &p->nDirecting, js_arr(cr, "directing"));
  copy_cred(p->writing, &p->nWriting, js_arr(cr, "writing"));
  copy_cred(p->creator, &p->nCreator, js_arr(cr, "creator"));
  p->state = p->name[0] || p->nActing || p->nDirecting || p->nWriting || p->nCreator ? 2 : 3;
}

const MtPerson *mt_person_cached(const char *who) {
  if (!who) return NULL;
  for (int i = 0; i < cacheN; i++) if (!strcmp(cache[i].id, who) || (cache[i].imdb[0] && !strcmp(cache[i].imdb, who))) return &cache[i];
  return NULL;
}

typedef struct { unsigned gen; char who[24]; MtPersonCb cb; void *ud; } Ask;

static void on_person(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  Ask *a = ud;
  if (a->gen != askGen) { free(a); return; }
  MtPerson *slot = &cache[cacheN++ % 6];
  cJSON *j = st == 200 && body ? net_json(body) : NULL;
  fill_person(slot, j, a->who);
  if (j) net_json_free(j);
  if (st != 200) slot->state = 3;
  if (a->cb) a->cb(slot, a->ud);
  free(a);
}

void mt_person_ask(const char *who, MtPersonCb cb, void *ud) {
  const MtPerson *hit = mt_person_cached(who);
  if (hit && hit->state >= 2) { if (cb) cb(hit, ud); return; }
  Ask *a = calloc(1, sizeof *a);
  if (!a) { if (cb) cb(NULL, ud); return; }
  a->gen = ++askGen;
  snprintf(a->who, sizeof a->who, "%s", who ? who : "");
  a->cb = cb; a->ud = ud;
  if (!who_ok(who) || !mt_connected()) {
    MtPerson miss; memset(&miss, 0, sizeof miss); miss.state = 3;
    if (cb) cb(&miss, ud);
    free(a);
    return;
  }
  char url[240], hdr[80];
  snprintf(url, sizeof url, MT_BASE "/api/v1/person/%s", who);
  mt_profile_hdr(hdr, sizeof hdr);
  if (hdr[0]) net_get_hdr(url, hdr, on_person, a);
  else net_get(url, on_person, a);
}
