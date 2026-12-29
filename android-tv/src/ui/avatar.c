#include "ui/avatar.h"
#include "core/mtsync.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/img.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>

static const char *IDS[AVATAR_N] = { "fox", "owl", "cat", "robot", "bear", "wolf", "panda", "lion", "frog", "penguin", "rabbit", "deer" };
static const unsigned COL[AVATAR_N] = {
  0xe07a3d, 0x6b5b95, 0xd4a017, 0x4f8fbf, 0x8d5a3c, 0x6d7b8a, 0x3d3d3d, 0xc4842a, 0x3f9b57, 0x2c3e50, 0xc97b84, 0xa56b3c
};

int avatar_preset_count(void) { return AVATAR_N; }
const char *avatar_preset_id(int i) { return i >= 0 && i < AVATAR_N ? IDS[i] : ""; }
const char *avatar_preset_url(int i) { (void)i; return ""; }

static int preset_index(const char *id) {
  if (!id) return -1;
  for (int i = 0; i < AVATAR_N; i++) if (!strcmp(IDS[i], id)) return i;
  return -1;
}

void avatar_draw_preset(const char *id, float cx, float cy, float d) {
  int i = preset_index(id); if (i < 0) i = 0;
  float r = d / 2;
  gfx_circle(cx, cy, r, 0xff000000u | COL[i]);
  uint32_t ink = 0xffffffffu, dark = 0xff1a1a1au;
  /* ears / extras, then eyes: simple shapes, no picture assets */
  if (i == 0 || i == 2 || i == 4 || i == 5 || i == 10 || i == 11) { /* fox cat bear wolf rabbit deer */
    gfx_circle(cx - r * 0.55f, cy - r * 0.55f, r * 0.28f, 0xff000000u | COL[i]);
    gfx_circle(cx + r * 0.55f, cy - r * 0.55f, r * 0.28f, 0xff000000u | COL[i]);
  }
  if (i == 1) { gfx_circle(cx - r * 0.38f, cy - r * 0.15f, r * 0.28f, 0xfff4e8c8u); gfx_circle(cx + r * 0.38f, cy - r * 0.15f, r * 0.28f, 0xfff4e8c8u); }
  if (i == 3) { gfx_rrect(cx - r * 0.55f, cy - r * 0.35f, r * 1.1f, r * 0.7f, r * 0.12f, 0xffd9e6f2u); }
  if (i == 6) { gfx_circle(cx - r * 0.42f, cy - r * 0.08f, r * 0.26f, dark); gfx_circle(cx + r * 0.42f, cy - r * 0.08f, r * 0.26f, dark); }
  if (i == 9) { gfx_circle(cx, cy + r * 0.15f, r * 0.42f, 0xfff7f7f7u); }
  float ex = r * 0.28f, ey = cy - r * 0.08f, er = r * 0.08f;
  gfx_circle(cx - ex, ey, er, i == 3 ? 0xff16324au : dark);
  gfx_circle(cx + ex, ey, er, i == 3 ? 0xff16324au : dark);
  gfx_circle(cx, cy + r * 0.28f, r * 0.08f, i == 9 ? 0xffe0a100u : ink);
}

void avatar_draw(float cx, float cy, float d) {
  const char *kind = mtsync_avatar_kind();
  if (kind && !strcmp(kind, "image")) {
    const char *path = mtsync_avatar_path();
    if (path && path[0]) {
      char url[640]; snprintf(url, sizeof url, "file://%s", path);
      float asp; GLuint t = img_get(url, (int)d, (int)d, &asp);
      if (t) { gfx_image(t, cx - d / 2, cy - d / 2, d, d, d / 2, 0xffffffffu, 0, 0, 1, 1); return; }
    }
  }
  if (kind && !strcmp(kind, "preset") && mtsync_avatar_id()[0]) { avatar_draw_preset(mtsync_avatar_id(), cx, cy, d); return; }
  const char *nm = mtsync_display_name();
  gfx_circle(cx, cy, d / 2, 0xff5b4b8au);
  char ini[2] = { nm && nm[0] ? (char)toupper((unsigned char)nm[0]) : '?', 0 };
  text_draw(ini, cx, cy - text_line_height((int)(d * 0.42f)) / 2.0f, (int)(d * 0.42f), 800, 0xffffffffu, 0, 0, ALIGN_CENTER);
}
