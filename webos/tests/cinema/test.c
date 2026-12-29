#include "core/cinemabadge.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
static int fails;
#define CHECK(c, m) do { if (!(c)) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); } while (0);
int main(void) {
  char t[80];
  CHECK(cinema_kind_of_text("Movie.2026.HDCAM.x264") == 1, "HDCAM is cam");
  CHECK(cinema_kind_of_text("Movie.2026.HDTS") == 1, "HDTS is cam");
  CHECK(cinema_kind_of_text("TELESYNC") == 1, "TELESYNC");
  CHECK(cinema_kind_of_text("WEB-DL 1080p") == 2, "WEB-DL digital");
  CHECK(cinema_kind_of_text("BluRay REMUX") == 2, "BluRay digital");
  CHECK(cinema_badge_kind("2026-12-01", "CAM HDTS", 3, 1) == CINEMA_NOW, "in cinemas from CAM streams");
  CHECK(cinema_badge_kind("2026-12-01", "WEB-DL 1080p BluRay", 4, 1) == CINEMA_NONE, "hide once digital");
  CHECK(cinema_badge_kind("2099-01-01", "", 0, 1) == CINEMA_SOON, "upcoming");
  CHECK(cinema_badge_kind("2026-12-01", "CAM", 2, 0) == CINEMA_NONE, "movies only");
  cinema_badge_text(CINEMA_NOW, 0, t, sizeof t); CHECK(!strcmp(t, "In Cinemas"), "EN now");
  cinema_badge_text(CINEMA_SOON, 0, t, sizeof t); CHECK(!strcmp(t, "Coming to Cinemas"), "EN soon");
  cinema_badge_text(CINEMA_NOW, 1, t, sizeof t); CHECK(!strcmp(t, "În cinematografe"), "RO now");
  cinema_badge_text(CINEMA_SOON, 1, t, sizeof t); CHECK(!strcmp(t, "Urmează în cinema"), "RO soon");
  CHECK(!strstr(t, "lansare digital") && !strstr(t, "Digital Release"), "never the old digital-release phrase");
  if (fails) return 1;
  printf("all cinema badge tests passed\n");
  return 0;
}
