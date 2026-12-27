#include "core/contsync.h"
#include <stdio.h>
#include <string.h>

static int fails;
static void ok(int c, const char *m) { if (!c) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); }

/* store stubs */
static char cont[8] = "false";
const char *store_get(const char *k, const char *d) { (void)d; return !strcmp(k, "contSync") ? cont : d; }
void store_set(const char *k, const char *v) { if (!strcmp(k, "contSync")) snprintf(cont, sizeof cont, "%s", v); }

int main(void) {
  ContSync s; memset(&s, 0, sizeof s);
  ok(!contsync_enabled(), "off by default");
  contsync_set(1); ok(contsync_enabled(), "toggle on");

  s.on = 1; s.playing = 1; s.subsOn = 1; s.now = 10;
  ok(contsync_due(&s), "due at playback start");
  contsync_mark_ran(&s); s.inFlight = 0;
  ok(!contsync_due(&s), "not due right after a run");

  s.locked = 1; s.playAcc = 149; ok(!contsync_due(&s), "not yet 150s");
  s.playAcc = 150; ok(contsync_due(&s), "due every 150s of playback");
  contsync_mark_ran(&s); s.inFlight = 0; s.locked = 0; s.waitS = 28;
  s.playAcc = 27; ok(!contsync_due(&s), "no-dialogue retry waits ~28s");
  s.playAcc = 28; ok(contsync_due(&s), "fast retry when unlocked");
  contsync_mark_ran(&s); s.inFlight = 0;

  s.now = 20; contsync_note_seek(&s, 20);
  s.now = 22; ok(!contsync_due(&s), "seek waits a few seconds");
  s.now = 23.1; ok(contsync_due(&s), "due a few seconds after seek");
  contsync_mark_ran(&s); s.inFlight = 0;

  s.inFlight = 1; s.playAcc = 200; ok(!contsync_due(&s), "no second sync in flight");
  s.inFlight = 0; s.playing = 0; ok(!contsync_due(&s), "paused: not due");
  s.playing = 1; s.subsOn = 0; ok(!contsync_due(&s), "subtitles off: not due");
  s.subsOn = 1; s.on = 0; ok(!contsync_due(&s), "toggle off: not due");

  contsync_set(0); ok(!contsync_enabled(), "toggle off persisted");
  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all contsync tests passed\n");
  return 0;
}
