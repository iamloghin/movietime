/* Trailer chooser for Romanian: Cinemagia (x) / Original, then a duration list. */
#include "screens/cineui.h"
#include "screens/cineui_state.h"
#include "screens/detail.h"
#include "screens/player.h"
#include "core/cinemagia.h"
#include "core/app.h"
#include "core/keys.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/stremio.h"
#include "core/trailer.h"
#include "core/hit.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include "ui/sound.h"
#include "ui/glass.h"
#include "core/anim.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CW 720.0f
#define IH 72.0f
#define PX 40.0f

static struct {
  int open, closing, mode; /* 0 chooser, 1 list, 2 fail */
  int idx, nlist, loading, x;
  unsigned tok, playTok;
  char type[16], id[SB_ID], title[256], imdb[24];
  int year;
  CineTrailer list[CINE_MAX];
  Screen *under;
  Tween in;
} C;

static Screen scr;
static CineUiSt ST;

static int year_of_meta(const cJSON *m) {
  const char *y = js_str(m, "year", js_str(m, "releaseInfo", ""));
  return cine_year_of(y);
}

static void sync_st(void) { ST.open = C.open; ST.mode = C.mode; ST.idx = C.idx; }

static void drop_overlay(void) {
  if (app_overlay == &scr) app_overlay = C.under;
  C.under = NULL;
}

static void close_it(void) {
  C.open = 0; C.closing = 0; C.mode = 0; C.idx = 0;
  cineui_st_close(&ST);
  tween_set(&C.in, 0);
  if (C.tok) { cine_cancel(C.tok); C.tok = 0; }
  if (C.playTok) { cine_cancel(C.playTok); C.playTok = 0; }
  drop_overlay();
}

static int on_detail(void) { return SCR == SCR_DETAIL; }

int cineui_visible(void) {
  sync_st();
  return cineui_st_visible(&ST, on_detail(), player_open());
}

static void on_list(const CineTrailer *list, int n, const char *err, void *ud) {
  (void)ud; C.tok = 0; C.loading = 0;
  if (err || !list) { C.x = 0; C.nlist = 0; return; }
  C.nlist = n < CINE_MAX ? n : CINE_MAX; C.x = C.nlist;
  if (C.nlist) memcpy(C.list, list, (size_t)C.nlist * sizeof *list);
}

void cineui_prefetch(const char *type, const char *id, const char *title, int year, const char *imdb) {
  if (!cine_ro() || !title || !*title) return;
  snprintf(C.type, sizeof C.type, "%s", type ? type : "");
  snprintf(C.id, sizeof C.id, "%s", id ? id : "");
  snprintf(C.title, sizeof C.title, "%s", title);
  snprintf(C.imdb, sizeof C.imdb, "%s", imdb ? imdb : "");
  C.year = year;
  int cached = cine_cached(C.title, C.year, C.imdb, C.list, CINE_MAX);
  if (cached >= 0) { C.nlist = cached; C.x = cached; C.loading = 0; return; }
  if (C.tok) cine_cancel(C.tok);
  C.loading = 1; C.x = -1;
  C.tok = cine_list(C.title, C.year, C.imdb, on_list, NULL);
}

void cineui_cancel(void) {
  if (C.tok) { cine_cancel(C.tok); C.tok = 0; }
  C.loading = 0;
  cineui_st_leave(&ST);
  close_it();
}

static void play_original(void) {
  char type[16], id[SB_ID], title[256];
  snprintf(type, sizeof type, "%s", C.type); snprintf(id, sizeof id, "%s", C.id); snprintf(title, sizeof title, "%s", C.title);
  cineui_st_select(&ST);
  close_it();
  detail_trailer_original(type, id, title);
}

static void show_fail(void) {
  if (!on_detail() || player_open()) { close_it(); return; }
  C.mode = 2; C.idx = 0; C.open = 1; C.closing = 0;
  cineui_st_open(&ST); ST.mode = 2;
  tween_set(&C.in, 1);
  if (app_overlay != &scr) C.under = app_overlay;
  app_overlay = &scr;
}

static void on_play(const CinePlay *p, const char *err, void *ud) {
  (void)ud; C.playTok = 0;
  if (!p || err || !p->url[0]) { show_fail(); return; }
  Stream s; memset(&s, 0, sizeof s);
  snprintf(s.url, sizeof s.url, "%s", p->url);
  snprintf(s.name, sizeof s.name, "%s", T("Cinemagia"));
  if (p->alt[0]) player_fallback(p->alt);
  char id[SB_ID]; snprintf(id, sizeof id, "%s", C.id);
  close_it();
  player_prepare("other", id, id, T("Trailer"));
  app_play(&s, "other", id, id, 0);
}

static void play_cine(int i) {
  if (i < 0 || i >= C.nlist) return;
  char page[512]; snprintf(page, sizeof page, "%s", C.list[i].page);
  cineui_st_select(&ST);
  close_it(); /* dismiss before the player / resolve starts */
  C.playTok = cine_play(page, on_play, NULL);
  if (!C.playTok) show_fail();
}

void cineui_open(const char *type, const char *id, const char *title) {
  if (!cine_ro()) { detail_trailer_original(type, id, title); return; }
  if (!on_detail() || player_open()) return;
  cJSON *m = sb_meta_cached(type, id);
  const char *nm = title && *title ? title : js_str(m, "name", "");
  char imdb[24]; trailer_imdb_id(m, id, imdb, sizeof imdb);
  cineui_prefetch(type, id, nm, year_of_meta(m), imdb);
  C.mode = 0; C.idx = 0; C.open = 1; C.closing = 0;
  cineui_st_open(&ST);
  tween_set(&C.in, 0); tween_to(&C.in, 1, 0.22f, EASE_OUT);
  if (app_overlay != &scr) C.under = app_overlay;
  app_overlay = &scr;
}

int cineui_open_p(void) { return C.open; }

static int rows(void) {
  if (C.mode == 1) return C.nlist;
  if (C.mode == 2) return 1; /* Play Original */
  return 2;
}

static int key(int k) {
  if (!C.open) { drop_overlay(); return -1; }
  int n = rows();
  if (k == K_BACK) {
    cineui_st_back(&ST);
    if (C.mode == 1) { C.mode = 0; C.idx = 0; return 1; }
    close_it(); return 1;
  }
  if (k == K_UP && C.idx > 0) { C.idx--; sound_focus(); }
  else if (k == K_DOWN && C.idx < n - 1) { C.idx++; sound_focus(); }
  else if (k == K_OK) {
    if (C.mode == 2) { play_original(); return 1; }
    if (C.mode == 1) { play_cine(C.idx); return 1; }
    if (C.idx == 1) { play_original(); return 1; }
    /* Cinemagia */
    if (C.loading) return 1;
    if (C.x <= 0) return 1;
    if (C.x == 1) { play_cine(0); return 1; }
    C.mode = 1; C.idx = 0; ST.mode = 1; ST.idx = 0; return 1;
  }
  return 1;
}

static void tick(float dt) { cine_tick(); tween_tick(&C.in, dt); }

static void draw(void) {
  if (!cineui_visible()) return;
  float a = C.in.v > 0.001f ? C.in.v : 1.0f; gfx_opacity_push(a);
  gfx_rect(0, 0, SB_W, SB_H, BLACK_A((int)(140 * a)));
  int n = rows(); float h = 88 + n * (IH + 8) + (C.mode == 2 ? 56 : 0);
  float x = (SB_W - CW) / 2, y = (SB_H - h) / 2;
  gfx_rrect(x, y, CW, h, 24, RGBA(18, 16, 28, 240));
  gfx_ring(x, y, CW, h, 24, 1.5f, WHITE_A(40));
  const char *hd = C.mode == 1 ? T("Cinemagia") : C.mode == 2 ? T("Trailer unavailable") : T("Trailer");
  text_draw(hd, x + PX, y + 28, 32, 700, WHITE_A(255), 0, CW - 2 * PX, ALIGN_LEFT);
  float yy = y + 80;
  if (C.mode == 2) {
    text_draw(T("Could not play the Cinemagia trailer"), x + PX, yy, 24, 500, WHITE_A(200), 0, CW - 2 * PX, ALIGN_LEFT);
    yy += 48;
    gfx_rrect(x + PX, yy, CW - 2 * PX, IH, 16, ACC | 0xff000000u);
    text_draw(T("Play Original"), x + PX + 24, yy + 20, 28, 700, ACC_FG, 0, 0, ALIGN_LEFT);
  } else if (C.mode == 1) {
    for (int i = 0; i < C.nlist; i++) {
      char lb[80]; snprintf(lb, sizeof lb, "%s %d (%s)", T("Trailer"), i + 1, C.list[i].dur);
      int f = i == C.idx;
      gfx_rrect(x + PX, yy, CW - 2 * PX, IH, 16, f ? (ACC | 0xff000000u) : WHITE_A(18));
      text_draw(lb, x + PX + 24, yy + 20, 28, f ? 700 : 600, f ? ACC_FG : WHITE_A(240), 0, 0, ALIGN_LEFT);
      hit_add(x + PX, yy, CW - 2 * PX, IH, NULL, NULL, i, 0);
      yy += IH + 8;
    }
  } else {
    char cine[64];
    if (C.loading || C.x < 0) snprintf(cine, sizeof cine, "%s (...)", T("Cinemagia"));
    else snprintf(cine, sizeof cine, "%s (%d)", T("Cinemagia"), C.x);
    int dim = !C.loading && C.x == 0;
    for (int i = 0; i < 2; i++) {
      int f = i == C.idx; const char *lb = i == 0 ? cine : T("Original");
      uint32_t bg = f ? (ACC | 0xff000000u) : WHITE_A(18);
      gfx_opacity_push(dim && i == 0 ? 0.4f : 1);
      gfx_rrect(x + PX, yy, CW - 2 * PX, IH, 16, bg);
      text_draw(lb, x + PX + 24, yy + 20, 28, f ? 700 : 600, f ? ACC_FG : WHITE_A(240), 0, 0, ALIGN_LEFT);
      gfx_opacity_pop();
      yy += IH + 8;
    }
  }
  gfx_opacity_pop();
}

static Screen scr = { NULL, NULL, key, tick, draw, NULL, NULL, NULL, NULL, NULL };

void cineui_tick(void) {
  cine_tick();
  if ((C.open || app_overlay == &scr) && (!on_detail() || player_open())) cineui_cancel();
  else if (!C.open && app_overlay == &scr) drop_overlay();
}
