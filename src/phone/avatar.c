#include "phone/avatar.h"
#include "phone/phone.h"
#include "core/movietime.h"
#include "core/movietime_json.h"
#include "ui/gfx.h"
#include "ui/img.h"
#include "ui/icon.h"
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

void ph_avatar_preset_draw(const char *id, float x, float y, float s) {
  if (!id) id = "";
  if (!strcmp(id, "fox")) {
    face(x, y, s, 0xe07a2f);
    gfx_circle(x + s * 0.28f, y + s * 0.22f, s * 0.16f, rgb(0xe07a2f));
    gfx_circle(x + s * 0.72f, y + s * 0.22f, s * 0.16f, rgb(0xe07a2f));
    gfx_circle(x + s * 0.50f, y + s * 0.62f, s * 0.16f, rgb(0xf4d7b0));
    eyes(x, y, s, 0x2a1a10);
  } else if (!strcmp(id, "owl")) {
    face(x, y, s, 0x8a6232);
    gfx_circle(x + s * 0.36f, y + s * 0.44f, s * 0.16f, rgb(0xf3e6c4));
    gfx_circle(x + s * 0.64f, y + s * 0.44f, s * 0.16f, rgb(0xf3e6c4));
    eyes(x, y, s, 0x1c140c);
    gfx_circle(x + s * 0.50f, y + s * 0.62f, s * 0.06f, rgb(0xe0a020));
  } else if (!strcmp(id, "cat")) {
    face(x, y, s, 0x6d7380);
    gfx_rrect(x + s * 0.16f, y + s * 0.08f, s * 0.22f, s * 0.28f, s * 0.04f, rgb(0x6d7380));
    gfx_rrect(x + s * 0.62f, y + s * 0.08f, s * 0.22f, s * 0.28f, s * 0.04f, rgb(0x6d7380));
    eyes(x, y, s, 0x1a1c22);
    gfx_circle(x + s * 0.50f, y + s * 0.60f, s * 0.045f, rgb(0xe7a0b0));
  } else if (!strcmp(id, "robot")) {
    gfx_rrect(x + s * 0.12f, y + s * 0.18f, s * 0.76f, s * 0.68f, s * 0.12f, rgb(0x3d6f9c));
    gfx_rect(x + s * 0.46f, y + s * 0.06f, s * 0.08f, s * 0.14f, rgb(0x3d6f9c));
    gfx_circle(x + s * 0.50f, y + s * 0.08f, s * 0.05f, rgb(0xf0c14a));
    gfx_rrect(x + s * 0.26f, y + s * 0.36f, s * 0.16f, s * 0.12f, s * 0.03f, rgb(0xd7f3ff));
    gfx_rrect(x + s * 0.58f, y + s * 0.36f, s * 0.16f, s * 0.12f, s * 0.03f, rgb(0xd7f3ff));
    gfx_rrect(x + s * 0.34f, y + s * 0.62f, s * 0.32f, s * 0.08f, s * 0.03f, rgb(0xd7f3ff));
  } else if (!strcmp(id, "bear")) {
    face(x, y, s, 0x8d5a32);
    gfx_circle(x + s * 0.24f, y + s * 0.24f, s * 0.14f, rgb(0x8d5a32));
    gfx_circle(x + s * 0.76f, y + s * 0.24f, s * 0.14f, rgb(0x8d5a32));
    gfx_circle(x + s * 0.50f, y + s * 0.62f, s * 0.16f, rgb(0xd7b08a));
    eyes(x, y, s, 0x24160e);
  } else if (!strcmp(id, "panda")) {
    face(x, y, s, 0xf2f2f4);
    gfx_circle(x + s * 0.24f, y + s * 0.24f, s * 0.14f, rgb(0x22242a));
    gfx_circle(x + s * 0.76f, y + s * 0.24f, s * 0.14f, rgb(0x22242a));
    gfx_circle(x + s * 0.36f, y + s * 0.44f, s * 0.12f, rgb(0x22242a));
    gfx_circle(x + s * 0.64f, y + s * 0.44f, s * 0.12f, rgb(0x22242a));
    eyes(x, y, s, 0xf2f2f4);
    gfx_circle(x + s * 0.50f, y + s * 0.64f, s * 0.05f, rgb(0x22242a));
  } else if (!strcmp(id, "frog")) {
    face(x, y, s, 0x3f9a45);
    gfx_circle(x + s * 0.32f, y + s * 0.28f, s * 0.14f, rgb(0xf4f7d8));
    gfx_circle(x + s * 0.68f, y + s * 0.28f, s * 0.14f, rgb(0xf4f7d8));
    gfx_circle(x + s * 0.32f, y + s * 0.28f, s * 0.06f, rgb(0x1a2414));
    gfx_circle(x + s * 0.68f, y + s * 0.28f, s * 0.06f, rgb(0x1a2414));
    gfx_rrect(x + s * 0.32f, y + s * 0.62f, s * 0.36f, s * 0.06f, s * 0.03f, rgb(0x245c28));
  } else if (!strcmp(id, "lion")) {
    gfx_circle(x + s / 2, y + s / 2, s / 2, rgb(0xc9842a));
    gfx_circle(x + s / 2, y + s / 2, s * 0.34f, rgb(0xf0c56a));
    eyes(x, y, s, 0x3a2410);
    gfx_circle(x + s * 0.50f, y + s * 0.60f, s * 0.05f, rgb(0x8a4a18));
  } else if (!strcmp(id, "penguin")) {
    face(x, y, s, 0x243044);
    gfx_circle(x + s * 0.50f, y + s * 0.58f, s * 0.28f, rgb(0xf4f6f8));
    eyes(x, y, s, 0xf4f6f8);
    gfx_circle(x + s * 0.50f, y + s * 0.52f, s * 0.06f, rgb(0xe0a020));
  } else if (!strcmp(id, "rabbit")) {
    gfx_rrect(x + s * 0.28f, y + s * 0.02f, s * 0.14f, s * 0.38f, s * 0.07f, rgb(0xe7d3d8));
    gfx_rrect(x + s * 0.58f, y + s * 0.02f, s * 0.14f, s * 0.38f, s * 0.07f, rgb(0xe7d3d8));
    face(x, y + s * 0.12f, s * 0.88f, 0xf0e4e8);
    eyes(x, y + s * 0.08f, s, 0x3a2a30);
    gfx_circle(x + s * 0.50f, y + s * 0.62f, s * 0.045f, rgb(0xe7a0b0));
  } else if (!strcmp(id, "dog")) {
    face(x, y, s, 0xc4a06a);
    gfx_circle(x + s * 0.18f, y + s * 0.42f, s * 0.14f, rgb(0x8a6840));
    gfx_circle(x + s * 0.82f, y + s * 0.42f, s * 0.14f, rgb(0x8a6840));
    eyes(x, y, s, 0x2a1c10);
    gfx_circle(x + s * 0.50f, y + s * 0.60f, s * 0.06f, rgb(0x3a2a20));
  } else if (!strcmp(id, "bird")) {
    face(x, y, s, 0x3d8ec9);
    gfx_circle(x + s * 0.78f, y + s * 0.50f, s * 0.12f, rgb(0xf0c14a));
    eyes(x, y, s, 0x102030);
    gfx_circle(x + s * 0.28f, y + s * 0.62f, s * 0.10f, rgb(0x2f6f9e));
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
