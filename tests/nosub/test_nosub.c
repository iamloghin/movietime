#include "core/nosubok.h"
#include "core/prefsubs.h"
#include "screens/nosubui_state.h"
#include "core/json.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static int fails;
static void ok(int c, const char *m) { if (!c) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); }

static char kv[8][2][4096]; static int nkv;
static const char *getk(const char *k, const char *d) {
  for (int i = 0; i < nkv; i++) if (!strcmp(kv[i][0], k)) return kv[i][1];
  return d;
}
const char *store_get(const char *k, const char *d) { return getk(k, d); }
void store_set(const char *k, const char *v) {
  for (int i = 0; i < nkv; i++) if (!strcmp(kv[i][0], k)) { snprintf(kv[i][1], sizeof kv[i][1], "%s", v ? v : ""); return; }
  snprintf(kv[nkv][0], sizeof kv[nkv][0], "%s", k); snprintf(kv[nkv][1], sizeof kv[nkv][1], "%s", v ? v : ""); nkv++;
}
void store_flush(void) {}

static int only = 1;
int prefsubs_only(void) { return only; }
void prefsubs_ensure(void) {}
const char *prefsubs_at(int i) { return i == 0 ? "ron" : i == 1 ? "rum" : ""; }
int prefsubs_ok(const char *lang) {
  if (!only) return 1;
  return lang && (!strcasecmp(lang, "ron") || !strcasecmp(lang, "rum") || !strcasecmp(lang, "ro"));
}
int prefsubs_list_ok(const SubEntry *subs, int n) {
  if (!only) return 1;
  for (int i = 0; i < n; i++) if (prefsubs_ok(subs[i].lang)) return 1;
  return 0;
}
int prefsubs_stream_ok(const Stream *s) {
  if (!only) return 1;
  if (!s) return 0;
  SubEntry *subs = NULL; int n = sb_stream_subs(s, &subs);
  int okk = n <= 0 || prefsubs_list_ok(subs, n);
  free(subs); return okk;
}

static SubEntry fake[8]; static int nfake; static char fakeUrl[64];
int sb_stream_subs(const Stream *s, SubEntry **out) {
  *out = NULL;
  if (!s || strcmp(s->url, fakeUrl) || nfake <= 0) return 0;
  *out = malloc((size_t)nfake * sizeof **out); memcpy(*out, fake, (size_t)nfake * sizeof **out); return nfake;
}

static void set_subs(const char *url, const char **langs, int n) {
  snprintf(fakeUrl, sizeof fakeUrl, "%s", url); nfake = n;
  memset(fake, 0, sizeof fake);
  for (int i = 0; i < n; i++) { snprintf(fake[i].lang, sizeof fake[i].lang, "%s", langs[i]); snprintf(fake[i].addon, sizeof fake[i].addon, "AIOStreams"); }
}

int main(void) {
  char n[64];
  nosubok_norm("tt1234567:1:2", n, sizeof n);
  ok(!strcmp(n, "tt1234567"), "episode id normalises to the title IMDb id");
  nosubok_norm("tt1234567", n, sizeof n);
  ok(!strcmp(n, "tt1234567"), "movie IMDb id stays as-is");
  nosubok_norm("imdb:tt1234567:2:5", n, sizeof n);
  ok(!strcmp(n, "tt1234567"), "imdb: episode id normalises to the title IMDb id");
  nosubok_norm("tmdb:1399:2:5", n, sizeof n);
  ok(!strcmp(n, "tmdb:1399"), "tmdb episode id normalises to the title id");
  nosubok_norm("tmdb:1399", n, sizeof n);
  ok(!strcmp(n, "tmdb:1399"), "tmdb movie id stays as-is");
  { int se = 0, ep = 0; nosub_season_episode("tt1234567:2:5", &se, &ep);
    ok(se == 2 && ep == 5, "series video id yields season and episode");
    nosub_season_episode("tmdb:1399:1:1", &se, &ep);
    ok(se == 1 && ep == 1, "tmdb episode id yields season and episode"); }
  { char c[16]; nosub_lang_canon("ro", c, sizeof c); ok(!strcmp(c, "rum"), "ro normalises to rum");
    nosub_lang_canon("ron", c, sizeof c); ok(!strcmp(c, "rum"), "ron normalises to rum");
    nosub_lang_canon("en", c, sizeof c); ok(!strcmp(c, "eng"), "en normalises to eng");
    ok(nosub_lang_preferred("ro") && nosub_lang_preferred("ron"), "Romanian aliases match preferred rum/ron");
    ok(!nosub_lang_preferred("eng") && !nosub_lang_preferred("spa"), "non-preferred languages do not match"); }

  ok(!nosubok_has("tt1234567"), "unknown title is not on the allowlist");
  nosubok_add("tt1234567:1:2");
  ok(nosubok_has("tt1234567"), "confirming an episode remembers the title id");
  ok(nosubok_has("tt1234567:2:3"), "another episode of the same title is remembered");
  ok(strstr(store_get("nosubOkIds", ""), "tt1234567") != NULL, "allowlist is persisted in app storage");
  ok(!nosubok_has("tt9999999"), "a different title is not remembered");
  nosubok_add("tt1234567");
  ok(nosubok_count() == 1, "adding the same title twice does not duplicate");

  /* simulate a restart: the in-memory view is only the store */
  ok(nosubok_has("tt1234567"), "allowlist survives a fresh read from storage");

  Stream st[2]; memset(st, 0, sizeof st);
  snprintf(st[0].url, sizeof st[0].url, "https://cdn.example/a.mkv");
  snprintf(st[0].addon, sizeof st[0].addon, "AIOStreams");
  snprintf(st[0].name, sizeof st[0].name, "1080p BluRay");
  const char *langs[] = { "eng", "spa" };
  set_subs(st[0].url, langs, 2);
  ok(nosub_title_missing(st, 1, 1), "title with only non-preferred carried subs is missing");
  ok(nosub_stream_missing(&st[0]), "stream with only non-preferred subs is missing");
  ok(!nosub_title_missing(st, 1, 0), "Play is not treated as missing before streams finish");

  const char *oklangs[] = { "eng", "ron" };
  set_subs(st[0].url, oklangs, 2);
  ok(!nosub_title_missing(st, 1, 1), "a preferred-language subtitle keeps Play as a normal start");
  ok(!nosub_stream_missing(&st[0]), "stream with a preferred language is not missing");

  set_subs("other", langs, 2);
  ok(!nosub_title_missing(st, 1, 1), "no carried list stays available (addon subs may still exist)");

  NosubSnap snap; nosub_snap_clear(&snap);
  set_subs(st[0].url, langs, 2);
  nosub_snap_from_stream(&snap, &st[0]);
  ok(snap.total_subtitles == 2, "snapshot counts returned subtitles");
  ok(snap.navail == 2, "snapshot lists available languages");
  ok(!strcmp(nosub_reason(0, snap.total_subtitles), "only_non_preferred_languages"), "reason when other languages came back");
  ok(!strcmp(nosub_reason(0, 0), "no_subtitles_returned"), "reason when none were returned");
  ok(!strcmp(nosub_reason(1, 0), "addon_error_or_timeout"), "reason when lookup failed or timed out");

  char safe[64];
  nosub_safe_name("1080p BluRay", "AIOStreams", safe, sizeof safe);
  ok(!strcmp(safe, "1080p BluRay"), "plain source name is kept");
  nosub_safe_name("https://real-debrid.com/d/ABCDEF/movie.mkv?token=SECRET", "AIOStreams", safe, sizeof safe);
  ok(!strcmp(safe, "AIOStreams") && !strstr(safe, "SECRET") && !strstr(safe, "http"), "debrid URL and token never go into source_name");

  NosubUiSt s; nosubui_st_reset(&s);
  ok(!nosubui_st_visible(&s, 1, 0), "closed popup is not visible");
  nosubui_st_open(&s);
  ok(s.open && s.focus == 0, "popup opens with Da, continuă focused");
  ok(nosubui_st_visible(&s, 1, 0), "popup renders on the detail screen");
  ok(!nosubui_st_visible(&s, 0, 0), "popup never renders off the detail screen");
  ok(nosubui_st_visible(&s, 1, 1), "popup renders over the player on the detail screen");
  ok(nosubui_st_visible(&s, 0, 1), "popup renders over the player from any entry point");

  nosubui_st_move(&s, 1);
  ok(s.focus == 1, "D-pad moves to Anulează");
  nosubui_st_move(&s, -1);
  ok(s.focus == 0, "D-pad moves back to Da, continuă");

  nosubui_st_cancel(&s);
  ok(!s.open, "Anulează / Back closes the popup");
  ok(s.restore_play, "cancel asks to restore Play focus");
  ok(!nosubui_st_visible(&s, 1, 0), "cancelled popup is not drawn");

  nosubui_st_open(&s);
  nosubui_st_confirm(&s);
  ok(!s.open, "Da, continuă closes the popup before playback");
  ok(!s.restore_play, "confirm does not steal focus back to Play");
  ok(!nosubui_st_visible(&s, 1, 0), "confirmed popup is gone on detail");

  nosubui_st_open(&s);
  nosubui_st_leave(&s);
  ok(!s.open, "leaving the detail screen closes the popup");
  ok(!nosubui_st_visible(&s, 0, 0), "popup cannot stay stuck on Home");

  nosubui_st_open(&s);
  nosubui_st_confirm(&s);
  nosubui_st_leave(&s);
  ok(!s.open, "returning from playback leaves the popup closed");
  ok(!nosubui_st_visible(&s, 1, 0), "detail after playback does not revive the popup");

  /* Play stays conceptually enabled: missing subs never flip a disable flag here */
  only = 1; set_subs(st[0].url, langs, 2);
  ok(nosub_title_missing(st, 1, 1), "missing preferred subs is a confirm case, not a disable");

  /* TV series episode: addon lists empty or timed out, zero preferred languages */
  {
    NosubPlay p; nosub_play_arm(&p, "tt7654321", "tt7654321:2:5", 10.0);
    ok(nosub_play_decide(&p, 0, 0, 11.0) == 0, "series episode waits while subtitle lists are still loading");
    ok(nosub_lists_settled(0, 0, 1, 0.4), "empty addon lists count as settled once embedded tracks are known");
    ok(nosub_play_decide(&p, 0, 1, 11.2) == 2, "series episode with empty subtitle lists is missing after settle");
    ok(nosub_play_decide(&p, 0, 1, 11.3) == 0, "missing decision fires once per playback of that episode");

    nosub_play_arm(&p, "tt1111111", "tt1111111:1:1", 20.0);
    ok(!nosub_lists_settled(1, 1, 0, 2.0), "still loading before the settle timer");
    ok(nosub_lists_settled(1, 1, 0, 3.8), "settle timer fires at 3.8 s even if addons never answer");
    ok(nosub_play_decide(&p, 0, 0, 23.9) == 2, "timeout with no subtitle response is treated as missing");

    nosub_play_arm(&p, "tt2222222", "tt2222222:1:1", 30.0);
    const char *hit[] = { "spa", "ron" };
    ok(nosub_any_preferred(hit, 2), "embedded or external ron matches preferred languages");
    ok(nosub_play_decide(&p, 1, 1, 30.2) == 1, "a preferred-language subtitle skips the missing popup");

    nosub_play_arm(&p, "tmdb:1399", "tmdb:1399:2:5", 40.0);
    ok(nosub_play_decide(&p, 0, 1, 40.1) == 2, "tmdb series episode with zero preferred subtitles is missing");
    ok(!strcmp(nosub_reason(0, 0), "no_subtitles_returned"), "empty series response reason is no_subtitles_returned");
    ok(!strcmp(nosub_reason(1, 0), "addon_error_or_timeout"), "timed-out series response reason is addon_error_or_timeout");
  }

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all nosub popup/allowlist tests passed\n");
  return 0;
}
