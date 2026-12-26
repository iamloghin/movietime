/* Trailer chooser for Romanian: Cinemagia (x) / Original, then Trailer N (duration), then Play Original. */
#include "screens/cineui.h"
#include "screens/detail.h"
#include "screens/player.h"
#include "core/cinemagia.h"
#include "core/app.h"
#include "core/keys.h"
#include "core/i18n.h"
#include "core/hit.h"
#include "core/json.h"
#include "core/stremio.h"
#include "core/trailer.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/sound.h"
#include "ui/widgets.h"
#include "ui/shared.h"
#include <stdio.h>
#include <string.h>

enum { M_PICK, M_LIST, M_FAIL };
static struct {
  int open, mode, sel, n, scroll;
  char type[16], id[SB_ID], name[256];
  unsigned tok, playTok;
  CineList list;
  int loading;
} U;
static Screen scr;

static void close_ui(void) {
  if (U.tok) { cine_cancel(U.tok); U.tok = 0; }
  if (U.playTok) { cine_cancel(U.playTok); U.playTok = 0; }
  U.open = 0; if (app_overlay == &scr) app_overlay = NULL;
}

static void play_original(void) {
  char type[16], id[SB_ID], name[256];
  snprintf(type, sizeof type, "%s", U.type); snprintf(id, sizeof id, "%s", U.id); snprintf(name, sizeof name, "%s", U.name);
  close_ui();
  /* the classic path: IMDb / YouTube, no chooser */
  extern void detail_trailer_classic(const char *type, const char *id, const char *name);
  detail_trailer_classic(type, id, name);
}

static void on_play(const CineTrailer *t, const char *err, void *ud) {
  (void)ud; U.playTok = 0;
  if (!t || !t->mp4[0]) { U.mode = M_FAIL; U.sel = 0; (void)err; return; }
  char type[16], id[SB_ID]; snprintf(type, sizeof type, "%s", U.type); snprintf(id, sizeof id, "%s", U.id);
  close_ui();
  player_prepare("other", id, id, T("Trailer"));
  Stream s; memset(&s, 0, sizeof s); snprintf(s.url, sizeof s.url, "%s", t->mp4); snprintf(s.name, sizeof s.name, "%s", T("Trailer"));
  if (t->mp4lo[0]) player_fallback(t->mp4lo);
  app_play(&s, "other", id, id, 0);
}

static void start_cine(int idx) {
  const CineList *L = cine_list_cached(); if (!L || idx < 0 || idx >= L->n) { U.mode = M_FAIL; U.sel = 0; return; }
  player_prepare("other", U.id, U.id, T("Trailer"));
  U.playTok = cine_resolve(L->t[idx].page, on_play, NULL);
}

static void on_list(const CineList *list, void *ud) {
  (void)ud; U.loading = 0; U.tok = 0;
  if (list) U.list = *list; else memset(&U.list, 0, sizeof U.list);
}

static int rows_n(void) {
  if (U.mode == M_PICK) return 2;
  if (U.mode == M_FAIL) return 1;
  return U.list.n;
}

static void pick_ok(void) {
  if (U.mode == M_FAIL) { play_original(); return; }
  if (U.mode == M_PICK) {
    if (U.sel == 1) { play_original(); return; }
    int x = U.loading ? -1 : U.list.n;
    if (x <= 0) return; /* Cinemagia (0) or still loading */
    if (x == 1) { start_cine(0); return; }
    U.mode = M_LIST; U.sel = 0; U.scroll = 0; return;
  }
  start_cine(U.sel);
}

static int key(int k) {
  if (!U.open) return 0;
  int n = rows_n();
  if (k == K_BACK) {
    if (U.mode == M_LIST) { U.mode = M_PICK; U.sel = 0; return 1; }
    if (U.mode == M_FAIL) { U.mode = M_PICK; U.sel = 0; return 1; }
    close_ui(); return 1;
  }
  if (k == K_UP && U.sel > 0) { U.sel--; sound_focus(); }
  else if (k == K_DOWN && U.sel < n - 1) { U.sel++; sound_focus(); }
  else if (k == K_OK) { sound_play(SND_TOGGLE); pick_ok(); }
  if (U.mode == M_LIST) {
    if (U.sel < U.scroll) U.scroll = U.sel;
    if (U.sel >= U.scroll + 7) U.scroll = U.sel - 6;
  }
  return 1;
}

static void tick(float dt) {
  (void)dt;
  if (!U.open) return;
  if (U.loading) {
    if (cine_list_ready()) { const CineList *L = cine_list_cached(); if (L) U.list = *L; U.loading = 0; }
  }
}

static void cine_hit_focus(int i, int b) { (void)b; if (i != U.sel) { U.sel = i; sound_focus(); } }
static void cine_hit_act(int i, int b) { (void)b; U.sel = i; pick_ok(); }
static void draw_row(float x, float y, float w, float h, const char *lb, int foc, int dim) {
  uint32_t bg = foc ? (ACC | 0xff000000u) : WHITE_A(dim ? 10 : 22);
  uint32_t fg = dim ? WHITE_A(90) : (foc ? ACC_FG : WHITE_A(240));
  gfx_rrect(x, y, w, h, 16, bg);
  text_draw(lb, x + 28, y + (h - text_line_height(28)) / 2, 28, foc ? 700 : 600, fg, 0, w - 56, ALIGN_LEFT);
}

static void draw(void) {
  if (!U.open) return;
  gfx_rrect(0, 0, SB_W, SB_H, 0, BLACK_A(160));
  float w = 820, x = (SB_W - w) / 2, y0 = 220, rh = 78, gap = 12;
  const char *title = U.mode == M_LIST ? T("Cinemagia") : U.mode == M_FAIL ? T("Trailer") : T("Trailer");
  text_draw(title, SB_W / 2, 140, 40, 800, WHITE_A(255), -0.4f, 0, ALIGN_CENTER);
  if (U.mode == M_FAIL) {
    text_draw(T("Could not play the Cinemagia trailer"), SB_W / 2, 200, 26, 500, WHITE_A(200), 0, 0, ALIGN_CENTER);
    draw_row(x, 280, w, rh, T("Play Original"), 1, 0);
    hit_add(x, 280, w, rh, cine_hit_focus, cine_hit_act, 0, 0);
    return;
  }
  if (U.mode == M_PICK) {
    char cine[64];
    if (U.loading) snprintf(cine, sizeof cine, "%s", T("Cinemagia (...)"));
    else snprintf(cine, sizeof cine, "Cinemagia (%d)", U.list.n);
    int dim0 = !U.loading && U.list.n == 0;
    draw_row(x, y0, w, rh, cine, U.sel == 0, dim0);
    draw_row(x, y0 + rh + gap, w, rh, T("Original"), U.sel == 1, 0);
    hit_add(x, y0, w, rh, cine_hit_focus, cine_hit_act, 0, 0);
    hit_add(x, y0 + rh + gap, w, rh, cine_hit_focus, cine_hit_act, 1, 0);
    return;
  }
  int vis = 7;
  for (int i = 0; i < vis && U.scroll + i < U.list.n; i++) {
    int idx = U.scroll + i; char lb[80];
    if (U.list.t[idx].dur[0]) snprintf(lb, sizeof lb, "%s %d (%s)", T("Trailer"), idx + 1, U.list.t[idx].dur);
    else snprintf(lb, sizeof lb, "%s %d", T("Trailer"), idx + 1);
    draw_row(x, y0 + i * (rh + gap), w, rh, lb, U.sel == idx, 0);
    hit_add(x, y0 + i * (rh + gap), w, rh, cine_hit_focus, cine_hit_act, idx, 0);
  }
}

static Screen scr = { NULL, NULL, key, tick, draw, NULL, NULL, NULL, NULL, NULL };

void cineui_open(const char *type, const char *id, const char *name) {
  memset(&U, 0, sizeof U);
  snprintf(U.type, sizeof U.type, "%s", type ? type : "");
  snprintf(U.id, sizeof U.id, "%s", id ? id : "");
  snprintf(U.name, sizeof U.name, "%s", name ? name : "");
  U.open = 1; U.mode = M_PICK; U.sel = 0;
  if (cine_list_ready()) { const CineList *L = cine_list_cached(); if (L) U.list = *L; U.loading = 0; }
  else {
    U.loading = 1;
    cJSON *m = sb_meta_cached(U.type, U.id);
    const char *yr = m ? js_str(m, "year", js_str(m, "releaseInfo", "")) : "";
    U.tok = cine_prefetch(U.name[0] ? U.name : (m ? js_str(m, "name", "") : ""), yr, U.id, on_list, NULL);
  }
  app_overlay = &scr;
}
int cineui_is_open(void) { return U.open; }
