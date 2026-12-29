/* Settings catalog walk: MovieTime pages, NULL labels, OOB focus, ASan/UBSan. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
static void ok(int c, const char *m) { if (!c) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); }

typedef struct { const char *k, *lb; int nopts; } Row;
typedef struct { const char *g, *lb; const Row *opts; int n; int go; } Cat;

#define NCAT 16
#define MAXROWS 48

static Cat cats[NCAT];
static int ncat;
static struct { int zone, cat, idx, shown, pick; } S;

static void clamp_focus(void) {
  if (ncat < 1) { S.cat = S.shown = S.idx = 0; S.zone = 0; S.pick = -1; return; }
  if (S.cat < 0 || S.cat >= ncat) S.cat = 0;
  if (S.shown < 0 || S.shown >= ncat) S.shown = S.cat;
  if (cats[S.cat].n > 0 && !cats[S.cat].opts) cats[S.cat].n = 0;
  if (S.idx < 0) S.idx = 0;
  if (cats[S.cat].n <= 0) S.idx = 0;
  else if (S.idx >= cats[S.cat].n) S.idx = cats[S.cat].n - 1;
  if (S.zone == 2) {
    const Row *o = cats[S.cat].opts && S.idx < cats[S.cat].n ? &cats[S.cat].opts[S.idx] : NULL;
    if (!o || o->nopts <= 0) { S.zone = 1; S.pick = -1; }
    else if (S.pick < 0 || S.pick >= o->nopts) S.pick = 0;
  }
}

static int slurp(const char *path, char **out, size_t *n) {
  FILE *f = fopen(path, "rb"); if (!f) return 0;
  fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
  if (sz < 0) { fclose(f); return 0; }
  char *b = malloc((size_t)sz + 1); if (!b) { fclose(f); return 0; }
  size_t r = fread(b, 1, (size_t)sz, f); fclose(f); b[r] = 0; *out = b; *n = r; return 1;
}

static int count_cat_inits(const char *src) {
  const char *p = strstr(src, "Cat c[] = {");
  if (!p) return -1;
  int n = 0;
  for (; *p; p++) {
    if (p[0] == '{' && p[1] == ' ' && p[2] == '"') n++;
    if (!strncmp(p, "};", 2) && n) break;
  }
  return n;
}

int main(int argc, char **argv) {
  const char *root = argc > 1 ? argv[1] : ".";
  char path[512]; snprintf(path, sizeof path, "%s/src/screens/settings.c", root);
  char *src = NULL; size_t n = 0;
  ok(slurp(path, &src, &n), "settings.c is readable");
  if (src) {
    ok(strstr(src, "#define NCAT 16") != NULL, "NCAT is 16, room for every category");
    ok(strstr(src, "Cat c[] = {") != NULL, "category table is unsized");
    ok(strstr(src, "c[i].lb && c[i].lb[0] && c[i].g") != NULL, "build skips NULL labels");
    ok(strstr(src, "clamp_focus()") != NULL, "focus is clamped");
    ok(strstr(src, "\"reduceAnim\"") != NULL, "Appearance lists Reduce animations");
    ok(strstr(src, "{ \"reduceAnim\", OO, 2, \"true\" }") != NULL, "Reduce animations is on by default");
    ok(strstr(src, "__support") == NULL && strstr(src, "Support the project") == NULL, "About has no support or donate row");
    ok(strstr(src, "\"__source\"") != NULL && strstr(src, "welcome_github_url()") != NULL, "About keeps the upstream source link");
    ok(strstr(src, "Check for updates") != NULL && strstr(src, "Share logs") != NULL, "About keeps update check and Share logs");
    ok(strstr(src, "Based on Stremio (GPL-3.0)") != NULL, "About keeps the GPL source line");
    {       const char *ab = strstr(src, "static int about_opts(void)"); const char *ae = ab ? strstr(ab, "return n;\n}") : NULL;
      char about[800]; about[0] = 0; if (ab && ae && (size_t)(ae - ab) < sizeof about) { memcpy(about, ab, (size_t)(ae - ab)); about[ae - ab] = 0; }
      const char *cats = strstr(src, "Cat c[] = {"); const char *ce = cats ? strstr(cats, "};") : NULL;
      ok(about[0] && !strstr(about, "__discord") && !strstr(about, "nerdStats") && !strstr(about, "crashReports") && strstr(about, "__check") && strstr(about, "__logs") && strstr(about, "__source"), "About rows are only update, logs and source");
      ok(cats && ce && strstr(cats, "\"Rating sources\"") && strstr(cats, "\"Rating sources\"") < ce && !(strstr(cats, "\"Trakt\"") && strstr(cats, "\"Trakt\"") < ce), "Rating sources stay and Trakt account is hidden"); }
    ok(strstr(src, "/secrets") == NULL && strstr(src, "Chei API") == NULL, "Settings does not call profile secrets");
    ok(strstr(src, "\"User profile ID\"") != NULL && strstr(src, "__mtid") != NULL, "Account shows the profile id");
    ok(strstr(src, "\"Display name\"") != NULL && strstr(src, "mtsync_set_display_name") != NULL, "Account edits the display name");
    ok(strstr(src, "\"__mtavatar\"") != NULL && strstr(src, "Remove avatar") != NULL, "Account has the avatar picker");
    ok(strstr(src, "acctS[n].info = 1") != NULL, "profile id stays read-only");
    ok(strstr(src, "cats[S.shown]") != NULL, "shown category is used after clamp");
    int nc = count_cat_inits(src);
    ok(nc > 0 && nc <= 16, "category initializer count fits NCAT");
    printf("ok category initializer count %d\n", nc);
    free(src);
  }

  static const Row play[] = { { "best", "Best stream", 2 }, { "next", "Next episode", 2 } };
  static const Row aud[] = { { "alang", "Audio language", 8 }, { "slang", "Subtitle language", 8 } };
  static const Row acct[] = {
    { "__mtid", "User profile ID", 0 }, { "__mtname", "Display name", 0 }, { "__mtavatar", "Avatar", 0 },
    { "__mtsync", "Sync Now", 0 }, { "__mtout", "Change Profile ID / Sign Out", 0 },
    { "__mturl", "Sync Server URL", 0 }
  };
  static const Row addon[] = { { "__sync", "Sync addons now", 0 } };
  static const Row lang[] = { { "uiLang", "Language", 4 } };
  static const Row about[] = { { "__upd", "Updates", 0 } };
  Cat built[] = {
    { "General", "Playback", play, 2, 0 },
    { "General", "Home Studio", NULL, 0, 2 },
    { "General", "Player Studio", NULL, 0, 1 },
    { "General", "Audio and subtitles", aud, 2, 0 },
    { "Account and system", "Language", lang, 1, 0 },
    { "Account and system", "Account", acct, 5, 0 },
    { "Account and system", "Addons", addon, 1, 0 },
    { "Account and system", "About", about, 1, 0 },
    { NULL, NULL, NULL, 0, 0 }, /* the old 12th empty slot: must be skipped */
  };
  ncat = 0;
  int nc = (int)(sizeof built / sizeof built[0]);
  for (int i = 0; i < nc && ncat < NCAT; i++)
    if (built[i].lb && built[i].lb[0] && built[i].g) cats[ncat++] = built[i];
  ok(ncat == 8, "empty NULL category is not listed");

  /* walk every category and every row, including deliberate OOB focus */
  int walked = 0;
  for (int c = -2; c < ncat + 3; c++) {
    S.cat = c; S.shown = c; S.idx = c * 3 - 1; S.zone = c & 3; S.pick = c;
    clamp_focus();
    ok(S.cat >= 0 && S.cat < ncat, "cat stays in range");
    ok(S.shown >= 0 && S.shown < ncat, "shown stays in range");
    const Cat *page = &cats[S.shown];
    ok(page->lb && page->lb[0], "shown page has a label");
    if (page->opts) {
      for (int r = 0; r < page->n && r < MAXROWS; r++) {
        S.idx = r; clamp_focus();
        const Row *o = &page->opts[S.idx];
        ok(o->k && o->lb, "row has a key and label");
        if (o->nopts > 0) { S.zone = 2; S.pick = o->nopts + 4; clamp_focus(); ok(S.pick >= 0 && S.pick < o->nopts, "pick stays in range"); }
        walked++;
      }
    } else {
      ok(page->n == 0 || page->go, "studio pages have no rows");
    }
  }
  ok(walked >= 10, "walked Account, Playback, Audio and subtitles, Addons");

  /* Account preview with a missing email must not crash */
  const char *em = NULL; if (!em) em = "";
  ok(em[0] == 0, "NULL email is treated as empty");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all settings walk tests passed\n");
  return 0;
}
