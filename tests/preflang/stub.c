#include "core/store.h"
#include "core/subs.h"
#include "core/i18n.h"
#include "core/stremio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
static char kv[16][2][64]; static int nk;
static char *slot(const char *k) { for (int i = 0; i < nk; i++) if (!strcmp(kv[i][0], k)) return kv[i][1]; if (nk < 16) { snprintf(kv[nk][0], 64, "%s", k); kv[nk][1][0] = 0; return kv[nk++][1]; } return kv[0][1]; }
const char *store_get(const char *key, const char *def) { char *s = slot(key); return s[0] ? s : def; }
void store_set(const char *key, const char *value) { snprintf(slot(key), 64, "%s", value ? value : ""); }
const char *i18n_lang(void) { return "en"; }
const char *subs_lang_canon(const char *code, char *out, size_t cap) {
  if (!code) { out[0] = 0; return out; }
  if (!strcasecmp(code, "ro") || !strcasecmp(code, "ron") || !strcasecmp(code, "rum") || !strcasecmp(code, "Romanian")) snprintf(out, cap, "rum");
  else if (!strcasecmp(code, "en") || !strcasecmp(code, "eng") || !strcasecmp(code, "en-US") || !strcasecmp(code, "English")) snprintf(out, cap, "eng");
  else snprintf(out, cap, "%s", code);
  return out;
}
int subs_lang_match(const char *a, const char *b) { char x[16], y[16]; return !strcmp(subs_lang_canon(a, x, sizeof x), subs_lang_canon(b, y, sizeof y)); }
const char *subs_lang_name(const char *code) {
  char k[16]; subs_lang_canon(code, k, sizeof k);
  if (!strcmp(k, "rum")) return "Romanian"; if (!strcmp(k, "eng")) return "English"; return code;
}
int sb_stream_subs(const Stream *s, SubEntry **out) {
  *out = NULL; if (!s || !s->nsubs) return 0;
  *out = calloc(1, sizeof **out); snprintf((*out)[0].lang, sizeof (*out)[0].lang, "%s", s->filename[0] ? s->filename : "eng");
  return 1;
}
