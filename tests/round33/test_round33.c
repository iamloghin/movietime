/* Ratings, reviews, person and release-tag parsers. Mocked JSON only. */
#include <stdio.h>
#include <string.h>
#include "core/ratings.h"
#include "core/reviews_parse.h"
#include "core/person.h"

static int fails;
static void ok(int c, const char *m) { if (!c) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); }

static int rel_parts(const char *s, int *y, int *m, int *d, int *n) {
  if (!s || !*s) return 0; if (*s == 'v' || *s == 'V') s++;
  return sscanf(s, "%d.%d.%d-%d", y, m, d, n) == 4;
}
static int ver_cmp(const char *a, const char *b) {
  int ay = 0, am = 0, ad = 0, an = 0, by = 0, bm = 0, bd = 0, bn = 0;
  if (!rel_parts(a, &ay, &am, &ad, &an) || !rel_parts(b, &by, &bm, &bd, &bn)) return 0;
  if (ay != by) return ay > by ? 1 : -1;
  if (am != bm) return am > bm ? 1 : -1;
  if (ad != bd) return ad > bd ? 1 : -1;
  if (an != bn) return an > bn ? 1 : -1;
  return 0;
}

int main(void) {
  RtItem items[4];
  const char *rj = "{\"items\":[{\"id\":\"tt0111161\",\"ratings\":[{\"source\":\"imdb\",\"value\":9.3,\"scale\":10,\"votes\":12},{\"source\":\"letterboxd\",\"value\":4.5,\"scale\":5}]}]}";
  int n = ratings_parse(rj, items, 4);
  ok(n == 1 && !strcmp(items[0].id, "tt0111161") && items[0].n == 2, "ratings payload parses");
  ok(ratings_rated_poster("https://api.ratingposterdb.com/x.jpg") && ratings_rated_poster("https://top-posters.com/a.jpg"), "rated poster hosts are recognised");
  ok(!ratings_rated_poster("https://images.metahub.space/poster/small/tt0111161/img"), "metahub poster is left alone");

  RpPack pack;
  const char *vj = "{\"tmdb\":{\"reviews\":[{\"author\":\"Ada\",\"content\":\"Good film\",\"rating\":8,\"date\":\"2024-01-01\"}]},"
    "\"trakt\":{\"ratings\":{\"rating\":8.2,\"votes\":40,\"distribution\":{\"1\":1,\"10\":9}},"
    "\"comments\":[{\"author\":\"Bo\",\"content\":\"Watch it\",\"rating\":9,\"likes\":3,\"spoiler\":true,\"date\":\"2024-02-02\"}]}}";
  ok(reviews_parse_backend(vj, strlen(vj), &pack) && pack.trakt && pack.votes == 40 && pack.hasDist && pack.nc == 2, "reviews payload parses");
  ok(pack.c[0].spoiler == 1 && !strcmp(pack.c[1].from, "TMDB"), "spoiler flag and TMDB review kept");

  PersonPage page;
  const char *pj = "{\"id\":42,\"imdb_id\":\"nm0000138\",\"name\":\"Actor\",\"photo\":\"https://example.test/p.jpg\",\"biography\":\"Bio\","
    "\"credits\":{\"acting\":[{\"imdb_id\":\"tt0111161\",\"type\":\"movie\",\"name\":\"Film\",\"year\":1994,\"character\":\"Red\"}],"
    "\"directing\":[],\"writing\":[{\"imdb_id\":\"tt0068646\",\"type\":\"movie\",\"name\":\"Other\",\"year\":1972,\"job\":\"Writer\"}],\"creator\":[]}}";
  ok(person_parse(pj, &page) && !strcmp(page.name, "Actor") && page.n[0] == 1 && page.n[2] == 1 && page.n[1] == 0, "person payload parses credit rows");
  { PersonCred flat[8]; int nf = person_flat(&page, flat, 8);
    ok(nf == 2 && !strcmp(flat[0].id, "tt0111161") && !strcmp(flat[1].id, "tt0068646"), "person credits merge into one list"); }
  { const char *dup = "{\"id\":7,\"name\":\"Both\",\"credits\":{\"acting\":[{\"imdb_id\":\"tt0111161\",\"type\":\"movie\",\"name\":\"Film\",\"year\":1994,\"popularity\":2}],"
      "\"directing\":[{\"imdb_id\":\"tt0111161\",\"type\":\"movie\",\"name\":\"Film\",\"year\":1994,\"popularity\":9},{\"imdb_id\":\"tt0068646\",\"type\":\"movie\",\"name\":\"Other\",\"year\":1972,\"popularity\":4}],\"writing\":[],\"creator\":[]}}";
    PersonCred flat[8]; ok(person_parse(dup, &page), "duplicate credit payload parses");
    int nf = person_flat(&page, flat, 8);
    ok(nf == 2 && !strcmp(flat[0].id, "tt0111161") && flat[0].popularity == 9 && !strcmp(flat[1].id, "tt0068646"), "merged credits drop the repeated title"); }
  ok(person_id_ok("nm0000138") && person_id_ok("42") && !person_id_ok("tt0111161"), "person ids are nm or digits");

  ok(ver_cmp("v2026.12.29-3", "v2026.12.29-2") > 0, "later release number is newer");
  ok(ver_cmp("v2026.12.30-1", "v2026.12.29-9") > 0, "later date is newer");
  ok(ver_cmp("v2026.12.29-2", "v2026.12.29-2") == 0, "same release is not newer");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all round33 tests passed\n");
  return 0;
}
