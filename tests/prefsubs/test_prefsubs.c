#include "core/prefsubs.h"
#include "core/subs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static int fails;
static void ok(int c, const char *m) { if (!c) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); }

static char kv[16][2][64]; static int nkv;
static const char *getk(const char *k, const char *d) {
  for (int i = 0; i < nkv; i++) if (!strcmp(kv[i][0], k)) return kv[i][1];
  return d;
}
const char *store_get(const char *k, const char *d) { return getk(k, d); }
void store_set(const char *k, const char *v) {
  for (int i = 0; i < nkv; i++) if (!strcmp(kv[i][0], k)) { snprintf(kv[i][1], 64, "%s", v); return; }
  snprintf(kv[nkv][0], 64, "%s", k); snprintf(kv[nkv][1], 64, "%s", v); nkv++;
}
const char *i18n_lang(void) { return "en"; }
const char *T(const char *en) { return en; }

/* language helpers matching the app's aliases used in the tests */
const char *subs_lang_canon(const char *code, char *out, size_t cap) {
  const char *c = code ? code : "";
  if (!strcasecmp(c, "ro") || !strcasecmp(c, "ron") || !strcasecmp(c, "rum") || !strcasecmp(c, "ro-RO")) snprintf(out, cap, "rum");
  else if (!strcasecmp(c, "en") || !strcasecmp(c, "eng") || !strcasecmp(c, "en-US")) snprintf(out, cap, "eng");
  else snprintf(out, cap, "%s", c);
  return out;
}
int subs_lang_match(const char *a, const char *b) { char x[16], y[16]; return !strcmp(subs_lang_canon(a, x, sizeof x), subs_lang_canon(b, y, sizeof y)); }
const char *subs_lang_name(const char *code) {
  if (subs_lang_match(code, "rum")) return "Romanian";
  if (subs_lang_match(code, "eng")) return "English";
  return code;
}
int sb_stream_subs(const Stream *s, SubEntry **out) { (void)s; *out = NULL; return 0; }

int main(void) {
  nkv = 0;
  store_set("subsLang", "rum");
  prefsubs_ensure();
  ok(prefsubs_count() == 1, "min 1 language");
  ok(prefsubs_set_slot(1, "eng"), "second language");
  ok(prefsubs_count() == 2, "two languages");
  ok(prefsubs_set_slot(2, "fre"), "third language");
  ok(prefsubs_count() == 3, "max 3");
  ok(prefsubs_set_slot(0, ""), "slot 0 can clear while other languages remain");
  store_set("prefSub1", "rum"); store_set("prefSub2", ""); store_set("prefSub3", "");
  ok(!prefsubs_set_slot(0, ""), "cannot clear the last language");

  store_set("prefSub1", "rum"); store_set("prefSub2", "eng"); store_set("prefSub3", "");
  prefsubs_set_only(1);
  ok(prefsubs_only(), "filter on");
  ok(prefsubs_ok("ro") && prefsubs_ok("ron") && prefsubs_ok("rum"), "ro/ron/rum match");
  ok(prefsubs_ok("en") && prefsubs_ok("eng"), "en/eng match");
  ok(!prefsubs_ok("fre"), "French filtered out");
  prefsubs_set_only(0);
  ok(prefsubs_ok("fre"), "filter off: any language");

  prefsubs_set_only(1);
  SubEntry subs[2]; memset(subs, 0, sizeof subs);
  snprintf(subs[0].lang, sizeof subs[0].lang, "fre");
  snprintf(subs[1].lang, sizeof subs[1].lang, "ron");
  ok(prefsubs_list_ok(subs, 2), "list with Romanian");
  ok(!prefsubs_list_ok(subs, 1), "list with only French");

  char msg[200]; prefsubs_missing_text(msg, sizeof msg);
  ok(strstr(msg, "No subtitles found in") != NULL, "English missing text");
  ok(strstr(msg, "Romanian") && strstr(msg, "English"), "names the preferred languages");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all prefsubs tests passed\n");
  return 0;
}
