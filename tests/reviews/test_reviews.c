#include "core/reviews_parse.h"
#include <stdio.h>
#include <string.h>
static int fails;
static void ok(int c, const char *m) { if (!c) { fprintf(stderr, "FAIL %s\n", m); fails++; } }
int main(void) {
  const char *js =
    "{\"id\":\"tt1\",\"type\":\"series\",\"tmdb\":{\"available\":true,\"reviews\":["
    "{\"author\":\"ada\",\"content\":\"A careful review.\",\"rating\":8,\"date\":\"2026-12-01T00:00:00Z\"}]},"
    "\"trakt\":{\"available\":true,\"ratings\":{\"rating\":8.8,\"votes\":1871,\"distribution\":{\"1\":46,\"10\":1075}},"
    "\"comments\":[{\"author\":\"bob\",\"content\":\"Loved it.\",\"rating\":9,\"likes\":4,\"spoiler\":true,\"date\":\"2026-12-02T00:00:00Z\"}]}}";
  RpPack p; ok(reviews_parse_backend(js, strlen(js), &p), "parse");
  ok(p.trakt && p.votes == 1871 && p.rating > 8.7f && p.rating < 8.9f, "trakt rating");
  ok(p.hasDist && p.dist[0] == 46 && p.dist[9] == 1075, "distribution");
  ok(p.nc == 2, "two comments");
  ok(!strcmp(p.c[0].from, "Trakt") && !strcmp(p.c[0].user, "bob") && p.c[0].spoiler && p.c[0].score == 9 && p.c[0].likes == 4, "trakt comment");
  ok(!strcmp(p.c[1].from, "TMDB") && !strcmp(p.c[1].user, "ada") && p.c[1].score == 8, "tmdb review");
  ok(!reviews_parse_backend("nope", 4, &p), "bad json");
  if (fails) return 1; puts("reviews ok"); return 0;
}
