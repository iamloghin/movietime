#include "core/cinema.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>
static int fails;
#define CHECK(c, m) do { if (!(c)) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); } while (0)
const char *i18n_lang(void) { return "en"; }
int main(void) {
  CHECK(cinema_kind_of_text("Movie.2026.HDCAM.x264") == 1, "HDCAM");
  CHECK(cinema_kind_of_text("Film.HDTS.1080p") == 1, "HDTS");
  CHECK(cinema_kind_of_text("Title TELESYNC") == 1, "TELESYNC");
  CHECK(cinema_kind_of_text("Title.WEB-DL.1080p") == 2, "WEB-DL");
  CHECK(cinema_kind_of_text("Title.BluRay.REMUX") == 2, "BluRay");
  CHECK(cinema_kind_of_text("Title.WEBRip") == 2, "WEBRip");
  cJSON *m = cJSON_CreateObject(); cJSON_AddStringToObject(m, "released", "2026-12-01");
  Stream cam; memset(&cam, 0, sizeof cam); snprintf(cam.name, sizeof cam.name, "HDCAM");
  Stream web; memset(&web, 0, sizeof web); snprintf(web.name, sizeof web.name, "WEB-DL 1080p");
  CHECK(cinema_from_meta_streams(m, &cam, 1, 20261220) == CINEMA_NOW, "in cinemas with CAM");
  CHECK(cinema_from_meta_streams(m, &web, 1, 20261220) == CINEMA_NONE, "hidden after digital");
  cJSON_ReplaceItemInObject(m, "released", cJSON_CreateString("2027-03-01"));
  CHECK(cinema_from_meta_streams(m, NULL, 0, 20261220) == CINEMA_SOON, "upcoming");
  char b[80]; cinema_badge_text(CINEMA_NOW, b, sizeof b);
  CHECK(!strcmp(b, "In Cinemas"), "EN now badge");
  CHECK(!strstr(b, "Digital Release") && !strstr(b, "lansare"), "badge does not claim a digital release");
  cinema_badge_text(CINEMA_SOON, b, sizeof b);
  CHECK(!strcmp(b, "Coming to Cinemas"), "EN soon badge");
  cJSON_Delete(m);
  Stream mix[2] = { cam, web };
  cJSON *m2 = cJSON_CreateObject(); cJSON_AddStringToObject(m2, "released", "2026-11-01");
  CHECK(cinema_from_meta_streams(m2, mix, 2, 20261220) == CINEMA_NONE, "digital wins over CAM");
  cJSON_Delete(m2);
  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all cinema tests passed\n"); return 0;
}
