#include "core/prefsubs.h"
#include "core/store.h"
#include "core/subs.h"
#include "core/i18n.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *slot_key(int i) {
  static const char *K[] = { "prefSub1", "prefSub2", "prefSub3" };
  return i >= 0 && i < PREFSUBS_MAX ? K[i] : K[0];
}
static void canon_into(const char *in, char *out, size_t cap) {
  if (!in || !*in) { out[0] = 0; return; }
  subs_lang_canon(in, out, cap);
}

void prefsubs_ensure(void) {
  char c[16];
  const char *a = store_get(slot_key(0), "");
  if (a && *a) { canon_into(a, c, sizeof c); if (strcmp(a, c)) store_set(slot_key(0), c); return; }
  const char *w = store_get("subsLang", "");
  if (w && *w) canon_into(w, c, sizeof c); else snprintf(c, sizeof c, "eng");
  store_set(slot_key(0), c);
}

int prefsubs_only(void) { prefsubs_ensure(); return !strcmp(store_get("prefSubOnly", "false"), "true"); }
void prefsubs_set_only(int on) { store_set("prefSubOnly", on ? "true" : "false"); }

int prefsubs_count(void) {
  prefsubs_ensure();
  int n = 0;
  for (int i = 0; i < PREFSUBS_MAX; i++) { const char *v = store_get(slot_key(i), ""); if (v && *v) n++; }
  return n < 1 ? 1 : n;
}
const char *prefsubs_at(int i) {
  prefsubs_ensure();
  static char buf[PREFSUBS_MAX][16];
  if (i < 0 || i >= PREFSUBS_MAX) return "";
  const char *v = store_get(slot_key(i), "");
  if (!v || !*v) { buf[i][0] = 0; return buf[i]; }
  canon_into(v, buf[i], sizeof buf[i]);
  return buf[i];
}

int prefsubs_set_slot(int slot, const char *code) {
  prefsubs_ensure();
  if (slot < 0 || slot >= PREFSUBS_MAX) return 0;
  char c[16] = "";
  if (code && *code) canon_into(code, c, sizeof c);
  if (slot == 0 && !c[0]) return 0; /* min 1 */
  /* refuse a 4th distinct language: only 3 slots exist */
  if (c[0]) {
    for (int i = 0; i < PREFSUBS_MAX; i++) if (i != slot) {
      const char *o = store_get(slot_key(i), "");
      char oc[16]; canon_into(o, oc, sizeof oc);
      if (oc[0] && !strcmp(oc, c)) { /* already chosen: clear this slot if it is optional */
        if (slot == 0) return 0;
        store_set(slot_key(slot), ""); return 1;
      }
    }
  }
  store_set(slot_key(slot), c);
  /* compact: empty slots after a hole move up, keeping min 1 */
  char keep[PREFSUBS_MAX][16]; int n = 0;
  for (int i = 0; i < PREFSUBS_MAX; i++) { const char *v = store_get(slot_key(i), ""); if (v && *v) { canon_into(v, keep[n], sizeof keep[n]); n++; } }
  if (n < 1) { prefsubs_ensure(); n = 1; snprintf(keep[0], sizeof keep[0], "%s", prefsubs_at(0)); }
  for (int i = 0; i < PREFSUBS_MAX; i++) store_set(slot_key(i), i < n ? keep[i] : "");
  return 1;
}

int prefsubs_lang_ok(const char *code) {
  if (!prefsubs_only()) return 1;
  if (!code || !*code) return 0;
  char c[16]; canon_into(code, c, sizeof c);
  for (int i = 0; i < PREFSUBS_MAX; i++) { const char *p = prefsubs_at(i); if (p[0] && subs_lang_match(c, p)) return 1; }
  return 0;
}

int prefsubs_list_has(const SubEntry *e, int n) {
  if (!prefsubs_only()) return 1;
  if (!e || n <= 0) return 0;
  for (int i = 0; i < n; i++) if (prefsubs_lang_ok(e[i].lang)) return 1;
  return 0;
}

int prefsubs_stream_ok(const Stream *s, const SubEntry *titleSubs, int nTitle, int titleKnown) {
  if (!prefsubs_only()) return 1;
  if (s && s->nsubs > 0) {
    SubEntry *own = NULL; int n = sb_stream_subs(s, &own);
    int ok = prefsubs_list_has(own, n); free(own); /* sb_stream_subs mallocs */
    if (ok) return 1;
    /* stream listed subs but none preferred */
    if (n > 0) return 0;
  }
  if (titleKnown) return prefsubs_list_has(titleSubs, nTitle);
  return 1; /* still looking: keep enabled until we know */
}

static SubEntry *titleE; static int titleN, titleKnown;
void prefsubs_title_reset(void) { free(titleE); titleE = NULL; titleN = 0; titleKnown = 0; }
void prefsubs_title_got(const SubEntry *e, int n) {
  free(titleE); titleE = NULL; titleN = 0; titleKnown = 1;
  if (e && n > 0) { titleE = malloc((size_t)n * sizeof *titleE); if (titleE) { memcpy(titleE, e, (size_t)n * sizeof *titleE); titleN = n; } }
}
int prefsubs_title_known(void) { return titleKnown; }
int prefsubs_title_ok(void) { return !prefsubs_only() || prefsubs_list_has(titleE, titleN); }
const SubEntry *prefsubs_title_subs(int *n) { if (n) *n = titleN; return titleE; }

void prefsubs_missing_msg(char *out, size_t cap) {
  prefsubs_ensure();
  const char *n1 = subs_lang_name(prefsubs_at(0)); if (!n1) n1 = prefsubs_at(0);
  const char *n2 = prefsubs_at(1)[0] ? (subs_lang_name(prefsubs_at(1)) ? subs_lang_name(prefsubs_at(1)) : prefsubs_at(1)) : "";
  const char *n3 = prefsubs_at(2)[0] ? (subs_lang_name(prefsubs_at(2)) ? subs_lang_name(prefsubs_at(2)) : prefsubs_at(2)) : "";
  int ro = !strncmp(i18n_lang(), "ro", 2);
  /* names in the UI language when we have them */
  if (ro) {
    if (n2[0] && n3[0]) snprintf(out, cap, "Nu s-au găsit subtitrări în limba %s, %s, %s", T(n1), T(n2), T(n3));
    else if (n2[0]) snprintf(out, cap, "Nu s-au găsit subtitrări în limba %s, %s", T(n1), T(n2));
    else snprintf(out, cap, "Nu s-au găsit subtitrări în limba %s", T(n1));
  } else {
    if (n2[0] && n3[0]) snprintf(out, cap, "No subtitles found in %s, %s, %s", n1, n2, n3);
    else if (n2[0]) snprintf(out, cap, "No subtitles found in %s, %s", n1, n2);
    else snprintf(out, cap, "No subtitles found in %s", n1);
  }
}
