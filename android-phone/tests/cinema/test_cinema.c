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
  cinema_badge(CINEMA_NOW, 1, "", today, b, sizeof b);
  ok(!strcmp(b, "În cinematografe · lansare digitală neanunțată"), "the old badge no longer says there is no digital release");
  ok(!strstr(b, "Fără lansare") && !strstr(b, "fără lansare"), "never says fara lansare digitala");

  cinema_catalog_begin();
  cinema_note_meta("tt45368240", "released", "2026-11-12", 1);
  cinema_release_label("tt45368240", 1, b, sizeof b);
  ok(!strcmp(b, "În cinematografe · disponibil digital din 12 nov. 2026"), "released digital date uses the Romanian day");
  cinema_note_meta("tt1", "announced", "2027-01-15", 1);
  cinema_release_label("tt1", 1, b, sizeof b);
  ok(!strcmp(b, "În cinematografe · lansare digitală pe 15 ian. 2027"), "announced digital date uses the Romanian day");
  cinema_note_meta("tt2", "", "", 1);
  cinema_release_label("tt2", 1, b, sizeof b);
  ok(!strcmp(b, "În cinematografe · lansare digitală neanunțată"), "missing digital fields stay unannounced");
  ok(cinema_in_cinemas("tt2"), "a catalog title keeps its label");
  cinema_note_meta("tt2", "released", "2026-11-12", 0);
  ok(cinema_in_cinemas("tt2"), "a later meta refresh does not clear the label");
  cinema_release_label("tt2", 1, b, sizeof b);
  ok(!strcmp(b, "În cinematografe · disponibil digital din 12 nov. 2026"), "detail fields update the wording without hiding the label");
  cinema_note_missing("tt2", 1);
  ok(cinema_in_cinemas("tt2"), "an undeployed detail route does not hide a catalog title");
  cinema_note_missing("tt9", 0);
  cinema_release_label("tt9", 1, b, sizeof b);
  ok(!cinema_in_cinemas("tt9") && b[0] == 0, "a live 404 hides the label");
  char st[16], dt[24];
  cinema_fields_of("", "released", "", "2026-11-12", st, sizeof st, dt, sizeof dt);
  ok(!strcmp(st, "released") && !strcmp(dt, "2026-11-12"), "camelCase digital fields are read");
  cinema_badge(CINEMA_NONE, 0, "", today, b, sizeof b);
  ok(b[0] == 0, "no badge once a digital release is confirmed");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all passed\n"); return 0;
}
