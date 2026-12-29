#include "core/movietime.h"
#include <stdio.h>
#include <string.h>
const char *i18n_lang(void) { return "ro"; }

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
  char name[80];
  CHECK(mt_display_name_ok("  Ana Maria  ", name, sizeof name) && !strcmp(name, "Ana Maria"), "display name trims");
  CHECK(!mt_display_name_ok("   ", name, sizeof name), "blank display name is rejected");
  CHECK(!mt_display_name_ok("abcdefghijklmnopqrstuvwxyz1234567", name, sizeof name), "33 characters are rejected");
  CHECK(mt_display_name_ok("abcdefghijklmnopqrstuvwxyz123456", name, sizeof name), "32 characters are kept");
  char lab[160];
  mt_cinema_label("released", "2026-11-12", lab, sizeof lab);
  CHECK(!strcmp(lab, "În cinematografe · disponibil digital din 12 nov. 2026"), "released label");
  mt_cinema_label("announced", "2027-01-15", lab, sizeof lab);
  CHECK(!strcmp(lab, "În cinematografe · lansare digitală pe 15 ian. 2027"), "announced label");
  mt_cinema_label("unknown", NULL, lab, sizeof lab);
  CHECK(!strcmp(lab, "În cinematografe · lansare digitală neanunțată"), "unknown label");
  mt_cinema_label("released", "", lab, sizeof lab);
  CHECK(!strcmp(lab, "În cinematografe · lansare digitală neanunțată"), "released without a date stays unannounced");
  CHECK(!strstr(lab, "fără") && !strstr(lab, "Fără") && !strstr(lab, "fara"), "never says there is no digital release");
  CHECK(mt_avatar_preset_count() >= 12 && !strcmp(mt_avatar_preset_id(0), "fox") && mt_avatar_face("owl") >= 0 && mt_avatar_face("robot") >= 0, "preset avatars");
  CHECK(mt_avatar_preset_known("origin-new") && !mt_avatar_preset_known("bad id"), "unknown preset ids stay acceptable");
  CHECK(mt_release_cmp("v2026.12.29-2", "v2026.12.29-1") > 0, "later build of the same day is newer");
  CHECK(mt_release_cmp("v2026.12.29-1", "v2026.12.29-2") < 0, "earlier build of the same day is older");
  CHECK(mt_release_cmp("v2026.12.30-1", "v2026.12.29-9") > 0, "a later day is newer");
  CHECK(mt_release_cmp("v2026.12.29-2", "v2026.12.29-2") == 0, "the same release compares equal");
  if (fails) printf("%d of %d checks failed\n", fails, checks);
  else printf("all ok (%d checks)\n", checks);
  return fails != 0;
}
