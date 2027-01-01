/* The release lookup matches only this package's own name for the running app id (<appid>_<x.y.z>_arm.ipk),
   so the native build is never offered another build's package. The install goes through the Homebrew
   Channel (it downloads, checks the SHA-256 and installs as root); before it starts, a small script handed to
   the Channel waits for the new version's appinfo.json and opens the app again, since nothing else in this
   process survives the install. */
#include "core/update.h"
#include <math.h>
#include "ui/glass.h"
#include "core/app.h"
#include "core/net.h"
#include "core/store.h"
#include "core/i18n.h"
#include "core/keys.h"
#include "core/hit.h"
#include "platform/plat.h"
#include "screens/settings.h"
#include "screens/player.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifndef SB_APP_ID
#define SB_APP_ID "tv.movietime.app"
#endif

#ifndef MOVIETIME_RELEASE
#define MOVIETIME_RELEASE "v2026.12.30-1"
#endif
#include "../../../shared/release_check.h"
#define UPD_GH "https://api.github.com/repos/iamloghin/movietime/releases/latest"
typedef struct { char ver[32], url[512], html[512], sha[72]; char notes[5][256]; int nnotes; } Rel;
static struct {
  char cur[32], appinfo[1200]; int read; Rel avail; int has, state; char msg[240]; unsigned serial;
  int pill, pf; double hideAt, openAt; Tween pa, slide, dot; unsigned long job; int started;
  SGlass glass; unsigned shown, glassFor; double shownAt, goAt; /* the capsule's frosted glass, baked once each time it comes out */
  int kind; struct { char lb[128], badge[48]; void (*ok)(void); int pend; } n; /* kind 1: the other notice's capsule */
} U;
static void changed(void) { U.serial++; }
static int ver_cmp(const char *a, const char *b);
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }

/* "1.0.0" from appinfo.json beside the binary (the package), or pkg/ for the Mac preview */
static void read_current(void) {
  if (U.read) return; U.read = 1;
  snprintf(U.cur, sizeof U.cur, "%s", MT_RUNNING_TAG);
  const char *cands[2] = { "%s/../appinfo.json", "%s/../pkg/appinfo.json" };
  for (int i = 0; i < 2 && !U.appinfo[0]; i++) {
    char p[1200]; snprintf(p, sizeof p, cands[i], plat_asset_dir());
    FILE *f = fopen(p, "rb"); if (!f) continue; fclose(f); snprintf(U.appinfo, sizeof U.appinfo, "%s", p);
  }
  { char w[1200], sh[1200]; snprintf(w, sizeof w, "%s/relaunch.wait", plat_data_dir()); snprintf(sh, sizeof sh, "%s/relaunch.sh", plat_data_dir()); if (access(w, F_OK)) unlink(sh); } /* the script that opened the app again after its update: done once it stops waiting */
  /* a remembered update that is now installed (or older) is forgotten */
  const char *uv = store_get("updVer", "");
  if (*uv && U.cur[0] && ver_cmp(uv, U.cur) <= 0) store_remove("updVer");
}
const char *update_current(void) { read_current(); return U.cur; }
const char *update_avail(void) { return U.has ? U.avail.ver : NULL; }
const char *update_html_url(void) { return U.has && U.avail.html[0] ? U.avail.html : ""; }
int update_note_count(void) { return U.has ? U.avail.nnotes : 0; }
const char *update_note(int i) { return U.has && i >= 0 && i < U.avail.nnotes ? U.avail.notes[i] : ""; }
int update_state(void) { return U.state; }
const char *update_msg(void) { return U.msg; }
unsigned update_serial(void) { return U.serial; }

static const char *rel_body(const char *s) { return s && (*s == 'v' || *s == 'V') ? s + 1 : (s ? s : ""); }
static int ver_cmp(const char *a, const char *b) {
  int ac = mt_calendar_code(a), bc = mt_calendar_code(b);
  if (ac && bc) return (ac > bc) - (ac < bc);
  a = rel_body(a); b = rel_body(b);
  for (int i = 0; i < 3; i++) { long x = a ? strtol(a, NULL, 10) : 0, y = b ? strtol(b, NULL, 10) : 0;
    if (x != y) return x > y ? 1 : -1;
    a = a ? strchr(a, '.') : NULL; if (a) a++; b = b ? strchr(b, '.') : NULL; if (b) b++; }
  { const char *da = a ? strchr(a, '-') : NULL, *db = b ? strchr(b, '-') : NULL;
    long x = da ? strtol(da + 1, NULL, 10) : 0, y = db ? strtol(db + 1, NULL, 10) : 0;
    if (x != y) return x > y ? 1 : -1; }
  return 0;
}
static int ws(const char *s) { return *s == ' ' || *s == '\t' || *s == '\v' || *s == '\f' || *s == '\r' ? 1 : !strncmp(s, "\xc2\xa0", 2) ? 2 : 0; }
/* the release's bullet points as plain text, the first five: /^\s*[-*•]\s+(.+)$/, then no **, __, ` and [text](link) -> text */
static int notes_from(const char *md, char out[5][256]) {
  int n = 0; if (!md) return 0;
  for (const char *l = md; *l && n < 5;) {
    const char *e = strchr(l, '\n'); size_t len = e ? (size_t)(e - l) : strlen(l); if (len && l[len - 1] == '\r') len--;
    char line[1024]; if (len >= sizeof line) len = sizeof line - 1; memcpy(line, l, len); line[len] = 0;
    l = e ? e + 1 : l + strlen(l);
    char *p = line; int k; while ((k = ws(p))) p += k;
    if (*p == '-' || *p == '*') p++; else if (!strncmp(p, "\xe2\x80\xa2", 3)) p += 3; else continue;
    int nsp = 0; while ((k = ws(p))) { p += k; nsp++; } if (!nsp) continue;
    if (!*p && nsp < 2) continue; /* (.+) needs a character: one of the spaces when nothing else follows */
    char t[1024]; size_t o = 0;
    for (const char *q = p; *q && o + 1 < sizeof t;) {
      if (!strncmp(q, "**", 2) || !strncmp(q, "__", 2)) { q += 2; continue; }
      if (*q == '`') { q++; continue; }
      t[o++] = *q++; }
    t[o] = 0;
    char u[1024]; o = 0;
    for (const char *q = t; *q && o + 1 < sizeof u;) {
      if (*q == '[') { const char *c = q + 1; while (*c && *c != ']') c++;
        if (*c == ']' && c > q + 1 && c[1] == '(') { const char *d = c + 2; while (*d && *d != ')') d++;
          if (*d == ')') { size_t m = (size_t)(c - q - 1); if (o + m >= sizeof u) m = sizeof u - 1 - o; memcpy(u + o, q + 1, m); o += m; q = d + 1; continue; } } }
      u[o++] = *q++; }
    u[o] = 0;
    char *s = u; while ((k = ws(s))) s += k; size_t sl = strlen(s); while (sl && (s[sl - 1] == ' ' || s[sl - 1] == '\t' || s[sl - 1] == '\r')) s[--sl] = 0;
    snprintf(out[n++], 256, "%s", s);
  }
  return n;
}
static void pill_show(void);
static double nextAt; static int forceCheck, pillPend; /* the next check while the app stays open; a check that skips the 6-hour rest; a notice that waits for the film to end */
static int reached; /* the release list or the listing answered: finding nothing for this package then means nothing newer */
static int lastSt; /* the list's HTTP answer (0: none), for the log when it could not be read */
static void done(const Rel *best, int manual) {
  char at[32]; snprintf(at, sizeof at, "%.0f", now_ms()); store_set("updAt", at);
  if (best && mt_release_newer(best->ver, U.cur)) {
    U.avail = *best; U.has = 1; U.state = UPD_AVAIL; store_set("updVer", best->ver);
    fprintf(stderr, "[update] %s available (running %s)\n", best->ver, U.cur);
    if (!manual) { if (player_open()) pillPend = 1; else pill_show(); } /* (never over a film: after it) */
  } else {
    int none = best || reached;
    U.has = 0; U.state = none ? UPD_NONE : UPD_ERROR; store_remove("updVer");
    if (none) fprintf(stderr, "[update] up to date\n"); else if (lastSt > 0) fprintf(stderr, "[update] could not check (HTTP %d%s)\n", lastSt, lastSt == 200 ? ", not a release list" : ""); else fprintf(stderr, "[update] could not check (no answer: offline, no name lookup or too slow)\n");
    if (manual) toast(T(none ? "You have the latest version" : "Could not check for updates"), 2000, NULL);
    if (!none && U.started) nextAt = app_now() + 600; /* no answer (the network not up yet, the site away): again in 10 minutes */
  }
  changed();
}
static void on_releases(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; int manual = (int)(size_t)ud; Rel best; memset(&best, 0, sizeof best); lastSt = st;
  cJSON *r = st == 200 ? cJSON_Parse((const char *)body) : NULL;
  reached = cJSON_IsObject(r);
  if (reached && mt_release_matches(r, "movietime-webos.ipk")) {
    const char *tag = cJSON_IsString(cJSON_GetObjectItemCaseSensitive(r, "tag_name")) ? cJSON_GetObjectItemCaseSensitive(r, "tag_name")->valuestring : "";
    const char *html = cJSON_IsString(cJSON_GetObjectItemCaseSensitive(r, "html_url")) ? cJSON_GetObjectItemCaseSensitive(r, "html_url")->valuestring : "";
    if (tag[0]) {
      snprintf(best.ver, sizeof best.ver, "%s", tag);
      snprintf(best.html, sizeof best.html, "%s", html[0] ? html : "https://github.com/iamloghin/movietime/releases/latest");
      cJSON *b = cJSON_GetObjectItemCaseSensitive(r, "body"); best.nnotes = notes_from(cJSON_IsString(b) ? b->valuestring : NULL, best.notes);
      cJSON_Delete(r); done(&best, manual); return;
    }
  }
  cJSON_Delete(r);
  done(NULL, manual);
}
void update_check(int manual) {
  read_current();
  if (U.state == UPD_CHECKING || U.state == UPD_INSTALLING) return;
  const char *gh = getenv("SB_UPD_GH"); /* development: another release list (a local server) */
  if (!manual && !forceCheck && !gh && now_ms() - atof(store_get("updAt", "0")) < 6 * 3600000.0 && !*store_get("updVer", "")) { U.state = UPD_IDLE; return; }
  U.state = UPD_CHECKING; U.msg[0] = 0; changed();
  net_get_hdr(gh ? gh : UPD_GH, "Accept: application/vnd.github+json\nUser-Agent: MovieTime-webOS", on_releases, (void *)(size_t)manual);
}

void update_install(void) {
  /* webOS developer-mode apps cannot install a package themselves: About shows the release QR instead */
  if (!U.has) update_check(1);
}

/* ---- the notice ---- */
int update_pill_focused(void) { return U.pf; }
float update_dot_hide(void) { return U.dot.v; }
static void pill_show(void) {
  if (!U.has || U.pill) return;
  fprintf(stderr, "[update] notice shown: version %s\n", U.avail.ver);
  U.kind = 0; U.pill = 1; U.shown++; U.shownAt = app_now(); U.goAt = 0; U.hideAt = app_now() + 10; tween_to(&U.pa, 1, 0.3f, EASE_IN_OUT); tween_to(&U.slide, 1, 0.55f, EASE_LINEAR); tween_to(&U.dot, 1, 0.2f, EASE_IN_OUT);
}
static void pill_hide(void) {
  if (U.pf || !U.pill) return;
  U.pill = 0; U.hideAt = 0; tween_to(&U.pa, 0, 0.3f, EASE_IN_OUT); tween_to(&U.slide, 0, 0.45f, EASE_LINEAR); tween_to(&U.dot, 0, 0.2f, EASE_IN_OUT);
}
void update_open(void) {
  U.goAt = app_now(); U.openAt = app_now(); U.pf = 0; U.pill = 0; U.hideAt = 0; tween_to(&U.pa, 0, 0.3f, EASE_IN_OUT); tween_to(&U.slide, 0, 0.45f, EASE_LINEAR); tween_to(&U.dot, 0, 0.2f, EASE_IN_OUT);
  if (app_overlay) { app_overlay->key(K_BACK); app_overlay = NULL; }
  topNav.idx = NAV_SET; app_go(SCR_SET, NULL, 1); settings_open_about();
}
static void notice_ok(void);
int update_notice_key(void) { if (!U.pill || U.pa.v < 0.5f) return 0; if (U.kind == 1) notice_ok(); else update_open(); return 1; } /* the red key while a notice is out: straight to what it is about */
static void notice_ok(void) { void (*ok)(void) = U.n.ok; U.goAt = app_now(); U.pf = 0; pill_hide(); U.n.ok = NULL; if (ok) ok(); }
void update_notice(const char *label, const char *badge, void (*ok)(void)) {
  snprintf(U.n.lb, sizeof U.n.lb, "%s", label); snprintf(U.n.badge, sizeof U.n.badge, "%s", badge); U.n.ok = ok; U.n.pend = 1; /* shown by update_tick once the capsule is free */
}
void update_notice_cancel(void (*ok)(void)) {
  if (U.n.ok != ok) return; U.n.pend = 0; U.n.ok = NULL;
  if (U.kind == 1 && U.pill) { U.pf = 0; pill_hide(); }
}
int update_pill_key(int k, int onSettings) {
  if (U.pf) {
    if (k == K_OK) { if (U.kind == 1) notice_ok(); else update_open(); return 1; }
    U.pf = 0; U.hideAt = app_now() + 4;
    if (k == K_LEFT || k == K_UP) return 1; /* Left: back onto the Settings icon */
    return 0; /* Right and Down go on from the Settings icon */
  }
  if (k == K_RIGHT && U.pill && onSettings) { U.pf = 1; U.hideAt = 0; return 1; }
  return 0;
}
static void pill_click(int a, int b) { (void)a; (void)b; if (U.kind == 1) notice_ok(); else update_open(); }
static const char *pill_lb(void) { return U.kind == 1 ? U.n.lb : T("Update available"); }
static const char *pill_badge(void) { return U.kind == 1 ? U.n.badge : U.avail.ver; }
/* the capsule: the words, for an update its version (plain), then the remote's red key drawn as on the remote: the key that takes you there */
#define KEY_W 46.0f
#define KEY_H 26.0f
static float ver_w(void) { return U.kind == 1 ? 0 : 12 + text_width(pill_badge(), 21, 600, 0.2f); }
static float pill_w(void) { return 92 + text_width(pill_lb(), 23, 600, 0.1f) + ver_w() + 16 + KEY_W + 26; }
/* Search makes room when it sits beyond the Settings icon (the notice's side), with the notice's own motion */
float update_search_shift(float searchX, float setX) {
  if ((U.kind == 0 && !U.has) || U.slide.v <= 0.001f) return 0;
  int beyond = app_rtl() ? searchX < setX : searchX > setX; if (!beyond) return 0;
  return (pill_w() - 76) * ease_apply(EASE_ROW, U.slide.v) * (app_rtl() ? -1 : 1);
}
void update_pill_draw(float setX) {
  float a = U.pa.v; if (a <= 0.001f || (U.kind == 0 && !U.has)) return;
  const char *lb = pill_lb(), *ver = pill_badge(); int rtl = app_rtl(), f = U.pf;
  float tw = text_width(lb, 23, 600, 0.1f), vw = ver_w();
  float W = pill_w(), h = 68, y = 16, /* (the bar's pills' height) */ dx = -36 * (1 - ease_apply(EASE_ROW, U.slide.v)) * (rtl ? -1 : 1);
  float x0 = (rtl ? setX + 76 - W : setX) + dx;
  if (U.pill && a > 0.5f) hit_act(rtl ? x0 : setX + 76, y, W - 76, h, pill_click, 0, 0); /* beside the icon: the icon keeps its own clicks */
  /* frosted glass, like the sheets: the page behind baked once where the capsule settles, then a light tint over it */
  if (U.glassFor != U.shown) { U.glassFor = U.shown; float xf = rtl ? setX + 76 - W : setX; sglass_bake(&U.glass, xf, y, W, h); }
  gfx_opacity_push(a);
  gfx_shadow(x0, y + 14, W, h, 34, 34, BLACK_A(87));
  gfx_opacity_push(0.78f); sglass_draw(&U.glass, x0, y, W, h, 34); gfx_opacity_pop(); /* glass, the page a little seen through it */
  double now = app_now(); float go = U.goAt > 0 && now - U.goAt < 0.5 ? 1 - (float)((now - U.goAt) / 0.5) : 0; /* OK: it lights up as it takes you there */
  if (f) { gfx_rrect(x0, y, W, h, 34, acc_a(0.5f)); gfx_rrect_v(x0, y, W, h, 34, WHITE_A(51), WHITE_A(15)); }
  else gfx_rrect_v(x0, y, W, h, 34, WHITE_A(34), WHITE_A(6)); /* a sheen from above */
  if (go > 0) gfx_rrect(x0, y, W, h, 34, acc_a(0.75f * go));
  { float ph = (float)fmod(now - U.shownAt, 3.2) / 1.1f; if (ph < 1) gfx_glare(x0, y, W, h, 34, -0.2f + 1.4f * ph * ph * (3 - 2 * ph), WHITE_A(46)); } /* every few seconds a soft light crosses it: there is something to open */
  gfx_ring(x0, y, W, h, 34, 1.5f, go > 0 ? col_alpha(ACC2, 0.4f + 0.6f * go) : WHITE_A(44));
  float tx = rtl ? x0 + W - 92 : x0 + 92, kx = rtl ? x0 + 26 : x0 + W - 26 - KEY_W, ky = 50 - KEY_H / 2;
  text_draw(lb, tx, 50 - text_line_height(23) / 2.0f, 23, 600, f ? WHITE_A(255) : WHITE_A(230), 0.1f, 0, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  if (vw > 0) text_draw(ver, rtl ? tx - tw - 12 : tx + tw + 12, 50 - text_line_height(21) / 2.0f, 21, 600, f ? WHITE_A(220) : WHITE_A(170), 0.2f, 0, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  { float br = 0.5f + 0.5f * sinf((float)(now - U.shownAt) * 2.4f); /* the red key, as on the remote: a soft rounded block, two small dots; it glows gently */
    gfx_shadow(kx, ky + 2, KEY_W, KEY_H, 8, 8, BLACK_A(90)); gfx_rrect(kx, ky, KEY_W, KEY_H, 8, RGB(0xef, 0x3b, 0x3b)); gfx_rrect_v(kx, ky, KEY_W, KEY_H, 8, WHITE_A((int)(40 + 30 * br)), WHITE_A(0));
    gfx_circle(kx + KEY_W / 2 - 7, ky + KEY_H / 2, 2.6f, RGBA(90, 10, 10, 170)); gfx_circle(kx + KEY_W / 2 + 7, ky + KEY_H / 2, 2.6f, RGBA(90, 10, 10, 170)); }
  gfx_opacity_pop();
}

void update_tick(float dt) {
  tween_tick(&U.pa, dt); tween_tick(&U.slide, dt); tween_tick(&U.dot, dt); sglass_tick(&U.glass, dt);
  plat_luna_pump();
  if (U.pf && !topNav.active) { U.pf = 0; U.hideAt = app_now() + 4; } /* the highlight left the top bar */
  if (U.pill && U.hideAt && app_now() >= U.hideAt) pill_hide();
  if (U.n.pend && !U.pill && U.pa.v <= 0.001f && !player_open()) { /* the other notice, once the capsule is back in */
    U.n.pend = 0; U.kind = 1; U.pill = 1; U.shown++; U.shownAt = app_now(); U.goAt = 0; U.hideAt = app_now() + 10; tween_to(&U.pa, 1, 0.3f, EASE_IN_OUT); tween_to(&U.slide, 1, 0.55f, EASE_LINEAR); tween_to(&U.dot, 1, 0.2f, EASE_IN_OUT); }
  /* the check, once the start is over and calm: 8 s in, the splash gone, no film, no key for a moment */
  /* every start checks (one small request), then every 6 hours while the app stays open, 10 minutes after a check
     that got no answer; each when nothing plays and nothing is being pressed */
  if (!U.started && app_now() > 8 && app_splash_done && !player_open() && app_idle() > 1) { U.started = 1; nextAt = app_now() + 6 * 3600; forceCheck = 1; update_check(0); forceCheck = 0; }
  else if (U.started && nextAt && app_now() >= nextAt && !player_open() && app_idle() > 1 && U.state != UPD_CHECKING && U.state != UPD_INSTALLING) { nextAt = app_now() + 6 * 3600; forceCheck = 1; update_check(0); forceCheck = 0; }
  if (pillPend && !player_open() && !U.pill && U.pa.v <= 0.001f) { pillPend = 0; pill_show(); }
}
