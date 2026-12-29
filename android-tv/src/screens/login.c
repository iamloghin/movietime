/* Welcome: enter an admin-created MovieTime userProfileId and connect. */
#include "ui/xline.h"
#include "screens/login.h"
#include "screens/splash.h"
#include "core/keys.h"
#include "core/i18n.h"
#include "core/net.h"
#include "core/store.h"
#include "core/mtsync.h"
#include "core/mtflow.h"
#include "core/json.h"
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
#include "core/hit.h"

static struct {
  int zone;                 /* 0 profile id, 1 connect */
  int editing;
  char id[64], err[256];
  int revealed; double revealAt; Timer1 in;
  int done; Timer1 doneT; double doneAt; int restarting; Timer1 restart;
  Nudge nudge; double t0;
  Osk osk;
  int busy;
} L;

static void reveal(void) { if (L.revealed) return; L.revealed = 1; timer_start(&L.in, 0.79f); }
static void on_connect(int ok, const char *err, void *ud) {
  (void)ud; L.busy = 0;
  if (!ok) { snprintf(L.err, sizeof L.err, "%s", err && *err ? err : "Could not connect"); return; }
  L.err[0] = 0; L.done = 1; L.editing = 0; SDL_StopTextInput(); osk_close(&L.osk);
  timer_start(&L.doneT, 0.6f); L.doneAt = app_now();
}
void login_finish(const char *ak) {
  (void)ak;
  /* MovieTime signs in with a userProfileId, never a Stremio auth key */
  if (!mtsync_signed_in() || L.done) return;
  L.done = 1; timer_start(&L.doneT, 0.6f); L.doneAt = app_now();
}
static void do_connect(void) {
  if (L.busy || L.done) return;
  char nid[64];
  if (!mtsync_norm_id(L.id, nid, sizeof nid)) { snprintf(L.err, sizeof L.err, "%s", "Invalid User Profile ID"); return; }
  snprintf(L.id, sizeof L.id, "%s", nid); /* trimmed, uppercased id used for /bootstrap */
  L.err[0] = 0; L.busy = 1; toast(T("Connecting…"), 1500, NULL);
  mtsync_connect(nid, on_connect, NULL);
}
static void enter(const void *p) { (void)p;
  memset(&L, 0, sizeof L); L.zone = 0; L.t0 = app_now(); L.revealAt = app_now() + 0.2;
  snprintf(L.id, sizeof L.id, "%s", store_get("mtLastId", ""));
}
static void leave(void) { SDL_StopTextInput(); L.editing = 0; osk_close(&L.osk); }
static int key(int k) {
  if (L.done) return 1;
  if (L.editing && L.osk.open) { int r = osk_key(&L.osk, k, L.id, sizeof L.id);
    if (r == 2) { char nid[64]; if (mtsync_norm_id(L.id, nid, sizeof nid)) snprintf(L.id, sizeof L.id, "%s", nid); osk_close(&L.osk); L.editing = 0; L.zone = 1; } else if (!r && k == K_UP) { osk_close(&L.osk); L.editing = 0; } return 1; }
  if (L.editing) {
    if (k == K_BACK) { size_t n = strlen(L.id); if (n) L.id[n - 1] = 0; else { L.editing = 0; SDL_StopTextInput(); } return 1; }
    if (k == K_OK || k == K_DOWN) { char nid[64]; if (mtsync_norm_id(L.id, nid, sizeof nid)) snprintf(L.id, sizeof L.id, "%s", nid); L.editing = 0; SDL_StopTextInput(); L.zone = 1; return 1; }
    if (k == K_UP) { L.editing = 0; SDL_StopTextInput(); return 1; }
    return 1;
  }
  if (k == K_BACK) { app_quit(); return 1; }
  if (k == K_DOWN) L.zone = 1;
  else if (k == K_UP) L.zone = 0;
  else if (k == K_OK) { if (L.zone == 0) { L.editing = 1; if (plat_text_input()) SDL_StartTextInput(); else osk_open(&L.osk); } else do_connect(); }
  else if (k == K_LEFT || k == K_RIGHT) nudge_start(&L.nudge, k);
  return 1;
}
static void text(const char *s) {
  if (!L.editing || L.done || !s) return;
  if (!strcmp(s, "\b")) { size_t n = strlen(L.id); if (n) L.id[n - 1] = 0; return; }
  /* Android TV IME Done often arrives as CR/LF; keep letters/digits and drop controls */
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '\r' || c == '\n') { char nid[64]; if (mtsync_norm_id(L.id, nid, sizeof nid)) snprintf(L.id, sizeof L.id, "%s", nid); L.editing = 0; SDL_StopTextInput(); L.zone = 1; return; }
    if (c < 0x20 || c == 0x7f) continue;
    size_t n = strlen(L.id); if (n + 1 < sizeof L.id) { L.id[n] = (char)c; L.id[n + 1] = 0; }
  }
}
static void tick(float dt) {
  timer_tick(&L.in, dt); nudge_tick(&L.nudge, dt); osk_tick(&L.osk, dt);
  if (!L.revealed && app_now() >= L.revealAt) reveal();
  mtsync_tick();
  if (L.done) {
    store_set("mtLastId", mtsync_profile_id());
    mtflow_mark_ready();
    if (mtflow_after_connect(1) == MTFLOW_HOME) {
      app_splash_done = 0; splash_start(1, 0); topNav.idx = NAV_HOME; app_go(SCR_HOME, NULL, 1);
    }
    memset(&L, 0, sizeof L);
  }
}
static void blob(float cx, float cy, uint32_t c, float peak) {
  float R = 550; gfx_alpha_tex(gfx_radial_tex(), cx - R, cy - R, 2 * R, 2 * R, col_alpha(c, peak * 0.55f));
}
static double glowT0 = -1;
void login_glows_draw(void) {
  if (glowT0 < 0) glowT0 = app_now(); float t = (float)(app_now() - glowT0);
  float a = fmodf(t / 22, 2), b = fmodf(t / 27, 2); a = a > 1 ? 2 - a : a; b = b > 1 ? 2 - b : b; a = ease_apply(EASE_IN_OUT, a); b = ease_apply(EASE_IN_OUT, b);
  if (!getenv("SB_NOGLASS")) { blob(-380 + 550 + 760 * a, -420 + 550 + 300 * a, RGB(51, 190, 97), 0.45f);
  blob(SB_W + 420 - 550 - 820 * b, SB_H + 480 - 550 - 260 * b, RGB(40, 120, 80), 0.35f); }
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
  float boxW = 720, boxH = 420, by = SB_H / 2 - boxH / 2;
  by -= L.osk.a.v * (osk_height() + 30) / 2;
  float inX = L.in.on ? timer_x(&L.in) : (L.revealed ? 1 : 0);
  float k1 = L.revealed ? ease_apply(EASE_OUT, inX) : 0;
  if (!L.done) {
    gfx_opacity_push(k1 < 0.004f ? 0.004f : k1); gfx_offset_push(0, 18 * (1 - k1));
    static char icon[600]; if (!icon[0]) snprintf(icon, sizeof icon, "file://%s/logo.png", plat_asset_dir());
    float asp; GLuint ic = img_get(icon, 220, 220, &asp); if (ic) { float lw = 120, lh = asp > 0 ? lw / asp : 120; if (lh > 120) { lh = 120; lw = lh * asp; } gfx_image(ic, SB_W / 2 - lw / 2, by - 150, lw, lh, 0, WHITE_A(255), 0, 0, 1, 1); }
    text_draw("MovieTime", SB_W / 2, by - 20, 46, 800, WHITE_A(255), -0.8f, 0, ALIGN_CENTER);
    text_draw(T("Invite-only access"), SB_W / 2, by + 36, 30, 800, WHITE_A(255), 0, 640, ALIGN_CENTER);
    text_draw_wrapped(T("MovieTime is a private app. You need a profile ID from the administrator to use it."), SB_W / 2 - 320, by + 78, 640, 3, 24, 500, WHITE_A(210), 0, ALIGN_CENTER, 30);
    text_draw(T("Enter your User Profile ID"), SB_W / 2, by + 176, 26, 500, WHITE_A(200), 0, 0, ALIGN_CENTER);
    float fW = 520, fx = SB_W / 2 - fW / 2, y = by + 216, lin = 18 * 2 + text_line_height(28);
    { int foc = L.zone == 0; float nx = foc ? nudge_x(&L.nudge) : 0, ny = foc ? nudge_y(&L.nudge) : 0;
      hit_add(fx, y, fW, lin, zone_focus, NULL, 0, 0); lpill(fx + nx, y + ny, fW, lin, lin / 2, foc, 4);
      if (L.id[0]) text_draw(L.id, fx + 26 + nx, y + 18 + ny, 28, 700, WHITE_A(255), 1.2f, fW - 52, ALIGN_LEFT);
      else text_draw("Profile ID", fx + 26 + nx, y + 18 + ny, 28, 400, WHITE_A(120), 1.2f, fW - 52, ALIGN_LEFT);
      y += lin + 22; }
    { int foc = L.zone == 1; const char *lbl = L.busy ? T("Connecting…") : T("Connect"); float bw = text_width(lbl, 29, 700, 0.2f) + 92, bh = 16 * 2 + text_line_height(29), bxx = fx + fW / 2 - bw / 2;
      float nx = foc ? nudge_x(&L.nudge) : 0, ny = foc ? nudge_y(&L.nudge) : 0;
      hit_add(bxx, y, bw, bh, zone_focus, NULL, 1, 0); lpill(bxx + nx, y + ny, bw, bh, bh / 2, foc, 6);
      text_draw(lbl, bxx + bw / 2 + nx, y + 16 + ny, 29, 700, WHITE_A(255), 0.2f, 0, ALIGN_CENTER); y += bh + 16; }
    if (L.err[0]) text_draw(L.err, SB_W / 2, y, 24, 500, RGB(0xff, 0x9a, 0x9a), 0, boxW, ALIGN_CENTER);
    if (L.osk.a.v > 0.001f) { float kw = 10 * 76 + 9 * 8; osk_draw(&L.osk, SB_W / 2 - kw / 2, by + boxH + 10, kw); }
    gfx_offset_pop(); gfx_opacity_pop();
  } else login_loading_draw(L.doneAt, 1);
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
