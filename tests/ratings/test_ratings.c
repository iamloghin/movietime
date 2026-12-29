/* Ratings parse, format, poster hosts, and profile source lists. Secrets presence parsing. */
#include "core/ratings.h"
#include "core/secrets.h"
#include "core/movietime_json.h"
#include "core/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
static void ok(int cond, const char *msg) {
  if (!cond) { fprintf(stderr, "FAIL %s\n", msg); fails++; }
  else printf("ok %s\n", msg);
}

/* ratings.c and secrets.c call these; the unit test never fetches. */
const char *store_get(const char *k, const char *def) { (void)k; return def; }
void store_set(const char *k, const char *v) { (void)k; (void)v; }
void store_flush(void) {}
unsigned char *cache_read(const char *key, long maxAge, size_t *len) { (void)key; (void)maxAge; if (len) *len = 0; return NULL; }
void cache_write(const char *key, const unsigned char *data, size_t len) { (void)key; (void)data; (void)len; }
int mt_active(void) { return 0; }
const char *mt_profile_id(void) { return ""; }
const char *mt_base_url(void) { return "https://movietime-sync.vercel.app"; }
void mt_set_rating_sources(const char *csv, void *cb, void *ud) { (void)csv; (void)cb; (void)ud; }
double app_now(void) { return 1; }
int sb_is_imdb(const char *id) { return id && id[0] == 't' && id[1] == 't'; }
unsigned net_get_hdr(const char *url, const char *hdr, void *cb, void *ud) { (void)url; (void)hdr; (void)cb; (void)ud; return 0; }
unsigned net_get_timeout(const char *url, int ms, void *cb, void *ud) { (void)url; (void)ms; (void)cb; (void)ud; return 0; }
unsigned net_get(const char *url, void *cb, void *ud) { (void)url; (void)cb; (void)ud; return 0; }
unsigned net_send(const char *method, const char *url, const char *headers, const void *body, size_t len, int timeoutMs, void *cb, void *ud) {
  (void)method; (void)url; (void)headers; (void)body; (void)len; (void)timeoutMs; (void)cb; (void)ud; return 0;
}

int main(void) {
  const char *json =
    "{\"items\":[{\"id\":\"tt0111161\",\"ratings\":["
    "{\"source\":\"imdb\",\"value\":9.3,\"scale\":10,\"votes\":3000000},"
    "{\"source\":\"tomatoes\",\"value\":89,\"scale\":100},"
    "{\"source\":\"letterboxd\",\"value\":4.6,\"scale\":5},"
    "{\"source\":\"rogerebert\",\"value\":3.5,\"scale\":4},"
    "{\"source\":\"trakt\",\"value\":91,\"scale\":100},"
    "{\"source\":\"unknown\",\"value\":1,\"scale\":10}"
    "],\"updated_at\":\"2026-12-29T12:02:58.473Z\"}]}";
  RtItem it[2];
  int n = ratings_parse(json, it, 2);
  ok(n == 1, "one title parsed");
  ok(!strcmp(it[0].id, "tt0111161"), "imdb id kept");
  ok(it[0].n == 5, "unknown source dropped");
  const RtScore *imdb = ratings_score(&it[0], "imdb");
  const RtScore *lb = ratings_score(&it[0], "letterboxd");
  const RtScore *rt = ratings_score(&it[0], "tomatoes");
  const RtScore *tr = ratings_score(&it[0], "trakt");
  ok(imdb && imdb->value > 9.2f && imdb->votes == 3000000, "imdb score and votes");
  char buf[16];
  ratings_format(imdb, buf, sizeof buf);
  ok(!strcmp(buf, "9.3"), "imdb formats as 9.3");
  ratings_format(lb, buf, sizeof buf);
  ok(!strcmp(buf, "4.6"), "letterboxd keeps its 5-point score");
  ratings_format(rt, buf, sizeof buf);
  ok(!strcmp(buf, "89%"), "tomatoes formats as a percent");
  ratings_format(tr, buf, sizeof buf);
  ok(!strcmp(buf, "91%"), "trakt percent scale formats as a percent");

  ok(ratings_rated_poster("https://api.ratingposterdb.com/x/imdb/poster-default/tt0111161.jpg"), "ratingposterdb host");
  ok(ratings_rated_poster("https://images.top-posters.com/poster/tt0111161.jpg"), "top-posters host");
  ok(!ratings_rated_poster("https://images.metahub.space/poster/small/tt0111161/img"), "clean metahub poster");

  ratings_pref_apply("letterboxd,imdb,nope,imdb");
  ok(ratings_pref_count() == 2, "unknown and duplicate sources dropped");
  ok(!strcmp(ratings_pref_at(0), "letterboxd") && !strcmp(ratings_pref_at(1), "imdb"), "saved order kept");
  ratings_pref_apply("");
  ok(ratings_pref_count() == 4 && !strcmp(ratings_pref_at(0), "imdb") && !strcmp(ratings_pref_at(3), "letterboxd"), "empty list falls back to the default four");

  const char *boot = "{\"profile\":{\"rating_sources\":[\"tmdb\",\"imdb\"]},\"settings\":{\"rating_sources\":[\"trakt\"]}}";
  cJSON *j = cJSON_Parse(boot);
  char csv[80];
  ok(mt_rating_sources_csv(j, csv, sizeof csv) && !strcmp(csv, "tmdb,imdb"), "profile rating_sources wins");
  cJSON_Delete(j);
  j = cJSON_Parse("{\"settings\":{\"rating_sources\":[\"metacritic\",\"letterboxd\"]}}");
  ok(mt_rating_sources_csv(j, csv, sizeof csv) && !strcmp(csv, "metacritic,letterboxd"), "settings rating_sources used when the profile omits them");
  cJSON_Delete(j);
  cJSON *body = mt_patch_rating_sources_body("imdb,tomatoes");
  char *printed = cJSON_PrintUnformatted(body);
  ok(printed && strstr(printed, "\"rating_sources\"") && strstr(printed, "\"imdb\"") && strstr(printed, "\"tomatoes\""), "patch body is a rating_sources array");
  free(printed);
  cJSON_Delete(body);

  const char *secrets =
    "{\"secrets\":["
    "{\"provider\":\"mdblist\",\"present\":true,\"last4\":\"3com\",\"masked\":\"••••3com\",\"updated_at\":\"2026-12-29T12:02:56.608Z\"},"
    "{\"provider\":\"refract\",\"present\":false,\"last4\":null,\"masked\":null,\"updated_at\":null},"
    "{\"provider\":\"tmdb\",\"present\":true,\"masked\":\"••••ab12\",\"updated_at\":\"2026-12-29T12:00:00.000Z\"}"
    "]}";
  ok(secrets_parse(secrets), "secrets listing parses");
  ok(secrets_present("mdblist") && !strcmp(secrets_last4("mdblist"), "3com"), "mdblist last four");
  ok(!secrets_present("refract") && !secrets_last4("refract")[0], "unset provider stays absent");
  ok(secrets_present("tmdb") && !strcmp(secrets_last4("tmdb"), "ab12"), "masked value yields the last four");
  ok(!secrets_present("rpdb"), "missing provider is absent");
  char plain[] = "secret-value";
  secrets_wipe(plain, sizeof plain);
  ok(plain[0] == 0 && plain[5] == 0, "plaintext wipe clears the buffer");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all passed\n");
  return 0;
}
