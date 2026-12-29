#include "core/ratings.h"
#include "core/person.h"
#include "core/reviews_parse.h"
#include "core/store.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int fails;
#define CHECK(c, m) do { if (!(c)) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); } while (0)

static char kv[32][2][256]; static int nk;
static int fk(const char *k) { for (int i = 0; i < nk; i++) if (!strcmp(kv[i][0], k)) return i; return -1; }
const char *store_get(const char *k, const char *d) { int i = fk(k); return i < 0 ? d : kv[i][1]; }
void store_set(const char *k, const char *v) { int i = fk(k); if (i < 0) { i = nk++; snprintf(kv[i][0], 256, "%s", k); } snprintf(kv[i][1], 256, "%s", v ? v : ""); }
void store_remove(const char *k) { int i = fk(k); if (i >= 0) kv[i][1][0] = 0; }
void store_flush(void) {}
int mt_connected(void) { return 0; }
const char *mt_profile_id(void) { return ""; }
void mt_patch_rating_sources(const char *csv, void (*cb)(int, const char *, void *), void *ud) { (void)csv; (void)cb; (void)ud; }
unsigned net_get_hdr(const char *url, const char *h, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) { (void)url; (void)h; (void)cb; (void)ud; return 0; }
int sb_is_imdb(const char *id) { return id && id[0] == 't' && id[1] == 't'; }
double app_now(void) { return 10; }
void cache_write(const char *k, const unsigned char *b, size_t n) { (void)k; (void)b; (void)n; }
unsigned char *cache_read(const char *k, long maxAge, size_t *n) { (void)k; (void)maxAge; (void)n; return NULL; }

int main(void) {
  const char *rj =
    "{\"items\":[{\"id\":\"tt0111161\",\"ratings\":["
    "{\"source\":\"imdb\",\"value\":9.3,\"scale\":10,\"votes\":12},"
    "{\"source\":\"tomatoes\",\"value\":91,\"scale\":100},"
    "{\"source\":\"letterboxd\",\"value\":4.4,\"scale\":5}"
    "]}]}";
  RtItem it[4]; memset(it, 0, sizeof it);
  CHECK(ratings_parse(rj, it, 4) == 1 && !strcmp(it[0].id, "tt0111161") && it[0].n == 3, "ratings payload parsed");
  CHECK(ratings_score(&it[0], "imdb") && ratings_score(&it[0], "imdb")->value > 9, "imdb score kept");
  char fmt[16]; ratings_format(ratings_score(&it[0], "tomatoes"), fmt, sizeof fmt);
  CHECK(!strcmp(fmt, "91%"), "percent scale");
  CHECK(ratings_rated_poster("https://api.ratingposterdb.com/x") && ratings_rated_poster("https://top-posters.com/y"), "rated poster hosts");
  CHECK(!ratings_rated_poster("https://images.metahub.space/poster/small/tt0111161/img"), "ordinary poster left alone");

  const char *pj =
    "{\"id\":287,\"imdb_id\":\"nm0000138\",\"name\":\"Actor\",\"photo\":\"https://example.test/p.jpg\","
    "\"biography\":\"Bio\",\"credits\":{\"acting\":[{\"imdb_id\":\"tt0111161\",\"name\":\"Film\",\"type\":\"movie\",\"character\":\"A\"}],"
    "\"directing\":[],\"writing\":[],\"creator\":[]}}";
  PersonPage p; CHECK(person_parse(pj, &p) && !strcmp(p.name, "Actor") && p.nActing == 1 && !strcmp(p.acting[0].it.id, "tt0111161"), "person payload parsed");
  CHECK(person_id_ok("nm0000138") && person_id_ok("287") && !person_id_ok("tt1"), "person ids");
  const char *mj =
    "{\"name\":\"Denis\",\"credits\":{"
    "\"acting\":[{\"imdb_id\":\"tt0111161\",\"name\":\"Acted\",\"type\":\"movie\",\"popularity\":2,\"year\":1994}],"
    "\"directing\":[{\"imdb_id\":\"tt1160419\",\"name\":\"Dune\",\"type\":\"movie\",\"popularity\":9,\"year\":2021},"
    "{\"imdb_id\":\"tt0111161\",\"name\":\"Acted\",\"type\":\"movie\",\"popularity\":2,\"year\":1994}],"
    "\"writing\":[],\"creator\":[]}}";
  PersonPage m; Item titles[8]; memset(titles, 0, sizeof titles);
  CHECK(person_parse(mj, &m) && person_merge(&m, titles, 8) == 2 && !strcmp(titles[0].id, "tt1160419") && !strcmp(titles[1].id, "tt0111161"), "person credits merged and deduped");

  const char *vj =
    "{\"tmdb\":{\"available\":true,\"reviews\":[{\"author\":\"A\",\"content\":\"Good\",\"rating\":8,\"date\":\"2026-01-01\"}]},"
    "\"trakt\":{\"available\":true,\"ratings\":{\"rating\":8.1,\"votes\":20,\"distribution\":{\"1\":1,\"10\":9}},"
    "\"comments\":[{\"author\":\"B\",\"content\":\"Nice\",\"rating\":7,\"likes\":2,\"spoiler\":true,\"date\":\"2026-01-02\"}]}}";
  RpPack pk; CHECK(reviews_parse_backend(vj, strlen(vj), &pk) && pk.trakt && pk.votes == 20 && pk.hasDist && pk.nc == 2, "reviews payload parsed");
  CHECK(pk.c[0].spoiler && !strcmp(pk.c[0].from, "Trakt"), "trakt comment spoiler");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all ok\n"); return 0;
}
