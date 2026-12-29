/* Connect: a MovieTime profile ID typed with the remote. No Stremio email, password or QR. */
#include "ui/xline.h"
#include "screens/login.h"
#include "screens/splash.h"
#include "core/keys.h"
#include "core/i18n.h"
#include "core/store.h"
#include "core/movietime.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/img.h"
#include "ui/glass.h"
#include "ui/widgets.h"
#include "ui/osk.h"
#include "platform/plat.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include "core/hit.h"

static struct {
  int zone;                 /* 0 field, 1 Connect */
  int editing;
  char id[32], err[256];
  int revealed; double revealAt; Timer1 in;
  int done; Timer1 doneT; double doneAt; int restarting; Timer1 restart;
  Nudge nudge; double t0;
  Osk osk;
} L;

static void reveal(void) { if (L.revealed) return; L.revealed = 1; timer_start(&L.in, 0.79f); }
static void on_boot(int ok, const char *err, void *ud) {
  (void)ud;
  if (!ok) { snprintf(L.err, sizeof L.err, "%s", err && *err ? err : T("Could not load profile")); L.done = 0; return; }
  L.err[0] = 0; L.done = 1; L.editing = 0; SDL_StopTextInput(); osk_close(&L.osk);
  timer_start(&L.doneT, 0.6f); L.doneAt = app_now();
}
static void do_connect(void) {
  char n[32];
  if (!mt_norm_id(L.id, n, sizeof n)) { snprintf(L.err, sizeof L.err, "%s", T("Enter a profile ID")); return; }
  snprintf(L.id, sizeof L.id, "%s", n);
  L.err[0] = 0; toast(T("Connecting…"), 1500, NULL); mt_connect(n, on_boot, NULL);
}
/* a short profile ID (the phone, or Connect). A Stremio auth key is longer and is ignored. */
void login_finish(const char *id) {
  if (L.done || !id || !*id || strlen(id) > 16) return;
  char n[32]; if (!mt_norm_id(id, n, sizeof n)) return;
  snprintf(L.id, sizeof L.id, "%s", n); do_connect();
}
static void enter(const void *p) { (void)p;
  memset(&L, 0, sizeof L); L.t0 = app_now(); L.revealAt = app_now() + 0.2; reveal();
}
static void leave(void) { SDL_StopTextInput(); osk_close(&L.osk); L.editing = 0; }
static void append_id(const char *s) {
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 32);
    if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) continue;
    size_t n = strlen(L.id); if (n + 1 < sizeof L.id) { L.id[n] = (char)c; L.id[n + 1] = 0; }
  }
}
static int key(int k) {
  if (L.done) return 1;
  if (L.editing && L.osk.open) { int r = osk_key(&L.osk, k, L.id, sizeof L.id);
    if (r == 2) { osk_close(&L.osk); L.editing = 0; L.zone = 1; } else if (!r && k == K_UP) { osk_close(&L.osk); L.editing = 0; }
    char n[32]; mt_norm_id(L.id, n, sizeof n); snprintf(L.id, sizeof L.id, "%s", n); return 1; }
  if (L.editing) {
    if (k == K_BACK) { size_t n = strlen(L.id); if (n) L.id[n - 1] = 0; else { L.editing = 0; SDL_StopTextInput(); } return 1; }
    if (k == K_OK || k == K_DOWN) { L.editing = 0; SDL_StopTextInput(); L.zone = 1; return 1; }
    if (k == K_UP) { L.editing = 0; SDL_StopTextInput(); return 1; }
    return 1;
  }
  if (k == K_BACK) { app_quit(); return 1; }
  if ((k == K_DOWN && L.zone == 1) || (k == K_UP && L.zone == 0)) { nudge_start(&L.nudge, k); return 1; }
  if (k == K_DOWN) L.zone = 1;
  else if (k == K_UP) L.zone = 0;
  else if (k == K_OK) { if (L.zone == 0) { L.editing = 1; SDL_StartTextInput(); if (!plat_text_input()) osk_open(&L.osk); } else do_connect(); }
  return 1;
}
static void text(const char *s) {
  if (!L.editing || L.done) return;
  if (!strcmp(s, "\b")) { size_t n = strlen(L.id); if (n) L.id[n - 1] = 0; return; }
  if ((unsigned char)s[0] < 0x20) return; append_id(s);
}
static void tick(float dt) {
  timer_tick(&L.in, dt); nudge_tick(&L.nudge, dt); osk_tick(&L.osk, dt);
  if (!L.revealed && app_now() >= L.revealAt) reveal();
  if (L.done) { timer_tick(&L.doneT, dt);
    if (!L.restarting && app_now() - L.doneAt > 1.2) { L.restarting = 1; timer_start(&L.restart, 0.35f); }
    if (L.restarting && timer_tick(&L.restart, dt) >= 1 && !L.restart.on) {
      L.restart.on = 0; L.restarting = 2; app_splash_done = 0; splash_start(1, L.doneAt); topNav.idx = NAV_HOME; app_go(SCR_HOME, NULL, 1); memset(&L, 0, sizeof L); } }
}
static void blob(float cx, float cy, uint32_t c, float peak) {
  float R = 550; gfx_alpha_tex(gfx_radial_tex(), cx - R, cy - R, 2 * R, 2 * R, col_alpha(c, peak * 0.55f));
}
static double glowT0 = -1;
void login_glows_draw(void) {
  if (glowT0 < 0) glowT0 = app_now(); float t = (float)(app_now() - glowT0);
  float a = fmodf(t / 22, 2), b = fmodf(t / 27, 2); a = a > 1 ? 2 - a : a; b = b > 1 ? 2 - b : b; a = ease_apply(EASE_IN_OUT, a); b = ease_apply(EASE_IN_OUT, b);
  if (!getenv("SB_NOGLASS")) { blob(-380 + 550 + 760 * a, -420 + 550 + 300 * a, RGB(255, 92, 72), 0.42f);
  blob(SB_W + 420 - 550 - 820 * b, SB_H + 480 - 550 - 260 * b, RGB(51, 190, 97), 0.38f); }
}
static GfxTarget glowT; static int glowOk = -1, glowFresh;
void login_glow_bake(void) {
  if (glowOk < 0) glowOk = gfx_target_create(&glowT, 384, 216);
  if (!glowOk) return; { extern unsigned app_frame(void); if (glowFresh && app_frame() % 4) return; }
  gfx_target_begin(&glowT, PAGE | 0xff000000u); login_backdrop_draw(); gfx_target_end(); glowFresh = 1;
}
GLuint login_glow_tex(void) { return glowOk > 0 && glowFresh ? glowT.tex : 0; }
static void lpill(float x, float y, float w, float h, float r, int foc, int seed) {
  lglass_liquid(login_glow_tex(), x, y, w, h, r, x / SB_W, 1 - y / SB_H, (x + w) / SB_W, 1 - (y + h) / SB_H, foc ? 1.15f : 0.85f, 0, seed, w < 300);
  if (foc) { gfx_rrect_v(x, y, w, h, r, col_alpha(ACC2 | 0xff000000u, 0.46f), col_alpha(ACC | 0xff000000u, 0.36f)); gfx_rrect_v(x, y, w, h, r, WHITE_A(40), WHITE_A(0)); gfx_ring(x, y, w, h, r, 1.2f, WHITE_A(70)); }
  lglass_light(0);
}
void login_backdrop_draw(void) {
  static char url[600]; if (!url[0]) snprintf(url, sizeof url, "file://%s/splashbg.jpg", plat_asset_dir());
  gfx_rect(0, 0, SB_W, SB_H, PAGE | 0xff000000u); float asp; GLuint t = img_get(url, 1920, 1080, &asp);
  if (t) { float u0, v0, u1, v1; img_cover_uv(asp, SB_W / SB_H, 0, &u0, &v0, &u1, &v1); gfx_image(t, 0, 0, SB_W, SB_H, 0, WHITE_A(255), u0, v0, u1, v1); }
  login_glows_draw();
}
static void zone_focus(int z, int b) { (void)b; if (L.zone != z) { if (L.editing) { L.editing = 0; SDL_StopTextInput(); osk_close(&L.osk); } L.zone = z; } }
static void draw(void) {
  login_backdrop_draw();
  int rtl = app_rtl();
  float boxW = 720, boxH = 640, by = SB_H / 2 - boxH / 2;
  by -= L.osk.a.v * (osk_height() + 30) / 2;
  if (plat_vkb_visible()) by = 36;
  float boxA = L.done ? 0 : 1;
  if (boxA > 0.001f) {
    gfx_opacity_push(boxA);
    static char logo[600]; if (!logo[0]) snprintf(logo, sizeof logo, "file://%s/logo.png", plat_asset_dir());
    float asp; GLuint t = img_get(logo, 180, 180, &asp); if (t) gfx_image(t, SB_W / 2 - 90, by, 180, 180, 0, WHITE_A(255), 0, 0, 1, 1);
    text_draw("MovieTime", SB_W / 2, by + 188, 42, 800, WHITE_A(255), -0.8f, 0, ALIGN_CENTER);
    text_draw(T("Invite only"), SB_W / 2, by + 240, 28, 700, WHITE_A(240), 0, boxW - 48, ALIGN_CENTER);
    text_draw_wrapped(T("MovieTime is a private app. You need a profile ID from the administrator to use it."), SB_W / 2, by + 278, boxW - 64, 3, 22, 500, WHITE_A(190), 0, ALIGN_CENTER, 28);
    float fW = 520, fx = SB_W / 2 - fW / 2, y = by + 372, lin = 18 * 2 + text_line_height(28);
    { int foc = L.zone == 0; float nx = foc ? nudge_x(&L.nudge) : 0, ny = foc ? nudge_y(&L.nudge) : 0;
      hit_add(fx, y, fW, lin, zone_focus, NULL, 0, 0); lpill(fx + nx, y + ny, fW, lin, lin / 2, foc, 4);
      if (L.id[0]) text_draw(L.id, fx + 26 + nx, y + 18 + ny, 28, 700, WHITE_A(255), 2, fW - 52, ALIGN_LEFT);
      else text_draw(T("Profile ID"), fx + 26 + nx, y + 18 + ny, 28, 400, WHITE_A(133), 0, fW - 52, ALIGN_LEFT);
      if (foc && L.editing && ((int)(app_now() * 2) & 1)) { float cw = text_width(L.id, 28, 700, 2); gfx_rect(fx + 26 + cw + 4 + nx, y + 18 + 2 + ny, 3, text_line_height(28) - 4, WHITE_A(255)); }
      y += lin + 22; }
    { int foc = L.zone == 1; const char *lbl = T("Connect"); float bw = text_width(lbl, 29, 700, 0.2f) + 92, bh = 16 * 2 + text_line_height(29), bxx = fx + fW / 2 - bw / 2;
      float nx = foc ? nudge_x(&L.nudge) : 0, ny = foc ? nudge_y(&L.nudge) : 0;
      hit_add(bxx, y, bw, bh, zone_focus, NULL, 1, 0); lpill(bxx + nx, y + ny, bw, bh, bh / 2, foc, 6);
      text_draw(lbl, bxx + bw / 2 + nx, y + 16 + ny, 29, 700, WHITE_A(255), 0.2f, 0, ALIGN_CENTER); y += bh + 16; }
    if (L.err[0]) text_draw(L.err, SB_W / 2, y, 24, 400, RGB(0xff, 0x9a, 0x9a), 0, fW, ALIGN_CENTER);
    if (L.osk.a.v > 0.001f) { float kw = 10 * 76 + 9 * 8; osk_draw(&L.osk, fx + fW / 2 - kw / 2, by + boxH + 10, kw); }
    gfx_opacity_pop();
  }
  if (L.done) { float x = timer_x(&L.doneT) * 0.6f; float da = x < 0.2f ? 0 : (x - 0.2f) / 0.4f > 1 ? 1 : (x - 0.2f) / 0.4f; login_loading_draw(L.doneAt, da); }
  (void)rtl;
}
void login_loading_draw(double since, float a) {
  if (a <= 0.004f) return; gfx_opacity_push(a);
  { static XLine xl; static WlSlot ws;
    xline_draw_w(&xl, xline_wait(&ws, (unsigned)(since * 1000), T("Connected! Loading…"), 1, WL_SIGNIN, WL_ACT_NONE, 0), SB_W / 2, SB_H / 2 - 44, 32, 700, 0, WHITE_A(255), 0, ALIGN_CENTER); }
  float ly = SB_H / 2 - 44 + text_line_height(32) + 28, lx = SB_W / 2 - 190; gfx_rrect(lx, ly, 380, 4, 2, WHITE_A(31));
  gfx_clip_push(lx, ly, 380, 4); float ph = fmodf((float)(app_now() - since) / 1.25f, 1), p = ease_apply(EASE_IN_OUT, ph), sx = lx + 380 * 0.42f * (-1 + 3.4f * p);
  gfx_rrect_h(sx, ly, 380 * 0.21f, 4, 2, col_alpha(ACC2, 0), ACC2); gfx_rrect_h(sx + 380 * 0.21f, ly, 380 * 0.21f, 4, 2, ACC2, col_alpha(ACC2, 0)); gfx_clip_pop();
  gfx_opacity_pop();
}
Screen loginScreen = { enter, leave, key, tick, draw, NULL, NULL, text };
