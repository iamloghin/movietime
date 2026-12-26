/* Cinema / no digital release: theatrical window, CAM-only, WEB/Blu-ray, upcoming. */
#include <stdio.h>
#include <string.h>
#include "core/cinema.h"

static int fails;
static void ok(int cond, const char *msg) { if (!cond) { fprintf(stderr, "FAIL %s\n", msg); fails++; } else printf("ok %s\n", msg); }

int main(void) {
  const int today = 20261226;
  ok(cinema_tag_cam("Movie.2026.HDCAM.x264"), "HDCAM is a cinema rip");
  ok(cinema_tag_cam("Title TELESYNC"), "TELESYNC is a cinema rip");
  ok(cinema_tag_cam("Film.HDTS.mkv") && cinema_tag_cam("Film.WORKPRINT"), "HDTS and WORKPRINT are cinema rips");
  ok(cinema_tag_digital("Movie.2026.1080p.WEB-DL.x264"), "WEB-DL is digital");
  ok(cinema_tag_digital("Movie.BluRay.REMUX") && cinema_tag_digital("Movie.BDRip") && cinema_tag_digital("Movie.WEBRip") && cinema_tag_digital("Movie.HDRip"), "BluRay, BDRip, WEBRip and HDRip are digital");
  ok(!cinema_tag_digital("Movie.HDCAM.x264"), "a CAM is not a digital release");

  ok(cinema_status("movie", "2026-11-20", "", 2026, today, -1) == CINEMA_NOW, "a recent theatrical date with no digital date is in cinemas");
  ok(cinema_status("movie", "2027-03-01", "", 2027, today, -1) == CINEMA_SOON, "a future theatrical date is upcoming");
  ok(cinema_status("movie", "2026-11-20", "2026-12-01", 2026, today, -1) == CINEMA_NONE, "a digital date that has passed clears the warning");
  ok(cinema_status("movie", "2026-11-20", "", 2026, today, 1) == CINEMA_NONE, "a WEB or Blu-ray stream clears the warning");
  ok(cinema_status("movie", "2026-11-20", "", 2026, today, 0) == CINEMA_NOW, "CAM-only streams keep the warning");
  ok(cinema_status("movie", "2024-03-01", "", 2024, today, 0) == CINEMA_NONE, "an old theatrical date is not shown as in cinemas");
  ok(cinema_status("series", "2026-11-20", "", 2026, today, -1) == CINEMA_NONE, "series are not marked");
  ok(cinema_status("movie", "1994-10-14", "2008-08-15", 1994, today, -1) == CINEMA_NONE, "a film with a past DVD date is not in cinemas");

  char b[160];
  cinema_badge(CINEMA_NOW, 0, "", today, b, sizeof b);
  ok(!strcmp(b, "In Cinemas • No Digital Release Yet"), "English in-cinemas badge");
  cinema_badge(CINEMA_SOON, 0, "", today, b, sizeof b);
  ok(!strcmp(b, "Coming to Cinemas • No Digital Release Yet"), "English upcoming badge");
  cinema_badge(CINEMA_NOW, 1, "", today, b, sizeof b);
  ok(!strcmp(b, "În cinematografe • Fără lansare digitală"), "Romanian in-cinemas badge");
  cinema_badge(CINEMA_SOON, 1, "", today, b, sizeof b);
  ok(!strcmp(b, "Urmează în cinema • Fără lansare digitală"), "Romanian upcoming badge");
  cinema_badge(CINEMA_NOW, 0, "2027-02-10T00:00:00.000Z", today, b, sizeof b);
  ok(!strcmp(b, "In Cinemas • No Digital Release Yet • 2027-02-10"), "a known future digital date is appended");
  cinema_badge(CINEMA_NONE, 0, "", today, b, sizeof b);
  ok(b[0] == 0, "no badge once a digital release is confirmed");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all passed\n"); return 0;
}
