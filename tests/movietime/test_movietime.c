#include "core/movietime.h"
#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, m) do { checks++; if (!(c)) { fails++; printf("FAIL %s\n", m); } } while (0)

int main(void) {
  char id[40];
  CHECK(mt_canon_id(" ab12 ", id, sizeof id) && !strcmp(id, "AB12"), "profile id uppercases and trims");
  CHECK(!mt_canon_id("A", id, sizeof id), "one character is too short");
  CHECK(!mt_canon_id("AB-12", id, sizeof id), "punctuation is rejected");
  CHECK(mt_lang_match("ro", "ron") && mt_lang_match("rum", "RO") && mt_lang_match("en", "eng"), "ro/ron/rum and en/eng match");
  CHECK(!mt_lang_match("ron", "eng"), "different languages do not match");
  const char *pref[] = { "ron", "eng" };
  const char *haveRo[] = { "rum" };
  const char *haveDe[] = { "ger", "fre" };
  CHECK(!mt_missing_preferred(pref, 2, haveRo, 1), "a Romanian track satisfies ron");
  CHECK(mt_missing_preferred(pref, 2, haveDe, 2), "no preferred language is missing");
  CHECK(!mt_missing_preferred(pref, 0, haveDe, 2), "no preferred languages means no prompt");
  CHECK(!strcmp(mt_ui_lang("ron"), "ro") && !strcmp(mt_ui_lang("eng"), "en"), "interface language maps to the UI code");
  CHECK(mt_size_index(100) == 2 && mt_size_index(300) == 10, "subtitle size percent maps to a player step");
  int se = 0, ep = 0;
  mt_parse_season_episode("tt123:2:7", &se, &ep);
  CHECK(se == 2 && ep == 7, "season and episode come from the video id");
  char clean[80];
  mt_sanitize_source("https://cdn.example/file?token=SECRET", clean, sizeof clean);
  CHECK(!strcmp(clean, "cdn.example"), "a stream URL is reduced to its host");
  mt_sanitize_source("Torrentio 1080p", clean, sizeof clean);
  CHECK(!strcmp(clean, "Torrentio 1080p"), "a plain source name is kept");
  if (fails) printf("%d of %d checks failed\n", fails, checks);
  else printf("all ok (%d checks)\n", checks);
  return fails != 0;
}
