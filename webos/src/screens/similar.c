/* Similar: a grid of titles of the same genre. Also a person's page (OK on a face on a title page):
   photo, name, bio, then the titles they acted, directed, wrote or created. */
#include "screens/similar.h"
#include "core/keys.h"
#include "core/i18n.h"
#include "core/json.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include "ui/img.h"
#include "screens/sheet.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "core/hit.h"
#include "core/net.h"
#include "core/coll.h"
#include "core/taste.h"
#include "core/person.h"
#include "core/movietime.h"
#include "core/ratings.h"

#define COLS 6
static struct { DetailParams p; ItemList items; int idx; char title[300], sub[200]; int loading, empty, person, coll, pendTmdb; double pendAt; unsigned collVer; char from[16], ckey[24]; double loadT0; struct { float x, y; int shown; Timer1 pop; } ring; Tween gridY; Timer1 fade; Nudge nudge; unsigned gen; } G;
static PersonPage PP; static int pRow, pCol, pNrow; static const char *pLab[4]; static PersonCredit *pCred[4]; static int pCnt[4];
static void person_rows(void) {
  pNrow = 0;
  if (PP.nActing) { pLab[pNrow] = T("As actor"); pCred[pNrow] = PP.acting; pCnt[pNrow++] = PP.nActing; }
  if (PP.nDirecting) { pLab[pNrow] = T("Director"); pCred[pNrow] = PP.directing; pCnt[pNrow++] = PP.nDirecting; }
  if (PP.nWriting) { pLab[pNrow] = T("Writer"); pCred[pNrow] = PP.writing; pCnt[pNrow++] = PP.nWriting; }
  if (PP.nCreator) { pLab[pNrow] = T("Creator"); pCred[pNrow] = PP.creator; pCnt[pNrow++] = PP.nCreator; }
  if (pRow >= pNrow) pRow = pNrow ? pNrow - 1 : 0;
  if (pNrow && pCol >= pCnt[pRow]) pCol = pCnt[pRow] - 1;
  G.loading = 0; G.empty = pNrow == 0; timer_start(&G.fade, 0.3f); G.ring.shown = 0;
}
static void on_mt_person(int st, const unsigned char *body, size_t len, void *ud) {
  if ((unsigned)(uintptr_t)ud != G.gen || SCR != SCR_SIM) return;
  memset(&PP, 0, sizeof PP);
  if (st == 200 && body && len && person_parse((const char *)body, &PP)) {
    if (PP.name[0]) snprintf(G.title, sizeof G.title, "%s", PP.name);
    if (PP.photo[0]) snprintf(G.p.it.poster, sizeof G.p.it.poster, "%s", PP.photo);
  } else {
    snprintf(PP.name, sizeof PP.name, "%s", G.p.it.name);
    snprintf(PP.photo, sizeof PP.photo, "%s", G.p.it.poster);
  }
  person_rows();
}
static void person_load(void) {
  memset(&PP, 0, sizeof PP); pRow = pCol = 0;
  snprintf(PP.name, sizeof PP.name, "%s", G.p.it.name); snprintf(PP.photo, sizeof PP.photo, "%s", G.p.it.poster);
  if (!person_id_ok(G.p.it.id)) { person_rows(); return; }
  char url[256], hdr[80]; snprintf(url, sizeof url, "%s/api/v1/person/%s", MT_BASE, G.p.it.id);
  mt_profile_hdr(hdr, sizeof hdr);
  if (hdr[0]) net_get_hdr(url, hdr, on_mt_person, (void *)(uintptr_t)G.gen);
  else net_get(url, on_mt_person, (void *)(uintptr_t)G.gen);
}
/* More like this (core/taste.h): the film's collection first, then the titles the graph reaches from this one by
   several paths, then the same-genre list to fill it up; the genre list shows first if it comes first, the graph's
   answer takes its place (a quiet fade, the focus on the first card) */
static ItemList simG, simC; static int simGot, catGot; static double catAt;
static void sim_merge(void) {
  if (!catGot && !simGot) return; int had = G.items.n; char focusId[SB_ID] = ""; if (G.idx < G.items.n) snprintf(focusId, sizeof focusId, "%s", G.items.items[G.idx].id);
  itemlist_clear(&G.items); G.items.items = calloc(40, sizeof(Item)); G.items.n = 0;
  #define ADD(ITM) do { const Item *x_ = (ITM); int dup_ = !strcmp(x_->id, G.p.it.id) || taste_hidden(x_->id); for (int q_ = 0; q_ < G.items.n && !dup_; q_++) dup_ = !strcmp(G.items.items[q_].id, x_->id); if (!dup_ && G.items.n < 40) G.items.items[G.items.n++] = *x_; } while (0)
  { char key[24]; const char *cn = NULL; if (!strcmp(G.p.it.type, "movie") && coll_of(G.p.it.type, G.p.it.id, key, sizeof key, &cn) == 1) { const Coll *c = coll_get(key); /* (its own films, in order, that have their IMDb id) */
      for (int k = 0; c && k < c->n; k++) { if (!c->part[k].id[0]) continue; Item it; memset(&it, 0, sizeof it); snprintf(it.id, sizeof it.id, "%s", c->part[k].id); snprintf(it.type, sizeof it.type, "%s", c->part[k].type[0] ? c->part[k].type : "movie"); snprintf(it.name, sizeof it.name, "%s", c->part[k].name); snprintf(it.poster, sizeof it.poster, "%s", c->part[k].poster); ADD(&it); } } }
  for (int i = 0; i < simG.n; i++) ADD(&simG.items[i]);
  for (int i = 0; i < simC.n && G.items.n < (simG.n ? 30 : 40); i++) ADD(&simC.items[i]);
  #undef ADD
  G.loading = 0; G.empty = G.items.n == 0; if (!had) { timer_start(&G.fade, 0.3f); G.idx = 0; } else { G.idx = 0; for (int i = 0; i < G.items.n; i++) if (!strcmp(G.items.items[i].id, focusId)) G.idx = i; } G.ring.shown = 0; }
static void on_sim(ItemList *l, void *ud) { if ((unsigned)(uintptr_t)ud != G.gen || SCR != SCR_SIM) { if (l) itemlist_free(l); return; } itemlist_clear(&simG); if (l) { simG = *l; free(l); } simGot = 1; sim_merge(); }
static void on_cat(ItemList *l, int cached, void *ud) {
  (void)cached; if ((unsigned)(uintptr_t)ud != G.gen || SCR != SCR_SIM) { itemlist_free(l); return; }
  itemlist_clear(&simC); simC = *l; free(l); taste_hide_list(&simC); catGot = 1;
  if (simGot || !SB_TASTE_MORE || !sb_is_imdb(G.p.it.id)) { sim_merge(); return; }
  catAt = app_now(); /* (the graph's answer waited for a moment, so the grid does not change under the focus) */
}
static void on_meta(cJSON *m, void *ud) {
  if ((unsigned)(uintptr_t)ud != G.gen || SCR != SCR_SIM) return;
  const char *nm = js_str(m, "name", G.p.it.name); if (*nm) snprintf(G.title, sizeof G.title, "%s", T1(SB_TASTE_MORE ? "More like {name}" : "Similar to {name}", "name", nm));
  const cJSON *gs = js_arr(m, "_genresEn"); if (!gs || !cJSON_GetArraySize(gs)) gs = js_arr(m, "genres"); /* Cinemeta's English genre, also when the page shows it translated */
  const char *g = gs && cJSON_GetArraySize(gs) && cJSON_IsString(cJSON_GetArrayItem(gs, 0)) ? cJSON_GetArrayItem(gs, 0)->valuestring : "";
  for (const char *q = g; *q; q++) if ((unsigned char)*q >= 0x80) { g = ""; break; } /* a translated name: the top titles instead */
  char u[512], ge[128] = ""; if (*g) { const char *s = g; char *d = ge; while (*s && d < ge + 120) { if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-') *d++ = *s; else { snprintf(d, 4, "%%%02X", (unsigned char)*s); d += 3; } s++; } *d = 0; }
  if (ge[0]) snprintf(u, sizeof u, CINEMETA "/catalog/%s/top/genre=%s.json", G.p.it.type, ge); else snprintf(u, sizeof u, CINEMETA "/catalog/%s/top.json", G.p.it.type);
  sb_catalog_url(u, G.p.it.type, 31, on_cat, (void *)(uintptr_t)G.gen);
}
static void sim_start(void) { itemlist_clear(&simG); itemlist_clear(&simC); simGot = catGot = 0; if (SB_TASTE_MORE && sb_is_imdb(G.p.it.id)) { if (!strcmp(G.p.it.type, "movie")) { char key[24]; const char *cn; coll_of(G.p.it.type, G.p.it.id, key, sizeof key, &cn); } taste_similar(G.p.it.type, G.p.it.id, on_sim, (void *)(uintptr_t)G.gen); } }
/* a collection (from a film's page or the Library's Collections): its films in the order they came out, the one it
   was opened from marked, the focus on the first not watched yet, over the collection's own backdrop */
static void coll_show(void) {
  if (!G.coll || G.collVer == coll_version()) return; G.collVer = coll_version(); int was = !G.loading; /* (shown already: its films' ids filled in place, the focus kept) */
  const Coll *c = coll_get(G.ckey); if (!c) { if (app_now() - G.loadT0 > 30) { G.loading = 0; G.empty = 1; } return; }
  itemlist_clear(&G.items); G.items.items = calloc((size_t)(c->n ? c->n : 1), sizeof(Item)); G.items.n = 0; int first = -1;
  for (int i = 0; i < c->n; i++) { Item *it = &G.items.items[G.items.n++]; if (c->part[i].id[0]) snprintf(it->id, sizeof it->id, "%s", c->part[i].id); else snprintf(it->id, sizeof it->id, "tmdb:%d", c->part[i].tmdb); /* (its IMDb id on its way) */ snprintf(it->type, sizeof it->type, "%s", c->part[i].type[0] ? c->part[i].type : "movie"); snprintf(it->name, sizeof it->name, "%s", c->part[i].name); snprintf(it->poster, sizeof it->poster, "%s", c->part[i].poster);
    if (c->part[i].year) snprintf(it->metaLine, sizeof it->metaLine, "%d", c->part[i].year); if (first < 0 && !lib_item_watched(it)) first = i; }
  if (c->name[0]) snprintf(G.title, sizeof G.title, "%s", c->name);
  { char n[16]; snprintf(n, sizeof n, "%d", c->n); int y0 = c->n ? c->part[0].year : 0, y1 = c->n ? c->part[c->n - 1].year : 0; char yr[24] = ""; if (y0 && y1 && y1 != y0) snprintf(yr, sizeof yr, "  ·  %d\xe2\x80\x93%d", y0, y1); else if (y0) snprintf(yr, sizeof yr, "  ·  %d", y0);
    int nf = 0; for (int i = 0; i < c->n; i++) if (strcmp(c->part[i].type, "series")) nf++; /* (films alone: "8 films"; with shows: "6 titles") */
    snprintf(G.sub, sizeof G.sub, "%s%s", nf == c->n ? T1("{n} films", "n", n) : T1("{n} titles", "n", n), yr); }
  if (was) { if (G.idx >= G.items.n) G.idx = G.items.n ? G.items.n - 1 : 0; return; }
  G.loading = 0; G.empty = G.items.n == 0; timer_start(&G.fade, 0.3f); G.idx = first >= 0 ? first : 0; G.ring.shown = 0;
  if (c->backdrop[0]) bg_set(c->backdrop, 0, c->poster);
}
static void enter(const void *pp) {
  if (pp) G.p = *(const DetailParams *)pp; G.gen++; itemlist_clear(&G.items); G.idx = 0; G.loading = 1; G.loadT0 = app_now(); G.empty = 0; G.ring.shown = 0; tween_set(&G.gridY, 0);
  G.person = !strcmp(G.p.it.type, "person"); G.coll = !strcmp(G.p.it.type, "collection"); G.sub[0] = 0;
  if (G.coll) { snprintf(G.ckey, sizeof G.ckey, "%s", G.p.it.id + 5); G.loadT0 = app_now(); G.collVer = 0; snprintf(G.from, sizeof G.from, "%s", G.p.it.videoId); snprintf(G.title, sizeof G.title, "%s", G.p.it.name[0] ? G.p.it.name : T("Collection")); coll_show(); return; }

  if (G.person) { snprintf(G.title, sizeof G.title, "%s", G.p.it.name); person_load(); return; }
  snprintf(G.title, sizeof G.title, "%s", T(SB_TASTE_MORE ? "More like this" : "Similar"));
  sim_start(); sb_meta(G.p.it.type, G.p.it.id, on_meta, (void *)(uintptr_t)G.gen);
}
static const Item *focused(void) {
  if (G.person) return pNrow && pCol < pCnt[pRow] ? &pCred[pRow][pCol].it : NULL;
  return G.idx < G.items.n ? &G.items.items[G.idx] : NULL; }
static void open_it(const Item *it) { if (!strncmp(it->id, "tmdb:", 5)) { G.pendTmdb = atoi(it->id + 5); G.pendAt = app_now(); return; } /* (its IMDb id on its way: opened when it comes, see tick) */
  DetailParams p; memset(&p, 0, sizeof p); p.it = *it; app_go(SCR_DETAIL, &p, 0); }
static int person_key(int k) {
  if (!pNrow) { if (k == K_UP) topnav_focus(); return k != K_BACK; }
  if (k == K_RIGHT) { if (pCol + 1 < pCnt[pRow]) pCol++; else nudge_start(&G.nudge, k); }
  else if (k == K_LEFT) { if (pCol > 0) pCol--; else nudge_start(&G.nudge, k); }
  else if (k == K_DOWN) { if (pRow + 1 < pNrow) { pRow++; if (pCol >= pCnt[pRow]) pCol = pCnt[pRow] - 1; } else nudge_start(&G.nudge, k); }
  else if (k == K_UP) { if (pRow > 0) { pRow--; if (pCol >= pCnt[pRow]) pCol = pCnt[pRow] - 1; } else { topnav_focus(); return 1; } }
  else if (k == K_OK) { open_it(&pCred[pRow][pCol].it); return 1; }
  else if (k == K_BACK) return 0;
  return 1;
}
static int key(int k) {
  if (G.person) return person_key(k);
  if (!G.items.n) { if (k == K_UP) topnav_focus(); return k != K_BACK; } int i0 = G.idx;
  if (k == K_RIGHT) G.idx = G.idx + 1 < G.items.n ? G.idx + 1 : G.idx;
  else if (k == K_LEFT) { if (G.idx > 0) G.idx--; }
  else if (k == K_DOWN) G.idx = G.idx + COLS < G.items.n ? G.idx + COLS : (G.items.n - 1 > G.idx && G.idx / COLS < (G.items.n - 1) / COLS ? G.items.n - 1 : G.idx);
  else if (k == K_UP) { if (G.idx - COLS >= 0) G.idx -= COLS; else { topnav_focus(); return 1; } }
  else if (k == K_OK) { open_it(&G.items.items[G.idx]); return 1; }
  else if (k == K_BACK) return 0;
  if (G.idx == i0) nudge_start(&G.nudge, k);
  return 1;
}
#define ROWH (CARD_H + 26.0f)
/* the text art of the titles around the focus, for their pages (drawn there at 520x175): ready when one opens */
static void logos_ahead(void) { static double at0; double now = app_now(); if (now - at0 < 0.5) return; at0 = now;
  for (int i = G.idx - COLS; i <= G.idx + COLS; i++) { if (i < 0 || i >= G.items.n) continue; char lu[512]; sb_logo_of(&G.items.items[i], lu, sizeof lu); if (lu[0]) img_prefetch_pri(lu, 520, 175); } }
static void tick(float dt) {
  if (G.person) { timer_tick(&G.ring.pop, dt); timer_tick(&G.fade, dt); nudge_tick(&G.nudge, dt); tween_tick(&G.gridY, dt);
    float y = pRow > 0 ? pRow * (CARD_H + 70) : 0; tween_to(&G.gridY, -y, 0.3f, EASE_OUT);
    { static int lastR = -1, lastC = -1; if (pRow != lastR || pCol != lastC) { ratings_scroll(); lastR = pRow; lastC = pCol; } }
    return; }
  coll_show(); logos_ahead();
  if (!G.person && !G.coll && catGot && !simGot && catAt > 0 && app_now() - catAt > 2.5) { catAt = 0; sim_merge(); } /* (the graph slow: the genre list now; its answer replaces it when it comes) */
  if (G.pendTmdb) { if (app_now() - G.pendAt > 15) G.pendTmdb = 0; else for (int i = 0; i < G.items.n; i++) { const Coll *c = coll_get(G.ckey); if (!c) break; for (int k = 0; k < c->n; k++) if (c->part[k].tmdb == G.pendTmdb && c->part[k].id[0]) { Item it = G.items.items[i]; for (int q = 0; q < G.items.n; q++) if (!strcmp(G.items.items[q].id, c->part[k].id)) it = G.items.items[q]; G.pendTmdb = 0; open_it(&it); return; } break; } } /* (a film picked before its id came) */
  timer_tick(&G.ring.pop, dt); tween_tick(&G.gridY, dt); timer_tick(&G.fade, dt); nudge_tick(&G.nudge, dt);
  int row = G.idx / COLS; float y = row > 1 ? (row - 1) * ROWH : 0; tween_to(&G.gridY, -y, 0.3f, EASE_OUT);
  /* the ring jumps to the card and lands with a small pop (never glides across the others) */
  if (G.items.n) { int rtl = app_rtl(); float cx = 48 + 14 + (G.idx % COLS) * (CARD_W + CARD_GAP), cy = 16 + row * ROWH; if (rtl) cx = SB_W - cx - CARD_W;
    if (!G.ring.shown || G.ring.x != cx || G.ring.y != cy) { static double last; int pop = !G.ring.shown || focus_pops(&last); G.ring.x = cx; G.ring.y = cy; G.ring.shown = 1; if (pop) timer_start(&G.ring.pop, 0.2f); else G.ring.pop.on = 0; } } /* held: it jumps, lit */
}
static int origin(float *x, float *y) {
  if (G.person) { if (topNav.active || !pNrow) return 0; float cx = 48 + pCol * (CARD_W + CARD_GAP); if (app_rtl()) cx = SB_W - cx - CARD_W; *x = cx + CARD_W / 2; *y = 380 + G.gridY.v + pRow * (CARD_H + 70) + 36 + CARD_H / 2; return 1; }
  if (topNav.active || G.idx >= G.items.n) return 0; int row = G.idx / COLS; float cx = 48 + 14 + (G.idx % COLS) * (CARD_W + CARD_GAP); if (app_rtl()) cx = SB_W - cx - CARD_W; *x = cx + CARD_W / 2; *y = 120 + 104 + G.gridY.v + 16 + row * ROWH + CARD_H / 2; return 1; }
static void sim_focus(int i, int b) { (void)b; int was = topNav.active; topNav.active = 0; if (was || G.idx != i) G.idx = i; }
static void person_focus(int a, int b) { int was = topNav.active; topNav.active = 0; if (was || pRow != a || pCol != b) { pRow = a; pCol = b; } }
static void person_draw(void) {
  int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  float px = rtl ? SB_W - 48 - 160 : 48, py = 120;
  if (PP.photo[0]) { float asp; GLuint t = img_get(PP.photo, 160, 240, &asp); if (t) gfx_image(t, px, py, 160, 240, 16, WHITE_A(255), 0, 0, 1, 1); else ph_box(px, py, 160, 240, 16); }
  else ph_box(px, py, 160, 240, 16);
  float tx = rtl ? px - 28 : px + 188, tw = SB_W - 48 - 188 - 48;
  text_draw(PP.name[0] ? PP.name : G.title, tx, py, 40, 800, WHITE_A(255), -0.6f, tw, al);
  if (PP.bio[0]) text_draw_wrapped(PP.bio, tx, py + 56, tw, 4, 22, 400, WHITE_A(200), 0, al, 28);
  float top = 380; gfx_clip_push(34, top - 8, SB_W - 34, SB_H - top + 8);
  gfx_offset_push(nudge_x(&G.nudge), nudge_y(&G.nudge) + top + G.gridY.v);
  if (G.loading) text_draw(T("Loading…"), rtl ? SB_W - 48 : 48, 20, 24, 500, WHITE_A(180), 0, 0, al);
  else if (!pNrow) text_draw(T("No titles found."), rtl ? SB_W - 48 : 48, 20, 24, 400, WHITE_A(180), 0, 0, al);
  for (int r = 0; r < pNrow; r++) {
    float y = r * (CARD_H + 70);
    text_draw(pLab[r], rtl ? SB_W - 48 : 48, y, 26, 700, WHITE_A(230), 0, SB_W - 96, al);
    for (int i = 0; i < pCnt[r]; i++) {
      float x = 48 + i * (CARD_W + CARD_GAP); if (rtl) x = SB_W - x - CARD_W;
      int foc = !topNav.active && r == pRow && i == pCol;
      unsigned long long lk = lift_key(&PP, r * 32 + i);
      lift_begin(lk, foc, 0, x, y + 36, CARD_W, CARD_H, CARD_R);
      card_draw(&pCred[r][i].it, x, y + 36, 0, 1, abs(r - pRow) <= 1);
      lift_end(lk, x, y + 36, CARD_W, CARD_H, CARD_R);
      hit_add(x, y + 36, CARD_W, CARD_H, person_focus, NULL, r, i);
    }
  }
  gfx_offset_pop(); gfx_clip_pop();
}
static void draw(void) {
  if (G.person) { person_draw(); return; }
  int rtl = app_rtl();
  text_draw(G.title, rtl ? SB_W - 48 : 48, 120, 44, 800, WHITE_A(255), -0.8f, SB_W - 96, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  if (G.sub[0]) text_draw(G.sub, rtl ? SB_W - 48 : 48, 120 + 58, 24, 600, WHITE_A(180), 0, SB_W - 96, rtl ? ALIGN_RIGHT : ALIGN_LEFT); /* (a collection: how many films, which years) */
  float top = 120 + 104; gfx_clip_push(34, top - 28, SB_W - 34, SB_H - top + 28); /* (from 28 above the grid: the first line's focused card grows 9% and has its outline; cut at the grid's top, its top edge was lost) */
  float fa = G.fade.on ? 1 - powf(1 - timer_x(&G.fade), 2) : 1; gfx_opacity_push(fa);
  gfx_offset_push(nudge_x(&G.nudge), nudge_y(&G.nudge) + top + G.gridY.v);
  if (G.loading) { /* loading: a thin line under the title, a short accent stroke sweeping along it */
    double t = app_now() - G.loadT0; float in = (float)((t - 0.15) / 0.3); in = in < 0 ? 0 : in > 1 ? 1 : in;
    if (in > 0) { float W = 360, x0 = rtl ? SB_W - 48 - 40 - W : 48 + 40, ph = (float)fmod(t, 1.4) / 1.4f, e = ph * ph * (3 - 2 * ph), sw = W * 0.32f, sx = x0 - sw + (W + sw) * e;
      gfx_opacity_push(in); gfx_rrect(x0, 52, W, 3, 1.5f, WHITE_A(22));
      float l = sx < x0 ? x0 : sx, r = sx + sw > x0 + W ? x0 + W : sx + sw; if (r - l > 1) gfx_rrect(l, 52, r - l, 3, 1.5f, ACC); gfx_opacity_pop(); } } /* the stroke enters and leaves at the line's ends */
  if (G.empty && !G.loading) text_draw(T("Nothing found."), rtl ? SB_W - 48 - 40 : 48 + 40, 40, 27, 400, WHITE_A(191), 0, 0,
 rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  /* the cards; the focused one last, over its neighbours as it grows */
  int fi = !topNav.active && G.idx < G.items.n ? G.idx : -1; float hp = app_hold_progress();
  for (int pass = 0; pass < 2; pass++) for (int i = 0; i < G.items.n; i++) { if ((i == fi) != pass) continue;
    int row = i / COLS; float y = 16 + row * ROWH; if (y + G.gridY.v > SB_H - top || y + CARD_H + G.gridY.v < 0) continue;
    float x = 48 + 14 + (i % COLS) * (CARD_W + CARD_GAP); if (rtl) x = SB_W - x - CARD_W; unsigned long long lk = lift_key(&G, i);
    lift_begin(lk, pass, pass ? hp : 0, x, y, CARD_W, CARD_H, CARD_R);
    card_draw(&G.items.items[i], x, y, 0, 1, abs(row - G.idx / COLS) <= 2);
    if (G.coll && G.from[0] && !strcmp(G.items.items[i].id, G.from)) { /* the one it was opened from: a quiet glass tag in its corner (the app's pill: dark glass, a fine edge, an accent dot) */
      const char *tf = T(strcmp(G.items.items[i].type, "series") ? "This film" : "This show"); float fs = 18, tw = text_width(tf, fs, 700, 0.2f), h = 34, w = 14 + 8 + 9 + tw + 14, px = rtl ? x + CARD_W - 12 - w : x + 12, py = y + 12;
      gfx_shadow(px, py + 4, w, h, h / 2, 14, BLACK_A(90)); gfx_rrect(px, py, w, h, h / 2, BLACK_A(165)); gfx_ring(px, py, w, h, h / 2, 1.2f, WHITE_A(44));
      gfx_circle(px + 14 + 4, py + h / 2, 4, ACC2 | 0xff000000u); text_draw(tf, px + 14 + 8 + 9, py + (h - text_line_height(fs)) / 2, fs, 700, WHITE_A(240), 0.2f, 0, ALIGN_LEFT); }
    if (pass && hp > 0) hold_trace_draw(x, y, CARD_W, CARD_H, CARD_R, ease_apply(EASE_IN_OUT, hp));
    lift_end(lk, x, y, CARD_W, CARD_H, CARD_R); hit_add(x, y, CARD_W, CARD_H, sim_focus, NULL, i, 0); }
  gfx_offset_pop(); gfx_opacity_pop(); gfx_clip_pop();
}
Screen simScreen = { enter, NULL, key, tick, draw, focused, open_it, NULL, origin };
