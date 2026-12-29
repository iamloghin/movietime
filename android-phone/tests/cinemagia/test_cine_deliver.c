/* cine_find must deliver on cine_tick, the same way trailer_find delivers on trailer_tick.
   A lookup that frees itself when the last HTTP answer arrives never reaches the player. */
#include "core/cinemagia.h"
#include "core/net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *fixDir;
static int fails, hits, lastOk, badHdr, badHost, listHits, listN, listErr;
static char lastUrl[2048], lastErr[64], lastReq[512], listErrS[64];
static CineClip listClips[CINE_MAX];
static const char *DESK_UA = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/124.0.0.0 Safari/537.36";

static char *read_all(const char *path) {
  FILE *f = fopen(path, "rb"); if (!f) { fprintf(stderr, "missing %s\n", path); exit(2); }
  fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
  char *b = malloc((size_t)n + 1); if (fread(b, 1, (size_t)n, f) != (size_t)n) { fprintf(stderr, "read %s\n", path); exit(2); }
  b[n] = 0; fclose(f); return b;
}
static void ok(int cond, const char *msg) {
  if (cond) printf("ok  %s\n", msg);
  else { printf("FAIL  %s\n", msg); fails++; }
}
static const char *fixture_for(const char *url) {
  if (strstr(url, "HeaderAutocomplete") && strstr(url, "Clayface")) return "autocomplete-clayface.json";
  if (strstr(url, "HeaderAutocomplete") && (strstr(url, "Dune%20Part%20Three") || strstr(url, "Dune+Part+Three") || strstr(url, "Dune%3A%20Part%20Three"))) return "autocomplete-dune-part-three.json";
  if (strstr(url, "HeaderAutocomplete") && strstr(url, "Quiet")) return "autocomplete-quiet.json";
  if (strstr(url, "HeaderAutocomplete") && strstr(url, "Solo")) return "autocomplete-solo.json";
  if (strstr(url, "HeaderAutocomplete")) return "autocomplete-inception.json";
  if (strstr(url, "clayface-3324047")) return "movie-clayface.html";
  if (strstr(url, "dune-part-three-3313703")) return "movie-dune-part-three.html";
  if (strstr(url, "quiet-film-1")) return "movie-no-trailers.html";
  if (strstr(url, "solo-trailer-2")) return "movie-one-trailer.html";
  if (strstr(url, "/filme/")) return "movie-inception.html";
  if (strstr(url, "clayface-44875")) return "trailer-clayface.html";
  if (strstr(url, "dune-part-three-43361")) return "trailer-dune-43361.html";
  if (strstr(url, "solo-trailer-10001")) return "trailer-solo.html";
  if (strstr(url, "/trailer/")) return "trailer-inception.html";
  if (strstr(url, "/if/1rhacang3m")) return "iframe-clayface.html";
  if (strstr(url, "/if/dune43361")) return "iframe-dune-43361.html";
  if (strstr(url, "/if/solo10001")) return "iframe-solo.html";
  if (strstr(url, "video.cinemagia.ro/if/")) return "iframe-360.html";
  return NULL;
}

typedef struct { char *url; NetCb cb; void *ud; } QReq;
static QReq qq[32]; static int nq;
unsigned net_get_hdr(const char *url, const char *extraHeader, NetCb cb, void *ud) {
  snprintf(lastReq, sizeof lastReq, "%s", url ? url : "");
  if (!extraHeader || !strstr(extraHeader, DESK_UA) || strstr(extraHeader, "Android") || strstr(extraHeader, "Mobile")) badHdr = 1;
  if (!url || strstr(url, "m.cinemagia.ro") || (strstr(url, "cinemagia.ro") && !strstr(url, "www.cinemagia.ro") && !strstr(url, "video.cinemagia.ro"))) badHost = 1;
  if (nq >= 32) { fprintf(stderr, "queue full\n"); exit(2); }
  qq[nq].url = strdup(url); qq[nq].cb = cb; qq[nq].ud = ud; nq++;
  return 1;
}
static void pump(void) {
  int guard = 0;
  while (nq && guard++ < 16) {
    QReq r = qq[0]; nq--; memmove(qq, qq + 1, (size_t)nq * sizeof *qq);
    const char *fx = fixture_for(r.url);
    if (!fx) r.cb(404, (const unsigned char *)"", 0, r.ud);
    else {
      char path[512]; snprintf(path, sizeof path, "%s/%s", fixDir, fx);
      char *body = read_all(path);
      r.cb(200, (const unsigned char *)body, strlen(body), r.ud);
      free(body);
    }
    free(r.url);
  }
}
const char *i18n_lang(void) { return "ro"; }

static void on_cine(const Trailer *t, const char *err, void *ud) {
  (void)ud; hits++; lastOk = t && t->url[0];
  snprintf(lastUrl, sizeof lastUrl, "%s", t ? t->url : "");
  snprintf(lastErr, sizeof lastErr, "%s", err ? err : "");
}
static void on_list(int n, const CineClip *clips, const char *err, void *ud) {
  (void)ud; listHits++; listN = n; listErr = err != NULL;
  snprintf(listErrS, sizeof listErrS, "%s", err ? err : "");
  memset(listClips, 0, sizeof listClips);
  if (clips && n > 0) memcpy(listClips, clips, (size_t)(n < CINE_MAX ? n : CINE_MAX) * sizeof *listClips);
}

int main(int argc, char **argv) {
  fixDir = argc > 1 ? argv[1] : "tests/cinemagia/fixtures";

  hits = 0; lastOk = 0; lastUrl[0] = 0;
  cine_find("Inception", 2010, "tt1375666", 0, on_cine, NULL);
  pump();
  ok(hits == 0, "Cinemagia answer waits for cine_tick, not the HTTP callback");
  cine_tick();
  ok(hits == 1, "cine_tick delivers the Cinemagia result");
  ok(lastOk && strstr(lastUrl, "https://content.video.imedia.ro/") && strstr(lastUrl, ".mp4"), "delivered trailer is the iframe MP4");

  hits = 0; lastErr[0] = 0;
  cine_find("", 0, "", 0, on_cine, NULL);
  cine_tick();
  ok(hits == 1 && !strcmp(lastErr, "unavailable"), "empty title still delivers a failure on the tick");

  hits = 0; lastOk = 0; lastUrl[0] = 0;
  cine_find("Clayface", 2026, "tt34890576", 0, on_cine, NULL);
  pump();
  cine_tick();
  ok(hits == 1 && lastOk, "Clayface lookup delivers a trailer");
  ok(!strcmp(lastUrl, "https://content.video.imedia.ro/storage/movie/ca/ng/3m/1rhacang3m_mp4_360p_1790846382.mp4"),
     "Clayface delivers the latest trailer MP4");
  ok(!badHdr, "every Cinemagia request sends the desktop User-Agent");
  ok(!badHost, "Cinemagia requests stay on www/video, never the mobile host");

  hits = 0;
  unsigned tok = cine_find("Inception", 2010, "tt1375666", 0, on_cine, NULL);
  cine_cancel(tok);
  pump();
  cine_tick();
  ok(hits == 0, "cancelled Cinemagia lookup never calls back");

  listHits = 0; listN = -1; listErr = 0;
  cine_list("Dune: Part Three", 2026, "", on_list, NULL);
  pump();
  ok(listHits == 0, "Cinemagia trailer list waits for cine_tick");
  cine_tick();
  ok(listHits == 1 && !listErr && listN == 7, "Dune Part Three prefetch lists 7 trailers");
  ok(listN == 7 && strstr(listClips[4].url, "dune-part-three-43361"), "trailer #5 is the hidden 02:48 clip");

  listHits = 0; listN = -1;
  cine_list("Quiet Film", 2024, "tt0000001", on_list, NULL);
  pump(); cine_tick();
  ok(listHits == 1 && !listErr && listN == 0, "a title with no Cinemagia trailers lists Cinemagia (0)");

  listHits = 0; listN = -1;
  cine_list("Solo Trailer", 2025, "tt0000002", on_list, NULL);
  pump(); cine_tick();
  ok(listHits == 1 && listN == 1, "a title with one trailer lists Cinemagia (1)");
  hits = 0; lastOk = 0; lastUrl[0] = 0;
  cine_play_url(listClips[0].url, listClips[0].duration, 0, on_cine, NULL);
  pump();
  ok(hits == 0, "playing the single trailer waits for cine_tick");
  cine_tick();
  ok(hits == 1 && lastOk && strstr(lastUrl, "solo10001_mp4_360p.mp4"), "one trailer plays directly");

  listHits = 0; listN = -1;
  cine_list("Dune: Part Three", 2026, "", on_list, NULL);
  pump(); cine_tick();
  hits = 0; lastOk = 0; lastUrl[0] = 0;
  cine_play_url(listClips[4].url, listClips[4].duration, 0, on_cine, NULL);
  pump(); cine_tick();
  ok(hits == 1 && lastOk && strstr(lastUrl, "dune43361_mp4_360p.mp4"), "selecting trailer #5 plays that clip, not the latest id");

  listHits = 0;
  unsigned ltok = cine_list("Dune: Part Three", 2026, "", on_list, NULL);
  cine_cancel(ltok);
  pump(); cine_tick();
  ok(listHits == 0, "cancelled Cinemagia list never calls back");

  if (fails) { printf("%d failed\n", fails); return 1; }
  printf("all passed\n");
  return 0;
}
