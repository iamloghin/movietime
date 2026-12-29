/* Lookup, parsing and fallback for Cinemagia trailers, against the verified live formats. */
#include "core/cinemagia.h"
#include "core/net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the parser tests never hit the network or the UI language */
unsigned net_get_hdr(const char *url, const char *extraHeader, NetCb cb, void *ud) {
  (void)url; (void)extraHeader; (void)cb; (void)ud; return 0;
}
const char *i18n_lang(void) { return "en"; }

static int fails;
static void ok(int cond, const char *msg) {
  if (cond) printf("ok  %s\n", msg);
  else { printf("FAIL  %s\n", msg); fails++; }
}
static char *read_all(const char *path) {
  FILE *f = fopen(path, "rb"); if (!f) { fprintf(stderr, "missing %s\n", path); exit(2); }
  fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
  char *b = malloc((size_t)n + 1); if (fread(b, 1, (size_t)n, f) != (size_t)n) { fprintf(stderr, "read %s\n", path); exit(2); }
  b[n] = 0; fclose(f); return b;
}

int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : "tests/cinemagia/fixtures";
  char path[512], url[512], name[128], imdb[24], iframe[768], mp4[2048], alt[2048];
  int dur = 0;

  ok(cine_lang_wants("ro"), "Romanian UI wants Cinemagia");
  ok(!cine_lang_wants("en") && !cine_lang_wants("de") && !cine_lang_wants(NULL), "other languages stay on IMDb/YouTube");
  ok(cine_choose(1, 1) == 1 && cine_choose(1, 0) == 1, "Cinemagia wins when it resolved");
  ok(cine_choose(0, 1) == 2, "classic fallback when Cinemagia misses");
  ok(cine_choose(0, 0) == 0, "neither source");

  snprintf(path, sizeof path, "%s/autocomplete-inception.json", dir);
  char *js = read_all(path);
  ok(cine_match_search(js, "Inception", 2010, url, sizeof url), "Inception 2010 matches autocomplete");
  ok(!strcmp(url, "https://www.cinemagia.ro/filme/inception-inceputul-34077/"), "query string stripped from the movie URL");
  ok(cine_match_search(js, "Începutul", 2010, url, sizeof url) && strstr(url, "inception-inceputul-34077"), "Romanian title matches title_2");
  ok(!cine_match_search(js, "Inception", 1999, url, sizeof url), "wrong year is rejected");
  ok(!cine_match_search(js, "Interstellar", 2014, url, sizeof url), "unrelated title is rejected");
  free(js);

  snprintf(path, sizeof path, "%s/autocomplete-dune.json", dir);
  js = read_all(path);
  ok(cine_match_search(js, "Dune: Part Two", 2024, url, sizeof url) && strstr(url, "dune-part-two-3105461"), "Dune Part Two matches");
  ok(cine_match_search(js, "Dune Part Two", 2024, url, sizeof url), "punctuation-folded Dune title matches");
  free(js);

  snprintf(path, sizeof path, "%s/autocomplete-breaking-bad.json", dir);
  js = read_all(path);
  ok(cine_match_search(js, "Breaking Bad", 2008, url, sizeof url) && strstr(url, "breaking-bad-24790"), "series live under /filme/ too");
  ok(cine_match_search(js, "Breaking Bad", 2008, url, sizeof url) && !strstr(url, "el-camino"), "the 2008 series wins over the 2019 film");
  free(js);

  snprintf(path, sizeof path, "%s/movie-inception.html", dir);
  char *html = read_all(path);
  ok(cine_page_imdb(html, imdb, sizeof imdb) && !strcmp(imdb, "tt1375666"), "IMDb id read from the movie page");
  ok(cine_imdb_matches(html, "tt1375666"), "IMDb confirmation accepts the same id");
  ok(!cine_imdb_matches(html, "tt15239678"), "IMDb confirmation rejects a different title");
  ok(cine_pick_trailer(html, url, sizeof url, &dur, name, sizeof name), "trailer list parsed");
  ok(strstr(url, "/trailer/inception-inceputul-5103/") != NULL, "latest trailer is the highest numeric id");
  ok(dur == 138, "duration 02:18 is 138 s");
  free(html);

  snprintf(path, sizeof path, "%s/movie-wrong-imdb.html", dir);
  html = read_all(path);
  ok(!cine_imdb_matches(html, "tt1375666"), "a page for another IMDb id is not a match");
  free(html);

  snprintf(path, sizeof path, "%s/trailer-inception.html", dir);
  html = read_all(path);
  ok(cine_iframe_url(html, iframe, sizeof iframe), "iframe URL extracted");
  ok(!strcmp(iframe, "https://video.cinemagia.ro/if/265781"), "iframe keeps the video id and drops &_ref");
  free(html);

  snprintf(path, sizeof path, "%s/autocomplete-clayface.json", dir);
  js = read_all(path);
  ok(cine_match_search(js, "Clayface", 2026, url, sizeof url), "Clayface 2026 matches autocomplete");
  ok(!strcmp(url, "https://www.cinemagia.ro/filme/clayface-3324047/"), "escaped Clayface URL is unescaped and the query is stripped");
  ok(cine_match_search(js, "Clayface", 0, url, sizeof url), "Clayface matches when Stremio has no year");
  free(js);

  snprintf(path, sizeof path, "%s/movie-clayface.html", dir);
  html = read_all(path);
  ok(cine_imdb_matches(html, "tt34890576"), "a Clayface page with no IMDb link still matches");
  ok(cine_pick_trailer(html, url, sizeof url, &dur, name, sizeof name), "Clayface trailer list parsed");
  ok(strstr(url, "/trailer/clayface-44875/") != NULL, "Clayface picks trailer 44875, the highest id");
  ok(!strstr(url, "43585") && !strstr(url, "42205"), "Clayface does not keep an older trailer");
  ok(dur == 101, "Clayface 44875 duration 01:41 is 101 s");
  free(html);

  snprintf(path, sizeof path, "%s/trailer-clayface.html", dir);
  html = read_all(path);
  ok(cine_iframe_url(html, iframe, sizeof iframe), "Clayface iframe URL extracted");
  ok(!strcmp(iframe, "https://video.cinemagia.ro/if/1rhacang3m"), "Clayface iframe drops &_ref and the rest");
  free(html);

  snprintf(path, sizeof path, "%s/iframe-clayface.html", dir);
  html = read_all(path);
  ok(cine_pick_mp4(html, 0, mp4, sizeof mp4, alt, sizeof alt), "Clayface iframe yields an MP4");
  ok(!strcmp(mp4, "https://content.video.imedia.ro/storage/movie/ca/ng/3m/1rhacang3m_mp4_360p_1790846382.mp4"),
     "timestamped _mp4_360p_<ts>.mp4 is accepted");
  free(html);

  snprintf(path, sizeof path, "%s/iframe-360.html", dir);
  html = read_all(path);
  ok(cine_pick_mp4(html, 0, mp4, sizeof mp4, alt, sizeof alt), "360p-only iframe yields an MP4");
  ok(!strcmp(mp4, "https://content.video.imedia.ro/storage/movie/26/57/81/265781_mp4.mp4"), "plain _mp4.mp4 source is accepted");
  ok(!strstr(mp4, ".ogv"), "ogg sources are ignored");
  free(html);

  snprintf(path, sizeof path, "%s/iframe-360p-name.html", dir);
  html = read_all(path);
  ok(cine_pick_mp4(html, 0, mp4, sizeof mp4, alt, sizeof alt), "iframe with _mp4_360p.mp4 yields an MP4");
  ok(!strcmp(mp4, "https://content.video.imedia.ro/storage/movie/30/45/20/304520_mp4_360p.mp4"), "source URL is read from the player, not guessed");
  free(html);

  snprintf(path, sizeof path, "%s/iframe-720.html", dir);
  html = read_all(path);
  ok(cine_pick_mp4(html, 0, mp4, sizeof mp4, alt, sizeof alt), "720p iframe yields an MP4");
  ok(strstr(mp4, "_mp4_720p_") != NULL, "full quality prefers 720p");
  ok(strstr(alt, "_mp4_360p_") != NULL || strstr(alt, "_360p_") != NULL, "360p kept as the fallback cut");
  ok(cine_pick_mp4(html, 1, mp4, sizeof mp4, alt, sizeof alt) && strstr(mp4, "360p") != NULL, "low quality prefers 360p");
  free(html);

  char durf[16];
  cine_format_dur(159, durf, sizeof durf); ok(!strcmp(durf, "2m39s"), "159 s formats as 2m39s");
  cine_format_dur(125, durf, sizeof durf); ok(!strcmp(durf, "2m05s"), "125 s formats as 2m05s");
  cine_format_dur(60, durf, sizeof durf); ok(!strcmp(durf, "1m"), "60 s formats as 1m");
  cine_format_dur(30, durf, sizeof durf); ok(!strcmp(durf, "30s"), "30 s formats as 30s");
  cine_format_dur(0, durf, sizeof durf); ok(durf[0] == 0, "missing duration formats as empty");

  snprintf(path, sizeof path, "%s/movie-dune-part-three.html", dir);
  html = read_all(path);
  CineClip clips[CINE_MAX];
  int nc = cine_list_trailers(html, clips, CINE_MAX);
  ok(nc == 7, "Dune Part Three lists all 7 trailers, including trailer_hide");
  ok(nc == 7 && strstr(clips[0].url, "dune-part-three-45273") && strstr(clips[6].url, "dune-part-three-41609"),
     "Dune Part Three keeps Cinemagia page order, featured trailer first");
  const char *wantDur[] = { "2m39s", "30s", "1m", "33s", "2m48s", "38s", "2m27s" };
  int durOk = nc == 7;
  for (int i = 0; i < nc && i < 7; i++) {
    cine_format_dur(clips[i].duration, durf, sizeof durf);
    if (strcmp(durf, wantDur[i])) durOk = 0;
  }
  ok(durOk, "Dune Part Three durations format as 2m39s, 30s, 1m, 33s, 2m48s, 38s, 2m27s");
  ok(cine_pick_trailer(html, url, sizeof url, &dur, name, sizeof name) && strstr(url, "46049"),
     "latest-id pick still chooses the highest Dune trailer id");
  free(html);

  snprintf(path, sizeof path, "%s/movie-no-trailers.html", dir);
  html = read_all(path);
  ok(cine_list_trailers(html, clips, CINE_MAX) == 0, "a movie page with no trailers lists 0");
  free(html);

  snprintf(path, sizeof path, "%s/movie-one-trailer.html", dir);
  html = read_all(path);
  nc = cine_list_trailers(html, clips, CINE_MAX);
  ok(nc == 1 && strstr(clips[0].url, "solo-trailer-10001") && clips[0].duration == 65, "one trailer is listed for direct play");
  cine_format_dur(clips[0].duration, durf, sizeof durf); ok(!strcmp(durf, "1m05s"), "one-trailer duration 01:05 formats as 1m05s");
  free(html);

  snprintf(path, sizeof path, "%s/movie-inception.html", dir);
  html = read_all(path);
  nc = cine_list_trailers(html, clips, CINE_MAX);
  ok(nc == 4 && strstr(clips[0].url, "inception-teaser-1") && strstr(clips[3].url, "inception-featurette"),
     "Inception list keeps page order");
  free(html);

  if (fails) { printf("%d failed\n", fails); return 1; }
  printf("all passed\n");
  return 0;
}
