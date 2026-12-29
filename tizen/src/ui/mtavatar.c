#include "ui/mtavatar.h"
#include "core/movietime.h"
#include "ui/face.h"
#include "ui/gfx.h"
#include "ui/img.h"
#include "ui/text.h"
#include <string.h>

void mt_avatar_draw(float cx, float cy, float d, float alpha) {
  if (d <= 1 || alpha <= 0.002f) return;
  const char *kind = mt_avatar_kind();
  if (kind && !strcmp(kind, "image")) {
    const char *src = mt_avatar_file();
    GLuint t = src && *src ? img_get_shaped(src, (int)d, (int)d, d / 2, 1) : 0;
    if (t) { gfx_image(t, cx - d / 2, cy - d / 2, d, d, 0, WHITE_A((int)(255 * alpha)), 0, 0, 1, 1); return; }
  }
  int face = -1, pal = 4;
  if (kind && !strcmp(kind, "preset")) {
    const char *id = mt_avatar_id();
    for (int i = 0; i < mt_avatar_preset_count(); i++) if (!strcmp(mt_avatar_preset_id(i), id)) {
      pal = i % FACE_PALETTES;
      const char *url = mt_avatar_preset_url(i);
      if (url && *url) { GLuint t = img_get_shaped(url, (int)d, (int)d, d / 2, 1); if (t) { gfx_image(t, cx - d / 2, cy - d / 2, d, d, 0, WHITE_A((int)(255 * alpha)), 0, 0, 1, 1); return; } }
    }
    face = mt_avatar_face(id);
  }
  if (face >= 0) { face_draw((unsigned)face, pal, cx, cy, d, NULL, alpha); return; }
  if (alpha < 1) gfx_opacity_push(alpha);
  gfx_circle(cx, cy, d / 2, RGB(0x24, 0x21, 0x2e));
  const char *nm = mt_display_name();
  char ini[2] = { '?', 0 };
  if (nm && *nm) ini[0] = *nm;
  else { const char *id = mt_profile_id(); if (id && *id) ini[0] = id[0]; }
  text_draw(ini, cx, cy - text_line_height((int)(d * 0.42f)) / 2.0f, (int)(d * 0.42f), 800, WHITE_A(255), 0, 0, ALIGN_CENTER);
  if (alpha < 1) gfx_opacity_pop();
}
