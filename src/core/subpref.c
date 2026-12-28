#include "core/subpref.h"
#include "core/subs.h"
#include "core/store.h"
#include "core/i18n.h"
#include "core/app.h"
#include "core/addons.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>

static const char *RO_NAME[][2] = {
  { "eng", "engleză" }, { "rum", "română" }, { "fre", "franceză" }, { "spa", "spaniolă" }, { "spl", "spaniolă (LA)" },
  { "ger", "germană" }, { "ita", "italiană" }, { "por", "portugheză" }, { "pob", "portugheză (BR)" }, { "rus", "rusă" },
  { "tur", "turcă" }, { "pol", "poloneză" }, { "dut", "olandeză" }, { "gre", "greacă" }, { "swe", "suedeză" },
  { "heb", "ebraică" }, { "hin", "hindi" }, { "jpn", "japoneză" }, { "kor", "coreeană" }, { "chi", "chineză" },
  { "zht", "chineză tradițională" }, { "ara", "arabă" }, { NULL, NULL }
};
static const char *EN_NAME[][2] = {
  { "eng", "English" }, { "rum", "Romanian" }, { "fre", "French" }, { "spa", "Spanish" }, { "spl", "Spanish (LA)" },
  { "ger", "German" }, { "ita", "Italian" }, { "por", "Portuguese" }, { "pob", "Portuguese (BR)" }, { "rus", "Russian" },
  { "tur", "Turkish" }, { "pol", "Polish" }, { "dut", "Dutch" }, { "gre", "Greek" }, { "swe", "Swedish" },
  { "heb", "Hebrew" }, { "hin", "Hindi" }, { "jpn", "Japanese" }, { "kor", "Korean" }, { "chi", "Chinese" },
  { "zht", "Chinese (traditional)" }, { "ara", "Arabic" }, { NULL, NULL }
};

static char codes[SUBPREF_MAX][8];
static int ncodes, loaded;
static void subpref_forget(void);

static void canon(const char *in, char *out, size_t cap) {
  subs_lang_canon(in, out, cap);
  if (!out[0] && in) snprintf(out, cap, "%s", in);
}
static int name_is(const char *lang, const char *name) {
  if (!lang || !name) return 0;
  while (*lang == ' ') lang++;
  return !strcasecmp(lang, name);
}
static int lang_matches_code(const char *lang, const char *code) {
  if (!lang || !*lang || !code || !*code) return 0;
  if (subs_lang_match(lang, code)) return 1;
  const char *en = NULL, *ro = NULL;
  for (int i = 0; EN_NAME[i][0]; i++) if (!strcmp(EN_NAME[i][0], code)) en = EN_NAME[i][1];
  for (int i = 0; RO_NAME[i][0]; i++) if (!strcmp(RO_NAME[i][0], code)) ro = RO_NAME[i][1];
  if (en && name_is(lang, en)) return 1;
  if (ro && name_is(lang, ro)) return 1;
  const char *nm = subs_lang_name(code);
  if (nm && name_is(lang, nm)) return 1;
  return 0;
}

static void save_list(void) {
  char buf[40] = "";
  for (int i = 0; i < ncodes; i++) { size_t l = strlen(buf); snprintf(buf + l, sizeof buf - l, "%s%s", l ? "," : "", codes[i]); }
  store_set("subsPrefLangs", buf);
}
static void load_list(void) {
  ncodes = 0;
  const char *s = store_get("subsPrefLangs", "");
  char tmp[64]; snprintf(tmp, sizeof tmp, "%s", s ? s : "");
  for (char *p = tmp; *p && ncodes < SUBPREF_MAX; ) {
    char *c = strchr(p, ','); if (c) *c = 0;
    while (*p == ' ') p++;
    char k[8]; canon(p, k, sizeof k);
    int dup = 0; for (int i = 0; i < ncodes; i++) if (!strcmp(codes[i], k)) dup = 1;
    if (k[0] && !dup) snprintf(codes[ncodes++], sizeof codes[0], "%s", k);
    if (!c) break; p = c + 1;
  }
  if (!ncodes) {
    const char *one = store_get("subsLang", "");
    char k[8];
    if (one && *one) canon(one, k, sizeof k);
    else snprintf(k, sizeof k, "%s", !strcmp(i18n_lang(), "ro") ? "rum" : "eng");
    if (!k[0]) snprintf(k, sizeof k, "eng");
    snprintf(codes[0], sizeof codes[0], "%s", k); ncodes = 1;
    save_list();
  }
  loaded = 1;
}
void subpref_ensure(void) { if (!loaded) load_list(); }
int subpref_only(void) { return store_bool("subsOnlyPref", 0); }
int subpref_count(void) { subpref_ensure(); return ncodes; }
const char *subpref_code(int i) { subpref_ensure(); return i >= 0 && i < ncodes ? codes[i] : ""; }
int subpref_has(const char *code) {
  subpref_ensure(); char k[8]; canon(code, k, sizeof k);
  for (int i = 0; i < ncodes; i++) if (!strcmp(codes[i], k) || lang_matches_code(code, codes[i])) return 1;
  return 0;
}
int subpref_toggle(const char *code) {
  subpref_ensure();
  if (!subpref_list_toggle(codes, &ncodes, code)) return 0;
  save_list(); subpref_forget(); return 1;
}
int subpref_lang_in(const char *lang, const char *const *list, int n) {
  for (int i = 0; i < n; i++) if (lang_matches_code(lang, list[i])) return 1;
  return 0;
}
int subpref_lang_ok(const char *lang) {
  if (!subpref_only()) return 1;
  subpref_ensure();
  const char *list[SUBPREF_MAX];
  for (int i = 0; i < ncodes; i++) list[i] = codes[i];
  return subpref_lang_in(lang, list, ncodes);
}
int subpref_list_toggle(char list[][8], int *n, const char *code) {
  char k[8]; canon(code, k, sizeof k); if (!k[0] || !n) return 0;
  int at = -1; for (int i = 0; i < *n; i++) if (!strcmp(list[i], k)) at = i;
  if (at >= 0) {
    if (*n <= 1) return 0;
    memmove(list[at], list[at + 1], (size_t)(*n - at - 1) * sizeof list[0]);
    (*n)--; return 1;
  }
  if (*n >= SUBPREF_MAX) return 0;
  snprintf(list[*n], 8, "%s", k); (*n)++; return 1;
}
static const char *shown_name(const char *code, int romanian) {
  if (romanian) for (int i = 0; RO_NAME[i][0]; i++) if (!strcmp(RO_NAME[i][0], code)) return RO_NAME[i][1];
  const char *en = subs_lang_name(code);
  if (!en) for (int i = 0; EN_NAME[i][0]; i++) if (!strcmp(EN_NAME[i][0], code)) en = EN_NAME[i][1];
  if (!en) return code;
  if (!romanian) return en;
  const char *tr = T(en);
  return tr && *tr ? tr : en;
}
void subpref_names(char *out, size_t cap, int romanian) {
  subpref_ensure(); out[0] = 0;
  for (int i = 0; i < ncodes; i++) {
    const char *nm = shown_name(codes[i], romanian);
    size_t l = strlen(out); snprintf(out + l, cap - l, "%s%s", l ? ", " : "", nm);
  }
}
void subpref_missing_fmt(char *out, size_t cap, const char *const *names, int n, int romanian) {
  char joined[160] = "";
  for (int i = 0; i < n && i < SUBPREF_MAX; i++) if (names[i] && names[i][0]) {
    size_t l = strlen(joined); snprintf(joined + l, sizeof joined - l, "%s%s", l ? ", " : "", names[i]);
  }
  if (romanian) snprintf(out, cap, "Nu s-au găsit subtitrări în limba %s", joined);
  else snprintf(out, cap, "No subtitles found in %s", joined);
}
void subpref_missing_msg(char *out, size_t cap) {
  int ro = !strcmp(i18n_lang(), "ro");
  const char *names[SUBPREF_MAX]; char buf[SUBPREF_MAX][48];
  subpref_ensure();
  for (int i = 0; i < ncodes; i++) { snprintf(buf[i], sizeof buf[i], "%s", shown_name(codes[i], ro)); names[i] = buf[i]; }
  subpref_missing_fmt(out, cap, names, ncodes, ro);
}
int subpref_source_ok(int filterOn, int lookupDone, int itemHas, int streamHas) {
  if (!filterOn) return 1;
  if (itemHas || streamHas) return 1;
  if (!lookupDone) return 1;
  return 0;
}
int subpref_all_blocked(int filterOn, int lookupDone, int streamsDone, int anyOk) {
  return filterOn && lookupDone && streamsDone && !anyOk;
}

/* ---- the lookup kept for the title on screen ---- */
static struct {
  char type[16], vid[SB_VID];
  unsigned gen;
  int osDone, adDone, itemHas;
  int streamsDone, streamHas, anyOk;
  int blocked;
  int subN, osN, adN, streamN, failed, nlang, naddon;
  char lang[24][8];
  char addon[12][64];
  time_t started;
} W;
static char blockedVid[SB_VID];
static void subpref_forget(void) { blockedVid[0] = 0; W.blocked = 0; W.vid[0] = 0; }

static void note_lang(const char *lang) {
  char k[8]; canon(lang, k, sizeof k);
  if (!k[0]) return;
  for (int i = 0; i < W.nlang; i++) if (!strcmp(W.lang[i], k)) return;
  if (W.nlang < 24) snprintf(W.lang[W.nlang++], sizeof W.lang[0], "%s", k);
}
static void note_addon(const char *name) {
  if (!name || !*name) return;
  for (int i = 0; i < W.naddon; i++) if (!strcmp(W.addon[i], name)) return;
  if (W.naddon < 12) snprintf(W.addon[W.naddon++], sizeof W.addon[0], "%s", name);
}
static void note_subs(SubEntry *subs, int n) {
  if (n < 0) n = 0;
  for (int i = 0; i < n; i++) {
    note_lang(subs[i].lang);
    if (subs[i].addon[0]) note_addon(subs[i].addon);
  }
}

static int item_ready(void) { return W.osDone && W.adDone; }
static void remember(void) {
  int ready = item_ready();
  int any = W.itemHas || W.streamHas || W.anyOk;
  if (subpref_all_blocked(subpref_only(), ready, W.streamsDone, any)) { W.blocked = 1; snprintf(blockedVid, sizeof blockedVid, "%s", W.vid); }
  else if (any) { W.blocked = 0; if (!strcmp(blockedVid, W.vid)) blockedVid[0] = 0; }
}
static void take_subs(SubEntry *subs, int n, int fromOs) {
  if (n < 0) n = 0;
  if (fromOs) W.osN = n; else W.adN = n;
  W.subN = W.osN + W.adN + W.streamN;
  note_subs(subs, n);
  if (subpref_only()) {
    subpref_ensure();
    const char *list[SUBPREF_MAX];
    for (int i = 0; i < ncodes; i++) list[i] = codes[i];
    for (int i = 0; i < n && !W.itemHas; i++) if (subpref_lang_in(subs[i].lang, list, ncodes)) W.itemHas = 1;
  }
  free(subs);
}
static void on_os(SubEntry *subs, int n, int ok, void *ud) {
  if ((unsigned)(uintptr_t)ud != W.gen) { free(subs); return; }
  if (!ok) W.failed = 1;
  take_subs(subs, n, 1); W.osDone = 1; remember();
}
static void on_ad(SubEntry *subs, int n, int final, int ok, void *ud) {
  if ((unsigned)(uintptr_t)ud != W.gen) { free(subs); return; }
  if (final && ok <= 0 && subs_addons_for(W.type, W.vid) > 0) W.failed = 1;
  take_subs(subs, n, 0); if (final) W.adDone = 1; remember();
}
static void on_part(StreamGroup *g, int gi, void *ud) {
  (void)gi;
  if ((unsigned)(uintptr_t)ud == W.gen) for (int i = 0; i < g->n; i++) subpref_note_stream(W.vid, &g->items[i]);
  free(g->items);
}
static void on_done(int total, void *ud) { (void)total; if ((unsigned)(uintptr_t)ud == W.gen) { W.streamsDone = 1; remember(); } }

void subpref_watch(const char *type, const char *vid) {
  if (!type || !vid || !*vid) return;
  if (W.vid[0] && !strcmp(W.vid, vid) && !strcmp(W.type, type)) return;
  memset(&W, 0, sizeof W);
  static unsigned genKeep; W.gen = ++genKeep;
  snprintf(W.type, sizeof W.type, "%s", type);
  snprintf(W.vid, sizeof W.vid, "%s", vid);
  W.started = time(NULL);
  note_addon("OpenSubtitles v3");
  { cJSON *ads = sb_addons(); const cJSON *ad;
    if (ads) cJSON_ArrayForEach(ad, ads) if (addon_serves_subs(ad, type, vid)) note_addon(addon_name(ad)); }
  if (!subpref_only()) { W.osDone = W.adDone = W.streamsDone = 1; return; }
  unsigned g = W.gen;
  subs_list(type, vid, on_os, (void *)(uintptr_t)g);
  SubQuery q; memset(&q, 0, sizeof q);
  snprintf(q.type, sizeof q.type, "%s", type); snprintf(q.vid, sizeof q.vid, "%s", vid);
  subs_find(&q, NULL, 0, on_ad, (void *)(uintptr_t)g);
  sb_streams_ex(type, vid, on_part, on_done, NULL, (void *)(uintptr_t)g);
}
void subpref_tick(void) {
  subs_pump();
  if (W.vid[0] && subpref_only() && W.started && time(NULL) - W.started > 25 && (!item_ready() || !W.streamsDone)) {
    W.failed = 1;
    W.osDone = W.adDone = W.streamsDone = 1;
    remember();
  }
}
void subpref_note_stream(const char *vid, const Stream *s) {
  if (!s || !vid || strcmp(vid, W.vid)) return;
  SubEntry *subs = NULL; int n = sb_stream_subs(s, &subs);
  int hit = 0;
  W.streamN += n < 0 ? 0 : n;
  W.subN = W.osN + W.adN + W.streamN;
  note_subs(subs, n);
  if (s->addon[0]) note_addon(s->addon);
  if (subpref_only()) {
    subpref_ensure();
    for (int i = 0; i < n && !hit; i++) for (int k = 0; k < ncodes; k++) if (lang_matches_code(subs[i].lang, codes[k])) hit = 1;
  }
  free(subs);
  if (hit) { W.streamHas = 1; W.anyOk = 1; }
  else if (!subpref_only() || W.itemHas) W.anyOk = 1;
  remember();
}
void subpref_streams_done(const char *vid) { if (vid && !strcmp(vid, W.vid)) { W.streamsDone = 1; remember(); } }
static int all_digits(const char *s) {
  if (!s || !*s) return 0;
  for (; *s; s++) if (*s < '0' || *s > '9') return 0;
  return 1;
}
void subpref_title_key(const char *idOrVid, char *out, size_t cap) {
  snprintf(out, cap, "%s", idOrVid ? idOrVid : "");
  /* tt123:2:5 and tmdb:99:2:5 keep the title id. A bare tmdb:99 stays whole. */
  char *ep = strrchr(out, ':');
  if (!ep || ep == out || !all_digits(ep + 1)) return;
  char *se = ep - 1;
  while (se > out && *se != ':') se--;
  if (*se == ':' && se > out && (ep - se - 1) > 0) {
    char season[16];
    size_t n = (size_t)(ep - se - 1);
    if (n < sizeof season) { memcpy(season, se + 1, n); season[n] = 0; if (all_digits(season)) *se = 0; }
  }
}
void subpref_video_episode(const char *vid, int *season, int *episode) {
  if (season) *season = 0;
  if (episode) *episode = 0;
  if (!vid) return;
  const char *ep = strrchr(vid, ':');
  if (!ep || !all_digits(ep + 1)) return;
  const char *se = ep - 1;
  while (se > vid && *se != ':') se--;
  if (*se != ':' || se == vid) return;
  char seasonBuf[16];
  size_t n = (size_t)(ep - se - 1);
  if (n >= sizeof seasonBuf) return;
  memcpy(seasonBuf, se + 1, n); seasonBuf[n] = 0;
  if (!all_digits(seasonBuf)) return;
  if (season) *season = atoi(seasonBuf);
  if (episode) *episode = atoi(ep + 1);
}
static int id_ok(const char *id) {
  if (!id || !*id || strlen(id) >= SB_ID) return 0;
  for (const unsigned char *p = (const unsigned char *)id; *p; p++)
    if (!isalnum(*p) && *p != '_' && *p != '-' && *p != ':') return 0;
  return 1;
}
int subpref_nosub_allowed(const char *titleId) {
  char key[SB_ID]; subpref_title_key(titleId, key, sizeof key);
  if (!id_ok(key)) return 0;
  const char *s = store_get("nosubAllow", "");
  size_t n = strlen(key);
  for (const char *p = s; p && *p; ) {
    const char *c = strchr(p, ',');
    size_t m = c ? (size_t)(c - p) : strlen(p);
    if (m == n && !strncmp(p, key, n)) return 1;
    if (!c) break;
    p = c + 1;
  }
  return 0;
}
void subpref_nosub_allow(const char *titleId) {
  char key[SB_ID]; subpref_title_key(titleId, key, sizeof key);
  if (!id_ok(key) || subpref_nosub_allowed(key)) return;
  const char *cur = store_get("nosubAllow", "");
  char buf[8000];
  if (cur && *cur) snprintf(buf, sizeof buf, "%s,%s", cur, key);
  else snprintf(buf, sizeof buf, "%s", key);
  /* Keep the newest titles if the list grows past the stored string. */
  if (strlen(buf) >= sizeof buf - 1) {
    const char *cut = strchr(buf, ',');
    snprintf(buf, sizeof buf, "%s", cut ? cut + 1 : key);
    if (!strstr(buf, key)) {
      size_t n = strlen(buf);
      snprintf(buf + n, sizeof buf - n, "%s%s", n ? "," : "", key);
    }
  }
  store_set("nosubAllow", buf);
  store_flush();
}
int subpref_missing(const char *vid) {
  if (!subpref_only() || !vid) return 0;
  if (blockedVid[0] && !strcmp(blockedVid, vid)) return 1;
  if (!strcmp(W.vid, vid) && W.blocked) return 1;
  return 0;
}
int subpref_needs_ask(const char *vid) {
  if (!subpref_missing(vid)) return 0;
  char key[SB_ID]; subpref_title_key(vid, key, sizeof key);
  return !subpref_nosub_allowed(key);
}
int subpref_play_choice(int missing, int allowed) {
  if (!missing) return 0;
  return allowed ? 1 : 2;
}
int subpref_settle_ready(int listsDone, double elapsed, double settle) {
  if (listsDone) return 1;
  return elapsed >= settle;
}
int subpref_playback_missing(int filterOn, int preferredHit) {
  return filterOn && !preferredHit;
}
static int lookup_for(const char *vid) { return vid && W.vid[0] && !strcmp(W.vid, vid); }
int subpref_lookup_total(const char *vid) { return lookup_for(vid) ? W.subN : 0; }
int subpref_lookup_failed(const char *vid) { return lookup_for(vid) ? W.failed : 0; }
int subpref_lookup_langs(const char *vid, char out[][8], int max) {
  int n = 0; if (!lookup_for(vid) || !out || max <= 0) return 0;
  for (int i = 0; i < W.nlang && n < max; i++) snprintf(out[n++], 8, "%s", W.lang[i]);
  return n;
}
int subpref_lookup_addons(const char *vid, char out[][64], int max) {
  int n = 0; if (!lookup_for(vid) || !out || max <= 0) return 0;
  for (int i = 0; i < W.naddon && n < max; i++) snprintf(out[n++], 64, "%s", W.addon[i]);
  return n;
}
int subpref_stream_ok(const char *vid, const Stream *s) {
  if (!subpref_only()) return 1;
  if (vid && subpref_nosub_allowed(vid)) return 1;
  if (!vid || strcmp(vid, W.vid)) subpref_watch(W.type[0] ? W.type : "movie", vid);
  int streamHas = 0;
  if (s) {
    SubEntry *subs = NULL; int n = sb_stream_subs(s, &subs);
    subpref_ensure();
    for (int i = 0; i < n && !streamHas; i++) for (int k = 0; k < ncodes; k++) if (lang_matches_code(subs[i].lang, codes[k])) streamHas = 1;
    free(subs);
  }
  return subpref_source_ok(1, item_ready(), W.itemHas, streamHas);
}
int subpref_blocked(const char *vid) {
  if (!subpref_missing(vid)) return 0;
  return !subpref_nosub_allowed(vid);
}
void subpref_refuse(void) { char msg[240]; subpref_missing_msg(msg, sizeof msg); toast(msg, 3600, NULL); }
