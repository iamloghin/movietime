#include "core/movietime_avatar.h"
#include "core/movietime_json.h"
#include "stb_image.h"
#include "stb_image_write.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void jpg_put(void *ctx, void *data, int n) {
  struct { unsigned char *p; int len, cap; } *b = ctx;
  if (n <= 0) return;
  if (b->len + n > b->cap) {
    int cap = b->cap ? b->cap * 2 : 4096;
    while (cap < b->len + n) cap *= 2;
    unsigned char *p = realloc(b->p, (size_t)cap);
    if (!p) return;
    b->p = p; b->cap = cap;
  }
  memcpy(b->p + b->len, data, (size_t)n);
  b->len += n;
}

static unsigned char *encode_jpeg(const unsigned char *rgb, size_t *len) {
  for (int q = 80; q >= 40; q -= 10) {
    struct { unsigned char *p; int len, cap; } b = { NULL, 0, 0 };
    if (!stbi_write_jpg_to_func(jpg_put, &b, 256, 256, 3, rgb, q) || !b.p) { free(b.p); return NULL; }
    if ((size_t)b.len <= MT_AVATAR_MAX) { *len = (size_t)b.len; return b.p; }
    free(b.p);
  }
  return NULL;
}

unsigned char *mt_avatar_jpeg_rgb(const unsigned char *rgb, int w, int h, size_t *len) {
  if (len) *len = 0;
  if (!rgb || w < 1 || h < 1 || !len) return NULL;
  int side = w < h ? w : h;
  int x0 = (w - side) / 2, y0 = (h - side) / 2;
  unsigned char *out = malloc(256 * 256 * 3);
  if (!out) return NULL;
  for (int y = 0; y < 256; y++) {
    int sy = y0 + y * side / 256;
    for (int x = 0; x < 256; x++) {
      int sx = x0 + x * side / 256;
      memcpy(out + ((size_t)y * 256 + x) * 3, rgb + ((size_t)sy * w + sx) * 3, 3);
    }
  }
  unsigned char *jpg = encode_jpeg(out, len);
  free(out);
  return jpg;
}

unsigned char *mt_avatar_jpeg_file(const unsigned char *data, size_t n, size_t *len) {
  if (len) *len = 0;
  if (!data || n < 8 || n > 12 * 1024 * 1024 || !len) return NULL;
  int w = 0, h = 0, ch = 0;
  unsigned char *px = stbi_load_from_memory(data, (int)n, &w, &h, &ch, 3);
  if (!px) return NULL;
  unsigned char *jpg = mt_avatar_jpeg_rgb(px, w, h, len);
  stbi_image_free(px);
  return jpg;
}
