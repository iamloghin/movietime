#include "core/prefsubs.h"
#include "core/subs.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int fails;
#define CHECK(c, m) do { if (!(c)) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); } while (0)

static char kv[16][2][64]; static int nk;
static int fk(const char *k) { for (int i = 0; i < nk; i++) if (!strcmp(kv[i][0], k)) return i; return -1; }
const char *store_get(const char *k, const char *d) { int i = fk(k); return i < 0 ? d : kv[i][1]; }
void store_set(const char *k, const char *v) { int i = fk(k); if (i < 0) { i = nk++; snprintf(kv[i][0], 64, "%s", k); } snprintf(kv[i][1], 64, "%s", v ? v : ""); }
const char *i18n_lang(void) { return "en"; }
const char *T(const char *en) { return en; }

/* tiny canon matching the app's ro/ron/rum and en/eng */
const char *subs_lang_canon(const char *code, char *out, size_t cap) {
  if (!code) { out[0] = 0; return out; }
  if (!strcasecmp(code, "ro") || !strcasecmp(code, "ron") || !strcasecmp(code, "rum") || !strcasecmp(code, "ro-RO")) snprintf(out, cap, "rum");
  else if (!strcasecmp(code, "en") || !strcasecmp(code, "eng") || !strncasecmp(code, "en-", 3)) snprintf(out, cap, "eng");
  else snprintf(out, cap, "%s", code);
  return out;
}
int subs_lang_match(const char *a, const char *b) { char x[16], y[16]; return !strcmp(subs_lang_canon(a, x, sizeof x), subs_lang_canon(b, y, sizeof y)); }
const char *subs_lang_name(const char *code) {
  char c[16]; subs_lang_canon(code, c, sizeof c);
  if (!strcmp(c, "rum")) return "Romanian"; if (!strcmp(c, "eng")) return "English"; if (!strcmp(c, "fre")) return "French";
  return code;
}
int sb_stream_subs(const Stream *s, SubEntry **out) { (void)s; *out = NULL; return 0; }

int main(void) {
  prefsubs_ensure();
  CHECK(prefsubs_count() >= 1, "min 1 language");
  CHECK(prefsubs_set_slot(0, "ro"), "set romanian");
  CHECK(!strcmp(prefsubs_at(0), "rum"), "ro canon rum");
  CHECK(prefsubs_set_slot(1, "eng"), "second language");
  CHECK(prefsubs_set_slot(2, "fre"), "third language");
  CHECK(prefsubs_count() == 3, "max 3");
  CHECK(!prefsubs_set_slot(0, ""), "cannot clear the last required slot via empty first");
  prefsubs_set_only(1);
  CHECK(prefsubs_only(), "only preferred on");
  CHECK(prefsubs_lang_ok("ron") && prefsubs_lang_ok("en") && prefsubs_lang_ok("fre"), "preferred langs kept");
  CHECK(!prefsubs_lang_ok("ger") && !prefsubs_lang_ok("deu"), "other langs filtered");
  SubEntry e[2]; memset(e, 0, sizeof e); snprintf(e[0].lang, sizeof e[0].lang, "ger"); snprintf(e[1].lang, sizeof e[1].lang, "rum");
  CHECK(prefsubs_list_has(e, 2), "list with a preferred lang");
  CHECK(!prefsubs_list_has(e, 1), "list without preferred");
  prefsubs_title_got(e, 1);
  CHECK(prefsubs_title_known() && !prefsubs_title_ok(), "title without preferred");
  char msg[200]; prefsubs_missing_msg(msg, sizeof msg);
  CHECK(strstr(msg, "No subtitles found in") && strstr(msg, "Romanian"), "EN notice");
  prefsubs_set_only(0);
  CHECK(prefsubs_lang_ok("ger"), "filter off: all langs");
  if (fails) return 1;
  printf("all preferred subtitle tests passed\n");
  return 0;
}
