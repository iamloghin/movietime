#include "ui/mtavatar.h"
#include "core/movietime.h"
#include "core/store.h"
#include "ui/face.h"
#include "ui/gfx.h"
#include "ui/img.h"
#include "ui/text.h"
#include "platform/plat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static unsigned seen;
static char imgUrl[1200];

static size_t unb64(const char *s, unsigned char *out, size_t cap) {
  static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  unsigned v = 0; int bits = 0; size_t n = 0;
  for (; s && *s && n < cap; s++) {
    if (*s == '=') break;
    const char *k = strchr(A, *s); if (!k) continue;
    v = v << 6 | (unsigned)(k - A); bits += 6;
    if (bits >= 8) { bits -= 8; out[n++] = (unsigned char)(v >> bits); }
  }
  return n;
}

static void ensure_image(void) {
  if (mt_avatar_kind() != MT_AV_IMAGE) { imgUrl[0] = 0; return; }
  if (seen == mt_avatar_serial() && imgUrl[0]) return;
  seen = mt_avatar_serial(); imgUrl[0] = 0;
  const char *du = mt_avatar_data_url(); if (!du || strncmp(du, "data:", 5)) return;
  const char *b64 = strstr(du, "base64,"); if (!b64) return; b64 += 7;
  size_t cap = strlen(b64) * 3 / 4 + 8; if (cap < 64 || cap > 2 * 1024 * 1024) return;
  unsigned char *raw = malloc(cap); if (!raw) return;
  size_t n = unb64(b64, raw, cap);
  const char *dir = plat_data_dir();
  if (n >= 24 && dir && dir[0]) {
    char path[1100]; snprintf(path, sizeof path, "%s/mt-avatar", dir);
    FILE *f = fopen(path, "wb"); if (f) { fwrite(raw, 1, n, f); fclose(f); snprintf(imgUrl, sizeof imgUrl, "file://%s", path); }
  }
  free(raw);
}

static unsigned pal_of(const char *id) {
  unsigned h = 2166136261u; for (; id && *id; id++) h = (h ^ (unsigned char)*id) * 16777619u; return h;
}

void mtavatar_draw_preset(const char *id, float cx, float cy, float d, float alpha) {
  if (!id || d <= 1 || alpha <= 0.002f) return;
  for (int i = 0; i < mt_preset_count(); i++) if (!strcmp(mt_preset_id(i), id) && mt_preset_url(i)[0]) {
    GLuint t = img_get_shaped(mt_preset_url(i), (int)d, (int)d, d / 2, 1);
    if (t) { gfx_image(t, cx - d / 2, cy - d / 2, d, d, d / 2, WHITE_A((int)(255 * alpha)), 0, 0, 1, 1); return; }
  }
  int kind = mt_preset_kind(id);
  if (kind >= 0) { FaceLife l = { 0, 0.08f, 0, 0 }; face_draw((unsigned)kind, (int)(pal_of(id) % FACE_PALETTES), cx, cy, d, &l, alpha); return; }
  gfx_circle(cx, cy, d / 2, col_alpha(0xff3A4A6Au, alpha));
  char ini[2] = { id[0] ? (char)toupper((unsigned char)id[0]) : '?', 0 };
  text_draw(ini, cx, cy - text_line_height((int)(d * 0.42f)) / 2.0f, (int)(d * 0.42f), 800, col_alpha(0xffffffffu, alpha), 0, 0, ALIGN_CENTER);
}

void mtavatar_draw(float cx, float cy, float d) {
  if (d <= 1) return;
  int kind = mt_avatar_kind();
  if (kind == MT_AV_PRESET) { mtavatar_draw_preset(mt_avatar_id(), cx, cy, d, 1); return; }
  if (kind == MT_AV_IMAGE) {
    ensure_image();
    if (imgUrl[0]) {
      GLuint t = img_get_shaped(imgUrl, (int)d, (int)d, d / 2, 1);
      if (t) { gfx_image(t, cx - d / 2, cy - d / 2, d, d, d / 2, 0xffffffffu, 0, 0, 1, 1); return; }
    }
  }
  gfx_circle(cx, cy, d / 2, 0xff3A4A6Au);
  const char *nm = mt_display_name(); char ini[8] = "?";
  if (nm && *nm) { ini[0] = (char)toupper((unsigned char)nm[0]); ini[1] = 0; }
  text_draw(ini, cx, cy - text_line_height((int)(d * 0.48f)) / 2.0f, (int)(d * 0.48f), 800, 0xffffffffu, 0, 0, ALIGN_CENTER);
}
