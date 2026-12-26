#include "core/preflang.h"
#include "core/store.h"
#include <stdio.h>
#include <string.h>
static int fails;
#define CHECK(c, m) do { if (!(c)) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); } while (0)
int main(void) {
  store_set("subsLang", "eng");
  preflang_ensure();
  CHECK(preflang_count() >= 1, "min 1");
  CHECK(preflang_set_slot(0, "rum"), "set first");
  CHECK(!preflang_set_slot(0, ""), "cannot clear last");
  CHECK(preflang_set_slot(1, "eng"), "second");
  CHECK(preflang_set_slot(2, "fre"), "third");
  CHECK(preflang_count() == 3, "max 3 slots");
  CHECK(!preflang_set_slot(3, "ger"), "no fourth");
  CHECK(preflang_has("ro") && preflang_has("ron") && preflang_has("rum"), "ro/ron/rum");
  CHECK(preflang_has("en") && preflang_has("eng"), "en/eng");
  preflang_set_only(1);
  CHECK(preflang_only(), "only preferred on");
  SubEntry e[2]; memset(e, 0, sizeof e); snprintf(e[0].lang, sizeof e[0].lang, "ger"); snprintf(e[1].lang, sizeof e[1].lang, "ron");
  CHECK(!preflang_list_ok(e, 1), "german filtered");
  CHECK(preflang_list_ok(e, 2), "romanian kept");
  Stream s; memset(&s, 0, sizeof s); s.nsubs = 1; snprintf(s.filename, sizeof s.filename, "rum");
  CHECK(preflang_stream_ok(&s), "stream with rum");
  snprintf(s.filename, sizeof s.filename, "ger");
  CHECK(!preflang_stream_ok(&s), "stream with ger grayed");
  char msg[160]; preflang_missing_text(msg, sizeof msg);
  CHECK(strstr(msg, "No subtitles found in") != NULL, "EN missing text");
  preflang_set_slot(2, "");
  CHECK(preflang_count() == 2, "can drop third");
  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all preflang tests passed\n"); return 0;
}
