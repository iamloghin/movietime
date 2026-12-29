/* Trailer chooser for Romanian: Cinemagia (x) / Original, then a duration list. D-pad only. */
#include "screens/cinepick.h"
#include "screens/detail.h"
#include "screens/player.h"
#include "core/cinemagia.h"
#include "core/app.h"
#include "core/keys.h"
#include "core/i18n.h"
#include "core/hit.h"
#include "core/stremio.h"
#include "core/json.h"
#include "core/app.h"
#include "ui/shared.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/sound.h"
#include "ui/widgets.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

enum { M_CHOOSE, M_LIST, M_FAIL };
static Screen scr;
static struct {
  int open, mode, sel, n, loading, x, cinePlay;
  CineList list;
  unsigned tok, playTok;
  char type[16], id[SB_ID], name[256], year[16], imdb[24], key[320];
  Screen *under;
} C;

static void close_(void) {
  if (C.tok) { cine_cancel(C.tok); C.tok = 0; }
  if (C.playTok) { cine_cancel(C.playTok); C.playTok = 0; }
  C.open = 0; if (app_overlay == &scr) app_overlay = C.under; C.under = NULL;
}
static void play_original(void) {
  char type[16], id[SB_ID], name[256];
  snprintf(type, sizeof type, "%s", C.type); snprintf(id, sizeof id, "%s", C.id); snprintf(name, sizeof name, "%s", C.name);
  close_(); detail_trailer(type, id, name);
}
static void on_play(const CinePlay *p, void *ud) {
  (void)ud; C.playTok = 0;
  if (!p || p->err[0] || !p->url[0]) { C.mode = M_FAIL; C.sel = 0; return; }
  Stream s; memset(&s, 0, sizeof s); snprintf(s.url, sizeof s.url, "%s", p->url); snprintf(s.name, sizeof s.name, "%s", T("Trailer"));
  if (p->alt[0]) player_fallback(p->alt);
  char id[SB_ID]; snprintf(id, sizeof id, "%s", C.id);
  C.cinePlay = 1;
  close_(); app_play(&s, "other", id, id, 0);
}
static void play_cine(int i) {
  if (i < 0 || i >= C.list.n) return;
  player_prepare("other", C.id, C.id, T("Trailer"));
  C.playTok = cine_resolve(C.list.t[i].url, on_play, NULL);
}
static void on_list(const CineList *list, void *ud) {
  (void)ud; C.tok = 0; C.loading = 0;
  if (list) C.list = *list; else memset(&C.list, 0, sizeof C.list);
  C.x = C.list.n; C.n = C.list.n;
}
static int key(int k) {
  if (!C.open) return 0;
  int rows = C.mode == M_LIST ? C.list.n : C.mode == M_FAIL ? 1 : 2;
  if (k == K_BACK) { if (C.mode == M_LIST) { C.mode = M_CHOOSE; C.sel = 0; return 1; } close_(); return 1; }
  if (k == K_UP) { if (C.sel > 0) C.sel--; return 1; }
  if (k == K_DOWN) { if (C.sel < rows - 1) C.sel++; return 1; }
  if (k == K_OK) {
    if (C.mode == M_FAIL) { play_original(); return 1; }
    if (C.mode == M_CHOOSE) {
      if (C.sel == 1) { play_original(); return 1; }
      if (C.loading) return 1;
      if (C.x <= 0) return 1;
      if (C.x == 1) { play_cine(0); return 1; }
      C.mode = M_LIST; C.sel = 0; return 1;
    }
    if (C.mode == M_LIST) { play_cine(C.sel); return 1; }
  }
  return 1;
}
static void tick(float dt) { (void)dt; cine_tick(); }
static void draw_row(float x, float y, float w, float h, const char *lb, int on, int dim) {
  gfx_rrect(x, y, w, h, 16, on ? ACC : WHITE_A(dim ? 10 : 22));
  text_draw(lb, x + 28, y + (h - text_line_height(28)) / 2, 28, on ? 700 : 600, dim ? WHITE_A(90) : WHITE_A(255), 0, w - 56, ALIGN_LEFT);
}
static void draw(void) {
  if (!C.open) return;
  gfx_rect(0, 0, SB_W, SB_H, BLACK_A(160));
  float w = 820, x = (SB_W - w) / 2, y = 220;
  gfx_rrect(x, y, w, 640, 28, RGBA(18, 20, 24, 245));
  text_draw(T("Trailer"), x + 40, y + 28, 36, 800, WHITE_A(255), 0, w - 80, ALIGN_LEFT);
  float ry = y + 100, rh = 72, gap = 12;
  if (C.mode == M_CHOOSE) {
    char lb[64];
    if (C.loading) snprintf(lb, sizeof lb, "Cinemagia (...)");
    else snprintf(lb, sizeof lb, "Cinemagia (%d)", C.x);
    int dim = !C.loading && C.x <= 0;
    draw_row(x + 36, ry, w - 72, rh, lb, C.sel == 0, dim);
    draw_row(x + 36, ry + rh + gap, w - 72, rh, T("Original"), C.sel == 1, 0);
  } else if (C.mode == M_LIST) {
    int vis = 6, start = C.sel >= vis ? C.sel - vis + 1 : 0;
    for (int i = start; i < C.list.n && i < start + vis; i++) {
      char lb[80]; snprintf(lb, sizeof lb, "Trailer %d (%s)", i + 1, C.list.t[i].dur[0] ? C.list.t[i].dur : "?");
      draw_row(x + 36, ry + (i - start) * (rh + gap), w - 72, rh, lb, C.sel == i, 0);
    }
  } else {
    text_draw(T("Could not play the Cinemagia trailer"), x + 40, ry, 26, 500, WHITE_A(220), 0, w - 80, ALIGN_LEFT);
    draw_row(x + 36, ry + 70, w - 72, rh, T("Play Original"), 1, 0);
  }
}
static Screen scr = { NULL, NULL, key, tick, draw, NULL, NULL, NULL, NULL, NULL };


void cinepick_cancel(void) { cine_forget(); if (C.open) close_(); }
int cinepick_open_p(void) { return C.open; }

void cinepick_tick_prefetch(const char *title, const char *year, const char *imdb) {
  if (!cine_ro() || !title || !*title) return;
  char key[320]; snprintf(key, sizeof key, "%s|%s|%s", title, year ? year : "", imdb ? imdb : "");
  if (strcmp(key, C.key)) { if (C.tok) { cine_cancel(C.tok); C.tok = 0; } cine_forget(); snprintf(C.key, sizeof C.key, "%s", key); C.loading = 0; }
  CineList tmp; if (cine_cached(title, year, imdb, &tmp)) { C.list = tmp; C.x = tmp.n; C.loading = 0; return; }
  if (C.tok) return;
  C.loading = 1; C.x = 0;
  snprintf(C.name, sizeof C.name, "%s", title);
  snprintf(C.year, sizeof C.year, "%s", year ? year : "");
  snprintf(C.imdb, sizeof C.imdb, "%s", imdb ? imdb : "");
  C.tok = cine_prefetch(title, year, imdb, on_list, NULL);
}
void cinepick_note(const char *year, const char *imdb) {
  snprintf(C.year, sizeof C.year, "%s", year ? year : "");
  snprintf(C.imdb, sizeof C.imdb, "%s", imdb ? imdb : "");
}
void cinepick_mark_play(void) { C.cinePlay = 1; }
int cinepick_play_failed(void) {
  if (!C.cinePlay) return 0;
  C.cinePlay = 0;
  C.open = 1; C.mode = M_FAIL; C.sel = 0; C.under = app_overlay; app_overlay = &scr;
  return 1;
}

void cinepick_open(const char *type, const char *id, const char *name) {
  if (!cine_ro()) { detail_trailer(type, id, name); return; }
  snprintf(C.type, sizeof C.type, "%s", type ? type : "");
  snprintf(C.id, sizeof C.id, "%s", id ? id : "");
  snprintf(C.name, sizeof C.name, "%s", name ? name : "");
  { cJSON *m = sb_meta_cached(C.type, C.id);
    if (m) {
      cine_year_of(js_str(m, "year", js_str(m, "releaseInfo", js_str(m, "released", ""))), C.year, sizeof C.year);
      const char *im = js_str(m, "imdb_id", C.id); snprintf(C.imdb, sizeof C.imdb, "%s", im ? im : "");
      char *col = strchr(C.imdb, ':'); if (col) *col = 0;
    } }
  C.open = 1; C.mode = M_CHOOSE; C.sel = 0; C.under = app_overlay; app_overlay = &scr;
  CineList tmp;
  if (cine_cached(C.name, C.year, C.imdb, &tmp)) { C.list = tmp; C.x = tmp.n; C.loading = 0; }
  else if (!C.tok) { C.loading = 1; C.tok = cine_prefetch(C.name, C.year, C.imdb, on_list, NULL); }
}
