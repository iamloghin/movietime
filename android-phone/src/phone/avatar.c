#include "phone/avatar.h"
#include "phone/phone.h"
#include "core/movietime.h"
#include "core/movietime_json.h"
#include "ui/gfx.h"
#include "ui/img.h"
#include "ui/icon.h"
#include "ui/face.h"
#include <stdio.h>
#include <string.h>

static uint32_t rgb(unsigned c) { return 0xff000000u | c; }

static void face(float x, float y, float s, uint32_t bg) {
  gfx_circle(x + s / 2, y + s / 2, s / 2, rgb(bg));
}

static void eyes(float x, float y, float s, uint32_t c) {
  gfx_circle(x + s * 0.36f, y + s * 0.42f, s * 0.055f, rgb(c));
  gfx_circle(x + s * 0.64f, y + s * 0.42f, s * 0.055f, rgb(c));
}

/* Stremio Origin faces, drawn live in src/ui/face.c. Ids match the character order. */
static int origin_kind(const char *id) {
  static const char *const ids[] = {
    "cat", "dog", "bear", "bunny", "fox", "panda", "frog", "owl",
    "penguin", "mouse", "pig", "koala", "chick", "monster", "alien", "robot"
  };
  if (!id) return -1;
  for (int i = 0; i < 16; i++) if (!strcmp(id, ids[i])) return i;
  if (!strcmp(id, "rabbit")) return 3;
  if (!strcmp(id, "bird")) return 12;
  return -1;
}

static int pal_of(const char *id) {
  unsigned h = 2166136261u;
  if (id) for (const unsigned char *p = (const unsigned char *)id; *p; p++) h = (h ^ *p) * 16777619u;
  return (int)(h % FACE_PALETTES);
}

void ph_avatar_preset_draw(const char *id, float x, float y, float s) {
  if (!id) id = "";
  int kind = origin_kind(id);
  if (kind >= 0) {
    face_draw((unsigned)kind, pal_of(id), x + s / 2, y + s / 2, s, NULL, 1);
    return;
  }
  if (!strcmp(id, "lion")) {
    face(x, y, s, 0xd4a017);
    gfx_circle(x + s * 0.50f, y + s * 0.50f, s * 0.46f, rgb(0xc4841a));
    gfx_circle(x + s * 0.50f, y + s * 0.54f, s * 0.32f, rgb(0xf0d090));
    eyes(x, y + s * 0.08f, s, 0x3a2410);
    gfx_circle(x + s * 0.50f, y + s * 0.64f, s * 0.05f, rgb(0x8a4a20));
  } else {
    face(x, y, s, 0x3a4150);
    icon_draw("st_user", x + s * 0.22f, y + s * 0.22f, s * 0.56f, WHITE_A(230));
  }
}

void ph_avatar_draw(float x, float y, float s) {
  if (!strcmp(mt_avatar_kind(), "image") && mt_avatar_file()[0]) {
    char url[1200];
    snprintf(url, sizeof url, "file://%s", mt_avatar_file());
    float asp = 1;
    GLuint t = img_get(url, (int)s, (int)s, &asp);
    if (t) { gfx_image(t, x, y, s, s, s / 2, WHITE_A(255), 0, 0, 1, 1); return; }
  }
  if (!strcmp(mt_avatar_kind(), "preset") && mt_avatar_preset_ok(mt_avatar_id())) {
    ph_avatar_preset_draw(mt_avatar_id(), x, y, s);
    return;
  }
  ph_avatar_preset_draw("", x, y, s);
}
