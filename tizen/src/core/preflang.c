#include "core/preflang.h"
#include "core/store.h"
#include "core/subs.h"
#include "core/i18n.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *slot_key(int slot) {
  return slot == 0 ? "subsPref1" : slot == 1 ? "subsPref2" : "subsPref3";
}

void preflang_ensure(void) {
  const char *a = store_get("subsPref1", "");
  if (!a[0]) {
    const char *d = store_get("subsLang", "eng");
    store_set("subsPref1", d && d[0] ? d : "eng");
  }
}

int preflang_only(void) { preflang_ensure(); return !strcmp(store_get("subsOnlyPref", "false"), "true"); }

int preflang_count(void) {
  preflang_ensure(); int n = 0;
  for (int i = 0; i < PREF_MAX; i++) if (store_get(slot_key(i), "")[0]) n++;
  return n < 1 ? 1 : n;
}
const char *preflang_at(int i) {
  preflang_ensure();
  if (i < 0 || i >= PREF_MAX) return "";
  return store_get(slot_key(i), i == 0 ? "eng" : "");
}
int preflang_has(const char *lang) {
  if (!lang || !*lang) return 0;
  preflang_ensure();
  for (int i = 0; i < PREF_MAX; i++) {
    const char *p = store_get(slot_key(i), "");
    if (p[0] && subs_lang_match(lang, p)) return 1;
  }
  return 0;
}
int preflang_set_slot(int slot, const char *code) {
  preflang_ensure();
  if (slot < 0 || slot >= PREF_MAX) return 0;
  if (slot == 0 && (!code || !code[0] || !strcmp(code, "none") || !strcmp(code, "off"))) return 0; /* min 1 */
  if (!code || !code[0] || !strcmp(code, "none") || !strcmp(code, "off")) { store_set(slot_key(slot), ""); return 1; }
  /* max 3 is the slot count; refuse a 4th by ignoring unknown slots */
  store_set(slot_key(slot), code);
  return 1;
}
int preflang_set_only(int on) { store_set("subsOnlyPref", on ? "true" : "false"); return 1; }

int preflang_list_ok(const SubEntry *e, int n) {
  if (!preflang_only()) return 1;
  if (!e || n <= 0) return 0;
  for (int i = 0; i < n; i++) if (preflang_has(e[i].lang) || preflang_has(e[i].name)) return 1;
  return 0;
}
int preflang_stream_ok(const Stream *s) {
  if (!preflang_only()) return 1;
  if (!s) return 0;
  SubEntry *e = NULL; int n = sb_stream_subs(s, &e);
  int ok = 0;
  if (n > 0) ok = preflang_list_ok(e, n);
  free(e);
  if (ok) return 1;
  /* no carried list: look at the name/title for a language tag as a last hint */
  if (s->nsubs <= 0 && n <= 0) return 1; /* unknown: keep enabled until lists arrive */
  return 0;
}

void preflang_missing_text(char *out, size_t cap) {
  preflang_ensure();
  char names[3][64]; int n = 0;
  for (int i = 0; i < PREF_MAX; i++) {
    const char *c = preflang_at(i); if (!c[0]) continue;
    const char *nm = subs_lang_name(c); snprintf(names[n++], 64, "%s", nm ? nm : c);
  }
  int ro = i18n_lang() && !strcmp(i18n_lang(), "ro");
  if (n <= 1) snprintf(out, cap, ro ? "Nu s-au găsit subtitrări în limba %s" : "No subtitles found in %s", n ? names[0] : "");
  else if (n == 2) snprintf(out, cap, ro ? "Nu s-au găsit subtitrări în limba %s, %s" : "No subtitles found in %s, %s", names[0], names[1]);
  else snprintf(out, cap, ro ? "Nu s-au găsit subtitrări în limba %s, %s, %s" : "No subtitles found in %s, %s, %s", names[0], names[1], names[2]);
}
