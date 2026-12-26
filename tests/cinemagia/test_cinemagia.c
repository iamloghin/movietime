#include "core/cinemagia.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
static void ok(int c, const char *m) { if (!c) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); }

static char *slurp(const char *path) {
  FILE *f = fopen(path, "rb"); if (!f) { fprintf(stderr, "missing %s\n", path); exit(2); }
  fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
  char *b = malloc((size_t)n + 1); fread(b, 1, (size_t)n, f); b[n] = 0; fclose(f); return b;
}

int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : "tests/cinemagia/fixtures";
  char path[512], page[512], dur[16], id[64], best[2048], alt[2048], url[512];
  int sec = 0;

  ok(cine_ro(), "Romanian is active");
  cine_rewrite_url("https://m.cinemagia.ro/filme/x/", url, sizeof url);
  ok(!strcmp(url, "https://www.cinemagia.ro/filme/x/"), "m. rewritten to www.");

  snprintf(url, sizeof url, "%s", "https:\\/\\/www.cinemagia.ro\\/filme\\/clayface-3324047\\/?&q=Clayface");
  cine_unescape_url(url);
  ok(!strcmp(url, "https://www.cinemagia.ro/filme/clayface-3324047/"), "unescape and strip ?&q=");

  ok(cine_year_of("2026") == 2026, "string year");
  ok(cine_year_of("") == 0, "missing year");

  cine_format_dur("02:39", dur, sizeof dur, &sec); ok(!strcmp(dur, "2m39s") && sec == 159, "2m39s");
  cine_format_dur("01:00", dur, sizeof dur, &sec); ok(!strcmp(dur, "1m") && sec == 60, "1m");
  cine_format_dur("00:30", dur, sizeof dur, &sec); ok(!strcmp(dur, "30s") && sec == 30, "30s");

  snprintf(path, sizeof path, "%s/clayface.autocomplete.json", dir);
  char *js = slurp(path);
  ok(cine_parse_autocomplete(js, "Clayface", 2026, "tt1234567", page, sizeof page), "Clayface autocomplete");
  ok(!strcmp(page, "https://www.cinemagia.ro/filme/clayface-3324047/"), "Clayface page url");
  free(js);

  snprintf(path, sizeof path, "%s/dune.autocomplete.json", dir);
  js = slurp(path);
  ok(cine_parse_autocomplete(js, "Dune Part Three", 2026, NULL, page, sizeof page), "Dune autocomplete string year");
  ok(strstr(page, "dune-part-three-3313703") != NULL, "Dune page url");
  free(js);

  CineTrailer list[CINE_MAX];
  snprintf(path, sizeof path, "%s/clayface.movie.html", dir);
  char *html = slurp(path);
  int n = cine_parse_movie(html, "tt1234567", list, CINE_MAX);
  ok(n == 1, "Clayface one trailer");
  ok(n == 1 && !strcmp(list[0].dur, "2m18s"), "Clayface duration 2m18s");
  n = cine_parse_movie(html, "tt9999999", list, CINE_MAX);
  ok(n == 0, "reject different IMDb id");
  n = cine_parse_movie(html, NULL, list, CINE_MAX);
  ok(n == 1, "accept page when no IMDb asked");
  free(html);

  snprintf(path, sizeof path, "%s/dune.movie.html", dir);
  html = slurp(path);
  n = cine_parse_movie(html, NULL, list, CINE_MAX);
  ok(n == 7, "Dune Part Three 7 trailers including hidden");
  ok(n >= 1 && !strcmp(list[0].dur, "2m39s"), "Dune first 2m39s");
  ok(n >= 2 && !strcmp(list[1].dur, "30s"), "Dune second 30s");
  ok(n >= 3 && !strcmp(list[2].dur, "1m"), "Dune third 1m");
  ok(n >= 6 && strstr(list[5].page, "www.cinemagia.ro") != NULL, "hidden m. trailer rewritten");
  free(html);

  snprintf(path, sizeof path, "%s/trailer.page.html", dir);
  html = slurp(path);
  ok(cine_iframe_id(html, id, sizeof id) && !strcmp(id, "1rhacang3m"), "iframe id stripped");
  free(html);

  snprintf(path, sizeof path, "%s/iframe.html", dir);
  html = slurp(path);
  ok(cine_pick_mp4(html, best, sizeof best, alt, sizeof alt), "mp4 found");
  ok(strstr(best, "720p") != NULL, "prefer 720p");
  ok(strstr(alt, "360p") != NULL, "360p fallback");
  free(html);

  /* non-Romanian: cine_list refuses */
  setenv("SB_TEST_LANG", "en", 1);
  ok(!cine_ro(), "English is not Romanian");
  ok(cine_list("Clayface", 2026, NULL, NULL, NULL) == 0, "no prefetch outside Romanian");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all cinemagia tests passed\n");
  return 0;
}
