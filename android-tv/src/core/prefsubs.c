#include "core/prefsubs.h"
#include "core/store.h"
#include "core/subs.h"
#include "core/i18n.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *slot_key(int i) { return i == 0 ? "prefSub1" : i == 1 ? "prefSub2" : "prefSub3"; }

void prefsubs_ensure(void) {
  const char *a = store_get("prefSub1", "");
  if (!a[0]) {
    const char *d = store_get("subsLang", "eng");
    store_set("prefSub1", d[0] ? d : "eng");
  }
}

int prefsubs_only(void) { return !strcmp(store_get("prefSubsOnly", "false"), "true"); }

int prefsubs_count(void) {
  prefsubs_ensure();
  int n = 0;
  for (int i = 0; i < 3; i++) if (store_get(slot_key(i), "")[0]) n++;
  return n < 1 ? 1 : n > 3 ? 3 : n;
}

const char *prefsubs_at(int i) {
  prefsubs_ensure();
  if (i < 0 || i > 2) return "";
  return store_get(slot_key(i), i == 0 ? "eng" : "");
}

int prefsubs_ok(const char *lang) {
  if (!prefsubs_only()) return 1;
  if (!lang || !*lang) return 0;
  prefsubs_ensure();
  for (int i = 0; i < 3; i++) {
    const char *p = store_get(slot_key(i), "");
    if (p[0] && subs_lang_match(lang, p)) return 1;
  }
  return 0;
}

int prefsubs_set_slot(int i, const char *code) {
  if (i < 0 || i > 2) return 0;
  prefsubs_ensure();
  char cur[3][24]; int n = 0;
  for (int k = 0; k < 3; k++) snprintf(cur[k], sizeof cur[k], "%s", store_get(slot_key(k), ""));
  if (!code) code = "";
  /* refuse clearing the last remaining language */
  if (!code[0]) {
    int others = 0; for (int k = 0; k < 3; k++) if (k != i && cur[k][0]) others++;
    if (!others) return 0;
  } else {
    /* refuse a fourth distinct language */
    int have = 0, dup = 0;
    for (int k = 0; k < 3; k++) if (cur[k][0]) { have++; if (subs_lang_match(cur[k], code)) dup = 1; }
    if (!cur[i][0] && have >= 3 && !dup) return 0;
  }
  store_set(slot_key(i), code);
  (void)n;
  return 1;
}

void prefsubs_set_only(int on) { store_set("prefSubsOnly", on ? "true" : "false"); }

int prefsubs_list_ok(const SubEntry *subs, int n) {
  if (!prefsubs_only()) return 1;
  for (int i = 0; i < n; i++) if (prefsubs_ok(subs[i].lang)) return 1;
  return 0;
}

int prefsubs_stream_ok(const Stream *s) {
  if (!prefsubs_only()) return 1;
  if (!s) return 0;
  SubEntry *subs = NULL; int n = sb_stream_subs(s, &subs);
  /* no carried list: addon subtitles may still exist, so the source stays available */
  int ok = n <= 0 || prefsubs_list_ok(subs, n);
  free(subs);
  return ok;
}

void prefsubs_missing_text(char *out, size_t cap) {
  prefsubs_ensure();
  char names[3][64]; int n = 0;
  for (int i = 0; i < 3; i++) {
    const char *c = store_get(slot_key(i), ""); if (!c[0]) continue;
    const char *nm = subs_lang_name(c); snprintf(names[n++], sizeof names[0], "%s", nm ? T(nm) : c);
  }
  if (n <= 0) { snprintf(names[0], sizeof names[0], "%s", T("English")); n = 1; }
  int ro = i18n_lang() && !strcmp(i18n_lang(), "ro");
  if (n == 1) snprintf(out, cap, ro ? "Nu s-au găsit subtitrări în limba %s" : "No subtitles found in %s", names[0]);
  else if (n == 2) snprintf(out, cap, ro ? "Nu s-au găsit subtitrări în limba %s, %s" : "No subtitles found in %s, %s", names[0], names[1]);
  else snprintf(out, cap, ro ? "Nu s-au găsit subtitrări în limba %s, %s, %s" : "No subtitles found in %s, %s, %s", names[0], names[1], names[2]);
}
