/* Preferred subtitle languages: bounds, code matching, source filter, message. */
#include <stdio.h>
#include <string.h>
#include "core/subpref.h"
#include "core/subs.h"

static int fails;
static void ok(int cond, const char *msg) { if (!cond) { fprintf(stderr, "FAIL %s\n", msg); fails++; } else printf("ok %s\n", msg); }

/* the app's matcher, enough for the codes the tests use */
const char *subs_lang_canon(const char *code, char *out, size_t cap) {
  char k[16]; size_t i = 0;
  for (; code && code[i] && code[i] != '-' && code[i] != '_' && i + 1 < sizeof k; i++) k[i] = (char)((code[i] >= 'A' && code[i] <= 'Z') ? code[i] + 32 : code[i]);
  k[i] = 0;
  const char *a = k;
  if (!strcmp(k, "en") || !strcmp(k, "eng") || !strcasecmp(code, "english")) a = "eng";
  else if (!strcmp(k, "ro") || !strcmp(k, "ron") || !strcmp(k, "rum") || !strcasecmp(code, "romanian") || !strcasecmp(code, "română")) a = "rum";
  snprintf(out, cap, "%s", a); return out;
}
int subs_lang_match(const char *a, const char *b) { char x[16], y[16]; if (!a || !b || !*a || !*b) return 0; return !strcmp(subs_lang_canon(a, x, sizeof x), subs_lang_canon(b, y, sizeof y)); }
const char *subs_lang_name(const char *code) { char k[16]; subs_lang_canon(code, k, sizeof k); if (!strcmp(k, "rum")) return "Romanian"; if (!strcmp(k, "eng")) return "English"; return NULL; }
const char *store_get(const char *k, const char *d) { (void)k; return d; }
void store_set(const char *k, const char *v) { (void)k; (void)v; }
int store_bool(const char *k, int d) { (void)k; return d; }
const char *i18n_lang(void) { return "en"; }
const char *T(const char *en) { return en; }
void toast(const char *m, int ms, const char *k) { (void)m; (void)ms; (void)k; }
void subs_list(const char *t, const char *v, void (*cb)(SubEntry *, int, int, void *), void *ud) { (void)t; (void)v; (void)cb; (void)ud; }
void subs_find(const SubQuery *q, const SubEntry *own, int n, void (*cb)(SubEntry *, int, int, int, void *), void *ud) { (void)q; (void)own; (void)n; (void)cb; (void)ud; }
void subs_pump(void) {}
unsigned sb_streams_ex(const char *t, const char *v, StreamPartCb p, StreamDoneCb d, StreamAnsCb a, void *ud) { (void)t; (void)v; (void)p; (void)d; (void)a; (void)ud; return 1; }
int sb_stream_subs(const Stream *s, SubEntry **out) { (void)s; *out = NULL; return 0; }

int main(void) {
  char list[3][8]; int n = 0;
  ok(subpref_list_toggle(list, &n, "rum") == 1 && n == 1, "first language is kept");
  ok(subpref_list_toggle(list, &n, "rum") == 0 && n == 1, "the last language cannot be removed");
  ok(subpref_list_toggle(list, &n, "eng") == 1 && n == 2, "a second language is kept");
  ok(subpref_list_toggle(list, &n, "fre") == 1 && n == 3, "a third language is kept");
  ok(subpref_list_toggle(list, &n, "ger") == 0 && n == 3, "a fourth language is refused");
  ok(subpref_list_toggle(list, &n, "eng") == 1 && n == 2, "a language other than the last can be removed");

  const char *pref[] = { "rum", "eng" };
  ok(subpref_lang_in("ro", pref, 2), "ro matches Romanian");
  ok(subpref_lang_in("ron", pref, 2), "ron matches Romanian");
  ok(subpref_lang_in("rum", pref, 2), "rum matches Romanian");
  ok(subpref_lang_in("ro-RO", pref, 2), "ro-RO matches Romanian");
  ok(subpref_lang_in("Romanian", pref, 2), "the name Romanian matches");
  ok(subpref_lang_in("română", pref, 2), "the name română matches");
  ok(subpref_lang_in("en", pref, 2) && subpref_lang_in("eng", pref, 2) && subpref_lang_in("English", pref, 2), "English codes and name match");
  ok(!subpref_lang_in("fre", pref, 2) && !subpref_lang_in("French", pref, 2), "another language does not match");

  ok(subpref_source_ok(0, 1, 0, 0) == 1, "filter off leaves every source selectable");
  ok(subpref_source_ok(1, 0, 0, 0) == 1, "while lookup is open a source stays selectable");
  ok(subpref_source_ok(1, 1, 1, 0) == 1, "an item subtitle in a preferred language keeps the source");
  ok(subpref_source_ok(1, 1, 0, 1) == 1, "a stream subtitle in a preferred language keeps the source");
  ok(subpref_source_ok(1, 1, 0, 0) == 0, "a source with no preferred subtitle is disabled");
  ok(subpref_all_blocked(1, 1, 1, 0) == 1, "every source disabled is the grayed-out state");
  ok(subpref_all_blocked(1, 1, 0, 0) == 0, "the grayed-out state waits until streams are in");
  ok(subpref_all_blocked(1, 0, 1, 0) == 0, "the grayed-out state waits until subtitle lookup finishes");
  ok(subpref_all_blocked(0, 1, 1, 0) == 0, "filter off never grays the title out");
  ok(subpref_all_blocked(1, 1, 1, 1) == 0, "one playable source is enough");

  char msg[200];
  const char *one[] = { "română" };
  const char *two[] = { "română", "engleză" };
  const char *three[] = { "Romanian", "English", "French" };
  subpref_missing_fmt(msg, sizeof msg, one, 1, 1);
  ok(!strcmp(msg, "Nu s-au găsit subtitrări în limba română"), "Romanian message with one language");
  subpref_missing_fmt(msg, sizeof msg, two, 2, 1);
  ok(!strcmp(msg, "Nu s-au găsit subtitrări în limba română, engleză"), "Romanian message with two languages");
  subpref_missing_fmt(msg, sizeof msg, three, 3, 0);
  ok(!strcmp(msg, "No subtitles found in Romanian, English, French"), "English message with three languages");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all passed\n"); return 0;
}
