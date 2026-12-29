/* Profile name rules, avatar encoding, and mocked bootstrap / PATCH replies. No network. */
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image.h"
#include "stb_image_write.h"
#include "core/movietime_json.h"
#include "core/movietime_avatar.h"
#include "core/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
static void ok(int cond, const char *msg) { if (!cond) { fprintf(stderr, "FAIL %s\n", msg); fails++; } else printf("ok %s\n", msg); }

int main(void) {
  char name[80];
  ok(mt_display_name_ok("  Alex  ", name, sizeof name) && !strcmp(name, "Alex"), "display name is trimmed");
  ok(!mt_display_name_ok("   ", name, sizeof name), "blank display name rejected");
  ok(!mt_display_name_ok("", name, sizeof name), "empty display name rejected");
  ok(mt_display_name_ok("A", name, sizeof name), "one character name accepted");
  ok(mt_display_name_ok("12345678901234567890123456789012", name, sizeof name), "32 character name accepted");
  ok(!mt_display_name_ok("123456789012345678901234567890123", name, sizeof name), "33 character name rejected");
  ok(mt_display_name_ok("Ștefan", name, sizeof name) && !strcmp(name, "Ștefan"), "accented name kept");
  ok(!mt_display_name_ok("bad\nname", name, sizeof name), "control character rejected");
  ok(mt_avatar_preset_count() == 16 && mt_avatar_preset_ok("fox") && mt_avatar_preset_ok("robot") && mt_avatar_preset_ok("bunny") && mt_avatar_preset_ok("lion") && !mt_avatar_preset_ok("dragon"), "sixteen Origin face presets");

  unsigned char *rgb = malloc(400 * 300 * 3);
  for (int y = 0; y < 300; y++) for (int x = 0; x < 400; x++) {
    unsigned char *p = rgb + ((size_t)y * 400 + x) * 3;
    p[0] = (unsigned char)(x * 3); p[1] = (unsigned char)(y * 5); p[2] = (unsigned char)(x ^ y);
  }
  size_t jn = 0;
  unsigned char *jpg = mt_avatar_jpeg_rgb(rgb, 400, 300, &jn);
  free(rgb);
  ok(jpg && jn > 100 && jn <= MT_AVATAR_MAX, "avatar jpeg stays under 150 KB");
  ok(jpg && jpg[0] == 0xff && jpg[1] == 0xd8, "avatar bytes are a jpeg");
  int w = 0, h = 0, ch = 0;
  unsigned char *px = jpg ? stbi_load_from_memory(jpg, (int)jn, &w, &h, &ch, 3) : NULL;
  ok(px && w == 256 && h == 256, "avatar jpeg is 256 by 256");
  stbi_image_free(px);
  char *data = malloc(32 + ((jn + 2) / 3) * 4 + 8);
  ok(jpg && data && mt_avatar_data_url(jpg, jn, data, 32 + ((jn + 2) / 3) * 4 + 8), "avatar data url built");
  ok(data && !strncmp(data, "data:image/jpeg;base64,", 23), "avatar data url is jpeg base64");
  unsigned char tooBig[MT_AVATAR_MAX + 8];
  memset(tooBig, 0, sizeof tooBig); tooBig[0] = 0xff; tooBig[1] = 0xd8;
  ok(!mt_avatar_data_url(tooBig, sizeof tooBig, data, 32 + ((jn + 2) / 3) * 4 + 8), "avatar over 150 KB is refused");

  cJSON *nameBody = mt_patch_name_body("Alex");
  cJSON *presetBody = mt_patch_avatar_preset_body("fox");
  cJSON *imageBody = mt_patch_avatar_image_body(data);
  cJSON *clearBody = mt_patch_avatar_clear_body();
  ok(nameBody && !strcmp(js_str(nameBody, "display_name", ""), "Alex"), "patch name body");
  ok(presetBody && !strcmp(js_str(js_obj(presetBody, "avatar"), "kind", ""), "preset") && !strcmp(js_str(js_obj(presetBody, "avatar"), "id", ""), "fox"), "patch preset body");
  ok(imageBody && !strcmp(js_str(js_obj(imageBody, "avatar"), "kind", ""), "image") && !strncmp(js_str(js_obj(imageBody, "avatar"), "data_url", ""), "data:image/jpeg;base64,", 23), "patch image body");
  ok(clearBody && cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(clearBody, "avatar")), "patch clear body");

  const char *boot =
    "{\"profile\":{\"user_profile_id\":\"Demo1\",\"displayName\":\"Alex\",\"avatar\":{\"kind\":\"preset\",\"id\":\"owl\"}}}";
  cJSON *bj = cJSON_Parse(boot);
  MtProfile p;
  ok(mt_parse_bootstrap(bj, &p, NULL, NULL, NULL) && !strcmp(p.name, "Alex") && p.avatar_present && !strcmp(p.avatar_kind, "preset") && !strcmp(p.avatar_id, "owl"), "bootstrap reads camelCase name and preset avatar");
  const char *bootNull = "{\"profile\":{\"userProfileId\":\"Demo1\",\"display_name\":\"Alex\",\"avatar\":null}}";
  cJSON *nj = cJSON_Parse(bootNull);
  ok(mt_parse_bootstrap(nj, &p, NULL, NULL, NULL) && p.avatar_present && !p.avatar_kind[0], "bootstrap avatar null is unset");
  const char *reply =
    "{\"user_profile_id\":\"Demo1\",\"display_name\":\"Alex\",\"displayName\":\"Alex\","
    "\"avatar\":{\"kind\":\"image\",\"dataUrl\":\"data:image/jpeg;base64,abcd\"},\"updated_at\":\"2026-12-29T00:00:00Z\"}";
  cJSON *rj = cJSON_Parse(reply);
  ok(mt_parse_bootstrap(rj, &p, NULL, NULL, NULL) && !strcmp(p.name, "Alex") && !strcmp(p.avatar_kind, "image"), "patch reply is the public profile at the top level");
  ok(!strcmp(mt_avatar_data_url_of(rj), "data:image/jpeg;base64,abcd"), "patch reply reads camelCase dataUrl");

  char msg[160];
  { const char *e = "{\"error\":\"Name must be 1 to 32 characters\"}"; mt_patch_message(400, (const unsigned char *)e, strlen(e), msg, sizeof msg); }
  ok(!strcmp(msg, "Name must be 1 to 32 characters"), "patch 400 shows the server message");
  { const char *e = "{\"error\":\"Profile not found\"}"; mt_patch_message(404, (const unsigned char *)e, strlen(e), msg, sizeof msg); }
  ok(!strcmp(msg, "Profile not found"), "patch 404 shows the server message");
  { const char *e = "{\"error\":\"Image is larger than 150 KB\"}"; mt_patch_message(413, (const unsigned char *)e, strlen(e), msg, sizeof msg); }
  ok(!strcmp(msg, "Image is larger than 150 KB"), "patch 413 shows the server message");
  mt_patch_message(405, (const unsigned char *)"<html>", 6, msg, sizeof msg);
  ok(!strcmp(msg, "Profile update is not available yet"), "patch 405 without json stays graceful");
  { const char *e = "{\"error\":\"This profile is disabled\"}"; mt_patch_message(403, (const unsigned char *)e, strlen(e), msg, sizeof msg); }
  ok(!strcmp(msg, "This profile is disabled"), "patch 403 shows the server message");

  free(jpg); free(data);
  cJSON_Delete(nameBody); cJSON_Delete(presetBody); cJSON_Delete(imageBody); cJSON_Delete(clearBody);
  cJSON_Delete(bj); cJSON_Delete(nj); cJSON_Delete(rj);
  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("profile tests passed\n");
  return 0;
}
