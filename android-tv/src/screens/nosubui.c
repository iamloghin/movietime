/* "Vrei să continui fără subtitrare?" — TV D-pad modal, MovieTime dark + green. */
#include "screens/nosubui.h"
#include "screens/nosubui_state.h"
#include "screens/detail.h"
#include "screens/streams.h"
#include "screens/player.h"
#include "core/app.h"
#include "core/keys.h"
#include "core/mtsync.h"
#include "core/addons.h"
#include "core/stremio.h"
#include "core/i18n.h"
#include "core/hit.h"
#include "core/anim.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/sound.h"
#include <stdio.h>
#include <string.h>

#define NW 760.0f
#define BH 72.0f
#define PX 40.0f
#define MT_BG RGB(0x0f, 0x11, 0x15)
#define MT_GN RGB(0x33, 0xBE, 0x61)

static struct {
  int from_streams, over_player;
  NosubSnap snap;
  void (*go)(void);
  Screen *under;
  Tween in;
  char posted[192];
} U;

static Screen scr;
static NosubUiSt ST;

static int on_detail(void) { return SCR == SCR_DETAIL; }
static void open_popup(void);

static void drop_overlay(void) {
  if (app_overlay == &scr) app_overlay = U.under;
  U.under = NULL;
}

static void close_it(void) {
  nosubui_st_close(&ST);
  tween_set(&U.in, 0);
  U.go = NULL;
  drop_overlay();
}

static void fill_device(MtSubMiss *e) {
  MtHist h; memset(&h, 0, sizeof h); mtsync_fill_device(&h);
  snprintf(e->device_platform, sizeof e->device_platform, "android_tv");
  snprintf(e->device_name, sizeof e->device_name, "%s", h.device_name);
  snprintf(e->app_version, sizeof e->app_version, "%s", h.app_version);
}

static void post_key(const NosubSnap *s, char *out, size_t cap) {
  snprintf(out, cap, "%s|%s", s && s->item_id[0] ? s->item_id : "", s && s->video_id[0] ? s->video_id : "");
}

static void send_log(const NosubSnap *s, const char *action) {
  if (!s) return;
  char key[192]; post_key(s, key, sizeof key);
  if (key[0] && !strcmp(U.posted, key)) return;
  if (key[0]) snprintf(U.posted, sizeof U.posted, "%s", key);
  MtSubMiss e; memset(&e, 0, sizeof e);
  snprintf(e.item_id, sizeof e.item_id, "%s", s->item_id);
  snprintf(e.video_id, sizeof e.video_id, "%s", s->video_id);
  snprintf(e.item_type, sizeof e.item_type, "%s", s->item_type);
  snprintf(e.title, sizeof e.title, "%s", s->title);
  e.season = s->season; e.episode = s->episode;
  if (!e.season && !e.episode) nosub_season_episode(s->video_id, &e.season, &e.episode);
  e.npref = s->npref; for (int i = 0; i < s->npref && i < 3; i++) snprintf(e.preferred[i], sizeof e.preferred[0], "%s", s->preferred[i]);
  e.navail = s->navail; for (int i = 0; i < s->navail && i < 24; i++) snprintf(e.available[i], sizeof e.available[0], "%s", s->available[i]);
  e.total_subtitles = s->total_subtitles;
  e.naddons = s->naddons; for (int i = 0; i < s->naddons && i < 16; i++) snprintf(e.addons[i], sizeof e.addons[0], "%s", s->addons[i]);
  snprintf(e.source_addon, sizeof e.source_addon, "%s", s->source_addon);
  nosub_safe_name(s->source_name, s->source_addon, e.source_name, sizeof e.source_name);
  snprintf(e.reason, sizeof e.reason, "%s", nosub_reason(s->lookup_failed, s->total_subtitles));
  snprintf(e.action, sizeof e.action, "%s", action ? action : "");
  fill_device(&e);
  mtsync_subtitle_missing(&e);
}

static void add_sub_addons(NosubSnap *s) {
  if (!s) return;
  cJSON *a = sb_addons(); const cJSON *ad;
  if (a) cJSON_ArrayForEach(ad, a) {
    if (!addon_serves_subs(ad, s->item_type, s->video_id[0] ? s->video_id : s->item_id)) continue;
    nosub_snap_add_addon(s, addon_name(ad));
  }
  nosub_snap_add_addon(s, "OpenSubtitles");
}

static void restore_play(void) {
  if (U.over_player) { U.over_player = 0; player_close(); return; }
  if (U.from_streams && streams_open()) streams_close(0);
  U.from_streams = 0;
  detail_focus_play();
}

int nosubui_visible(void) {
  return nosubui_st_visible(&ST, on_detail(), player_open());
}

int nosubui_open_p(void) { return ST.open; }
void nosubui_hold(void) { if (ST.open && app_overlay != &scr) { if (!U.under) U.under = app_overlay; app_overlay = &scr; } }

void nosubui_cancel(void) {
  if (ST.open) {
    send_log(&U.snap, "cancelled");
    nosubui_st_cancel(&ST);
  }
  close_it();
  U.over_player = 0;
  ST.restore_play = 0;
}

void nosubui_session_reset(void) { U.posted[0] = 0; }

void nosubui_log_missing(const NosubSnap *snap) {
  if (!snap) return;
  send_log(snap, nosubok_has(snap->item_id) ? "auto_bypassed_remembered" : "missing_preferred_subtitles");
}

void nosubui_over_player(const NosubSnap *snap) {
  if (!snap || ST.open) return;
  NosubSnap s = *snap;
  add_sub_addons(&s);
  char id[SB_ID]; nosubok_norm(s.item_id, id, sizeof id);
  if (id[0]) snprintf(s.item_id, sizeof s.item_id, "%s", id);
  if (!s.season && !s.episode) nosub_season_episode(s.video_id, &s.season, &s.episode);
  U.snap = s; U.go = NULL; U.from_streams = 0; U.over_player = 1;
  open_popup();
}

static void open_popup(void) {
  nosubui_st_open(&ST);
  tween_set(&U.in, 0); tween_to(&U.in, 1, 0.22f, EASE_OUT);
  if (app_overlay != &scr) U.under = app_overlay;
  app_overlay = &scr;
}

int nosubui_before_play(const NosubSnap *snap, void (*go)(void), int from_streams) {
  if (!snap) return 1;
  NosubSnap s = *snap;
  add_sub_addons(&s);
  char id[SB_ID]; nosubok_norm(s.item_id, id, sizeof id);
  if (id[0]) snprintf(s.item_id, sizeof s.item_id, "%s", id);
  if (nosubok_has(s.item_id)) {
    send_log(&s, "auto_bypassed_remembered");
    return 1;
  }
  if (!s.season && !s.episode) nosub_season_episode(s.video_id, &s.season, &s.episode);
  U.snap = s; U.go = go; U.from_streams = from_streams; U.over_player = 0;
  open_popup();
  return 0;
}

static void do_confirm(void) {
  void (*go)(void) = U.go;
  NosubSnap s = U.snap;
  int over = U.over_player;
  nosubok_add(s.item_id);
  send_log(&s, "continued_without_subtitle");
  nosubui_st_confirm(&ST);
  close_it();
  U.from_streams = 0; U.over_player = 0;
  if (over) { player_resume(); return; }
  if (go) go();
}

static void do_cancel(void) {
  send_log(&U.snap, "cancelled");
  nosubui_st_cancel(&ST);
  close_it();
  restore_play();
  ST.restore_play = 0;
}

static void btn_act(int i, int b) { (void)b; ST.focus = i ? 1 : 0; if (ST.focus == 0) do_confirm(); else do_cancel(); }

static int key(int k) {
  if (!ST.open) { drop_overlay(); return -1; }
  if (k == K_BACK) { do_cancel(); return 1; }
  if (k == K_UP || k == K_LEFT) { if (ST.focus) { nosubui_st_move(&ST, -1); sound_focus(); } }
  else if (k == K_DOWN || k == K_RIGHT) { if (!ST.focus) { nosubui_st_move(&ST, 1); sound_focus(); } }
  else if (k == K_OK) { if (ST.focus == 0) do_confirm(); else do_cancel(); }
  return 1;
}

static void tick(float dt) { tween_tick(&U.in, dt); }

static void draw(void) {
  if (!nosubui_visible()) return;
  float a = U.in.v > 0.001f ? U.in.v : 1.0f; gfx_opacity_push(a);
  gfx_rect(0, 0, SB_W, SB_H, BLACK_A((int)(160 * a)));
  float nw = SB_W * 0.60f; if (nw > 1152) nw = 1152;
  const char *title = T("Continue without subtitles?");
  int lines = text_wrap_count(title, nw - 2 * PX, 3, 32, 700, 0); if (lines < 1) lines = 1;
  float h = 36 + lines * 40 + 28 + 2 * (BH + 12) + 28;
  float x = (SB_W - nw) / 2, y = (SB_H - h) / 2;
  gfx_rrect(x, y, nw, h, 24, MT_BG);
  gfx_ring(x, y, nw, h, 24, 2.0f, MT_GN);
  text_draw_wrapped(title, x + PX, y + 36, nw - 2 * PX, 3, 32, 700, WHITE_A(255), 0, ALIGN_LEFT, 40);
  float yy = y + 36 + lines * 40 + 28;
  const char *lb[2] = { T("Yes, continue"), T("Cancel") };
  for (int i = 0; i < 2; i++) {
    int f = i == ST.focus;
    gfx_rrect(x + PX, yy, nw - 2 * PX, BH, 16, f ? MT_GN : WHITE_A(18));
    text_draw(lb[i], x + PX + 24, yy + 20, 28, f ? 700 : 600, f ? RGB(0x0f, 0x11, 0x15) : WHITE_A(240), 0, 0, ALIGN_LEFT);
    hit_add(x + PX, yy, nw - 2 * PX, BH, NULL, btn_act, i, 0);
    yy += BH + 12;
  }
  gfx_opacity_pop();
}

static Screen scr = { NULL, NULL, key, tick, draw, NULL, NULL, NULL, NULL, NULL };

void nosubui_tick(void) {
  if ((ST.open || app_overlay == &scr) && !on_detail() && !player_open()) nosubui_cancel();
  else if (!ST.open && app_overlay == &scr) drop_overlay();
  else if (ST.open) nosubui_hold();
}
