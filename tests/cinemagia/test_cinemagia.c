#include "core/cinemagia.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c, m) do { if (!(c)) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); } while (0)

static char *slurp(const char *p) {
  FILE *f = fopen(p, "rb"); if (!f) { fprintf(stderr, "missing %s\n", p); exit(2); }
  fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
  char *b = malloc((size_t)n + 1); fread(b, 1, (size_t)n, f); b[n] = 0; fclose(f); return b;
}

int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : "tests/cinemagia/fixtures";
  char path[512];
  char fmt[16]; int sec = 0;
  cine_fmt_dur(2, 39, fmt, sizeof fmt); CHECK(!strcmp(fmt, "2m39s"), "dur 2m39s");
  cine_fmt_dur(1, 0, fmt, sizeof fmt); CHECK(!strcmp(fmt, "1m"), "dur 1m");
  cine_fmt_dur(0, 30, fmt, sizeof fmt); CHECK(!strcmp(fmt, "30s"), "dur 30s");
  cine_parse_dur("02:39", &sec, fmt, sizeof fmt); CHECK(sec == 159 && !strcmp(fmt, "2m39s"), "parse 02:39");

  char u[256]; snprintf(u, sizeof u, "https:\\/\\/www.cinemagia.ro\\/filme\\/clayface-3324047\\/?&q=Clayface");
  cine_unescape_url(u); CHECK(!strcmp(u, "https://www.cinemagia.ro/filme/clayface-3324047/"), "unescape url");
  cine_www("https://m.cinemagia.ro/filme/x/", u, sizeof u); CHECK(!strcmp(u, "https://www.cinemagia.ro/filme/x/"), "m -> www");

  snprintf(path, sizeof path, "%s/autocomplete-clayface.json", dir);
  char *js = slurp(path); char page[512];
  CHECK(cine_parse_autocomplete(js, "Clayface", "2026", "tt34890576", page, sizeof page), "clay autocomplete");
  CHECK(!strcmp(page, "https://www.cinemagia.ro/filme/clayface-3324047/"), "clay page url");
  free(js);

  snprintf(path, sizeof path, "%s/autocomplete-dune.json", dir);
  js = slurp(path);
  CHECK(cine_parse_autocomplete(js, "Dune Part Three", "2026", "tt31378509", page, sizeof page), "dune autocomplete string year");
  CHECK(strstr(page, "dune-part-three-3313703") != NULL, "dune page url");
  free(js);

  snprintf(path, sizeof path, "%s/clayface.html", dir);
  char *html = slurp(path); CineTrailer t[16];
  int n = cine_parse_holders(html, t, 16);
  CHECK(n == 3, "clayface 3 trailers");
  CHECK(n >= 1 && !strcmp(t[0].dur, "2m23s"), "clayface first 2m23s");
  CHECK(n >= 2 && !strcmp(t[1].dur, "1m41s"), "clayface second 1m41s");
  CHECK(n >= 3 && !strcmp(t[2].dur, "1m1s"), "clayface third 1m1s");
  CHECK(cine_page_imdb_ok(html, "tt34890576"), "clayface imdb match");
  CHECK(cine_page_imdb_ok(html, ""), "empty imdb accepted");
  free(html);

  snprintf(path, sizeof path, "%s/dune-part-three.html", dir);
  html = slurp(path); n = cine_parse_holders(html, t, 16);
  CHECK(n == 7, "dune 7 trailers including hidden, deduped");
  CHECK(n >= 1 && !strcmp(t[0].dur, "2m39s"), "dune first 2m39s");
  CHECK(n >= 2 && !strcmp(t[1].dur, "30s"), "dune second 30s");
  CHECK(n >= 3 && !strcmp(t[2].dur, "1m"), "dune third 1m");
  CHECK(n >= 7 && !strcmp(t[6].dur, "2m27s"), "dune last 2m27s");
  CHECK(strstr(t[0].url, "/trailer/") != NULL, "dune trailer url");
  free(html);

  snprintf(path, sizeof path, "%s/page-other-imdb.html", dir);
  html = slurp(path);
  CHECK(!cine_page_imdb_ok(html, "tt31378509"), "reject different imdb");
  CHECK(cine_page_imdb_ok("<html>no id</html>", "tt31378509"), "accept page without imdb");
  free(html);

  snprintf(path, sizeof path, "%s/trailer-page.html", dir);
  html = slurp(path); char id[64];
  CHECK(cine_parse_iframe_id(html, id, sizeof id) && !strcmp(id, "1rhacang3m"), "iframe id stripped");
  free(html);

  snprintf(path, sizeof path, "%s/iframe.html", dir);
  html = slurp(path); char best[512], alt[512];
  CHECK(cine_parse_mp4(html, best, sizeof best, alt, sizeof alt), "mp4 found");
  CHECK(strstr(best, "720p") != NULL, "prefer 720p");
  CHECK(strstr(alt, "360p") != NULL, "360p fallback");
  free(html);

  unsigned tok = cine_test_hold();
  CHECK(cine_test_refs(tok) == 1, "job starts with 1 ref");
  cine_test_finish(tok);
  CHECK(cine_test_refs(tok) == 2, "c_finish holds a ref until tick");
  CHECK(!cine_test_delivered(tok), "not delivered before tick");
  cine_tick();
  CHECK(cine_test_refs(tok) == 0, "tick delivered and freed");

  CHECK(cine_ro(), "romanian active");
  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all cinemagia tests passed\n"); return 0;
}
