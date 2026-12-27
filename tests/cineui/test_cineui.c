#include "screens/cineui_state.h"
#include <stdio.h>

static int fails;
static void ok(int c, const char *m) { if (!c) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); }

int main(void) {
  CineUiSt s; cineui_st_reset(&s);
  ok(!cineui_st_visible(&s, 1, 0), "closed popup is not visible");

  cineui_st_open(&s);
  ok(s.open && s.mode == 0, "chooser opens on the detail screen");
  ok(cineui_st_visible(&s, 1, 0), "popup renders only while open on detail");
  ok(!cineui_st_visible(&s, 0, 0), "popup never renders off the detail screen");
  ok(!cineui_st_visible(&s, 1, 1), "popup never renders over the player");

  /* duration list, then Back steps to the chooser, Back again closes */
  s.mode = 1; s.idx = 2;
  cineui_st_back(&s);
  ok(s.open && s.mode == 0, "Back from the duration list returns to Cinemagia / Original");
  cineui_st_back(&s);
  ok(!s.open, "Back on the chooser closes the popup");
  ok(!cineui_st_visible(&s, 1, 0), "closed-by-Back popup is not drawn");

  cineui_st_open(&s);
  s.mode = 1;
  cineui_st_select(&s);
  ok(!s.open, "selecting a trailer closes the popup before playback");
  ok(!cineui_st_visible(&s, 1, 0), "selected trailer popup is gone on detail");
  ok(!cineui_st_visible(&s, 1, 1), "selected trailer popup is gone once the player is up");

  cineui_st_open(&s);
  cineui_st_leave(&s);
  ok(!s.open, "leaving the detail screen closes the popup");
  ok(!cineui_st_visible(&s, 0, 0), "popup cannot stay stuck on Home / Board");

  cineui_st_open(&s);
  cineui_st_select(&s);          /* play */
  cineui_st_leave(&s);           /* return from trailer playback */
  ok(!s.open, "returning from trailer playback leaves the popup closed");
  ok(!cineui_st_visible(&s, 1, 0), "detail after playback does not revive the popup");
  ok(!cineui_st_visible(&s, 0, 0), "main menu after playback has no trailer popup");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all cineui state tests passed\n");
  return 0;
}
