#include "core/cinema.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static int fails;
static void ok(int c, const char *m) { if (!c) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); }
const char *T(const char *en) { return en; }
const char *i18n_lang(void) { return "en"; }

static Stream st(const char *name) { Stream s; memset(&s, 0, sizeof s); snprintf(s.name, sizeof s.name, "%s", name); return s; }

int main(void) {
  ok(cinema_is_cam("Movie CAM x264"), "CAM");
  ok(cinema_is_cam("Film HDTS"), "HDTS");
  ok(cinema_is_cam("Title TELESYNC"), "TELESYNC");
  ok(cinema_is_digital("Movie WEB-DL 1080p"), "WEB-DL");
  ok(cinema_is_digital("Movie BluRay REMUX"), "BluRay REMUX");
  ok(!cinema_is_digital("Movie CAM"), "CAM is not digital");

  cJSON *m = cJSON_CreateObject();
  cJSON_AddStringToObject(m, "type", "movie");
  cJSON_AddStringToObject(m, "released", "2026-12-01T00:00:00.000Z");
  long now = (long)timegm(&(struct tm){ .tm_year = 126, .tm_mon = 11, .tm_mday = 26 }); /* 2026-12-26 */

  Stream cam = st("Dune CAM");
  ok(cinema_kind(m, &cam, 1, now) == CINEMA_NOW, "CAM stream: in cinemas");

  Stream web = st("Dune WEB-DL 1080p");
  ok(cinema_kind(m, &web, 1, now) == CINEMA_NONE, "WEB-DL hides badge");

  Stream bluray = st("Dune BluRay");
  ok(cinema_kind(m, &bluray, 1, now) == CINEMA_NONE, "BluRay hides badge");

  cJSON_ReplaceItemInObject(m, "released", cJSON_CreateString("2027-03-01T00:00:00.000Z"));
  ok(cinema_kind(m, NULL, 0, now) == CINEMA_SOON, "upcoming: coming to cinemas");

  cJSON_ReplaceItemInObject(m, "released", cJSON_CreateString("2026-11-15T00:00:00.000Z"));
  ok(cinema_kind(m, NULL, 0, now) == CINEMA_NOW, "recent theatrical, no streams yet");

  ok(strstr(cinema_badge_text(CINEMA_NOW), "In Cinemas") != NULL, "EN now badge");
  ok(strstr(cinema_badge_text(CINEMA_SOON), "Coming to Cinemas") != NULL, "EN soon badge");
  ok(!cinema_badge_text(CINEMA_NONE)[0], "no badge text when hidden");

  cJSON_Delete(m);
  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all cinema tests passed\n");
  return 0;
}
