#include "core/contsync.h"
#include <stdio.h>
#include <string.h>
static int fails;
#define CHECK(c, m) do { if (!(c)) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); } while (0)
int main(void) {
  ContSync c; contsync_reset(&c);
  CHECK(!contsync_tick(&c, 1, 1, 1, 0), "off: never fires");
  contsync_set(&c, 1);
  CHECK(!contsync_tick(&c, 0.5, 1, 1, 0), "start waits");
  CHECK(!contsync_tick(&c, 0.5, 1, 1, 0), "start still waiting");
  CHECK(contsync_tick(&c, 1.0, 1, 1, 0), "fires at playback start");
  CHECK(!contsync_tick(&c, 1.0, 1, 1, 0), "not again immediately");
  CHECK(!contsync_tick(&c, 1, 0, 1, 0), "paused: no fire");
  CHECK(!contsync_tick(&c, 1, 1, 0, 0), "subs off: no fire");
  CHECK(!contsync_tick(&c, 1, 1, 1, 1), "busy: no fire");
  /* accumulate 150s of active playback */
  int fired = 0; for (int i = 0; i < 160; i++) if (contsync_tick(&c, 1.0, 1, 1, 0)) fired++;
  CHECK(fired == 1, "periodic ~150s");
  contsync_seek(&c);
  CHECK(!contsync_tick(&c, 1.0, 1, 1, 0), "seek waits a few seconds");
  CHECK(!contsync_tick(&c, 1.0, 1, 1, 0), "seek still waiting");
  CHECK(contsync_tick(&c, 1.0, 1, 1, 0), "fires after seek");
  contsync_set(&c, 0);
  CHECK(!contsync_tick(&c, 200, 1, 1, 0), "toggle off cancels");
  contsync_set(&c, 1); contsync_stop(&c);
  CHECK(!contsync_tick(&c, 10, 0, 1, 0), "playback end cancels");
  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all contsync tests passed\n"); return 0;
}
