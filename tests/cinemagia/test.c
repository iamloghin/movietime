/* Cinemagia parsers, fixtures (Clayface + Dune Part Three), duration format, job hold until tick. */
#include "core/cinemagia.h"
#include "core/net.h"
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

/* fake net: queue callbacks, fire them from the test */
static NetCb pendCb; static void *pendUd; static char lastUrl[768], lastHdr[256]; static unsigned nextId = 1;
unsigned net_get_hdr(const char *url, const char *extraHeader, NetCb cb, void *ud) {
  snprintf(lastUrl, sizeof lastUrl, "%s", url); snprintf(lastHdr, sizeof lastHdr, "%s", extraHeader ? extraHeader : "");
  pendCb = cb; pendUd = ud; return nextId++;
}
void net_cancel(unsigned id) { (void)id; pendCb = NULL; }
const char *i18n_lang(void) { return getenv("CINE_LANG") ? getenv("CINE_LANG") : "ro"; }

static void fire(const char *body) {
  NetCb cb = pendCb; void *ud = pendUd; pendCb = NULL;
  if (cb) cb(200, (const unsigned char *)body, strlen(body), ud);
}

static int listGot, listN, tickDelivered;
static void on_list(const CineList *L, void *ud) { (void)ud; listGot = 1; listN = L ? L->n : -1; tickDelivered = 1; }

int main(int argc, char **argv) {
  const char *root = argc > 1 ? argv[1] : "tests/cinemagia/fixtures";
  char path[512], d[16], url[512], id[64], hi[1024], lo[1024];

  cine_fmt_dur(2, 39, d, sizeof d); CHECK(!strcmp(d, "2m39s"), "dur 2m39s");
  cine_fmt_dur(1, 0, d, sizeof d); CHECK(!strcmp(d, "1m"), "dur 1m");
  cine_fmt_dur(0, 30, d, sizeof d); CHECK(!strcmp(d, "30s"), "dur 30s");
  CHECK(cine_year_of("2026") == 2026, "year string");
  CHECK(cine_year_of("") == 0, "year missing");

  snprintf(url, sizeof url, "https://m.cinemagia.ro/filme/x/?&q=Clayface");
  cine_www(url, sizeof url);
  CHECK(strstr(url, "www.cinemagia.ro") && !strstr(url, "m.cinemagia") && !strchr(url, '?'), "m. rewritten and q stripped");

  snprintf(path, sizeof path, "%s/clayface_autocomplete.json", root);
  char *ac = slurp(path);
  CHECK(cine_parse_autocomplete(ac, "Clayface", "2026", "tt1234567", url, sizeof url), "clayface autocomplete");
  CHECK(strstr(url, "clayface-2026") && !strchr(url, '?'), "autocomplete url unescaped");
  CHECK(!cine_parse_autocomplete(ac, "Clayface", "2026", "tt9999999", url, sizeof url), "reject different imdb");
  CHECK(cine_parse_autocomplete(ac, "Clayface", "", NULL, url, sizeof url), "missing year accepted");
  free(ac);

  snprintf(path, sizeof path, "%s/clayface_movie.html", root);
  char *html = slurp(path);
  CineTrailer t[CINE_MAX];
  int n = cine_parse_holders(html, t, CINE_MAX);
  CHECK(n == 2, "clayface holders including hidden, deduped");
  CHECK(!strcmp(t[0].dur, "2m39s"), "clayface first duration");
  CHECK(!strcmp(t[1].dur, "30s"), "clayface hidden teaser duration");
  free(html);

  snprintf(path, sizeof path, "%s/dune3_movie.html", root);
  html = slurp(path);
  n = cine_parse_holders(html, t, CINE_MAX);
  CHECK(n == 7, "dune part three 7 trailers");
  CHECK(!strcmp(t[0].dur, "2m39s") && !strcmp(t[2].dur, "30s") && !strcmp(t[6].dur, "2m"), "dune durations in page order");
  free(html);

  snprintf(path, sizeof path, "%s/trailer_page.html", root);
  html = slurp(path);
  CHECK(cine_parse_iframe_id(html, id, sizeof id) && !strcmp(id, "1rhacang3m"), "iframe id stripped");
  free(html);

  snprintf(path, sizeof path, "%s/iframe.html", root);
  html = slurp(path);
  CHECK(cine_parse_mp4(html, hi, sizeof hi, lo, sizeof lo), "mp4 found");
  CHECK(strstr(hi, "720p") && strstr(lo, "360p"), "prefer 720p, 360p fallback");
  free(html);

  /* Romanian only */
  setenv("CINE_LANG", "en", 1);
  CHECK(cine_prefetch("Clayface", "2026", "tt1234567", on_list, NULL) == 0, "no prefetch unless ro");
  setenv("CINE_LANG", "ro", 1);

  /* job stays alive until cine_tick delivers */
  listGot = 0; tickDelivered = 0;
  unsigned tok = cine_prefetch("Clayface", "2026", "tt1234567", on_list, NULL);
  CHECK(tok != 0, "prefetch started");
  CHECK(strstr(lastHdr, "Chrome/124.0.0.0") != NULL, "desktop chrome UA");
  CHECK(strstr(lastUrl, "HeaderAutocomplete") && strstr(lastUrl, "Clayface"), "autocomplete url");
  snprintf(path, sizeof path, "%s/clayface_autocomplete.json", root);
  ac = slurp(path); fire(ac); free(ac);
  CHECK(strstr(lastUrl, "clayface-2026") != NULL, "movie page requested");
  snprintf(path, sizeof path, "%s/clayface_movie.html", root);
  html = slurp(path); fire(html); free(html);
  CHECK(!listGot, "c_finish holds until cine_tick");
  cine_tick();
  CHECK(listGot && listN == 2, "cine_tick delivers list");
  CHECK(cine_list_ready() && cine_list_count() == 2, "cached count");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all cinemagia tests passed\n");
  return 0;
}
