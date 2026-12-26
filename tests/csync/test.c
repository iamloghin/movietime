#include "core/cinesync.h"
#include <stdio.h>
static int fails;
#define CHECK(c, m) do { if (!(c)) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); } while (0)
int main(void) {
  CHECK(!csync_should_run(0, 1, 0, 1, 0, 0, -1, 5, 0), "off: never");
  CHECK(!csync_should_run(1, 1, 1, 1, 0, 0, -1, 5, 0), "paused: never");
  CHECK(!csync_should_run(1, 1, 0, 0, 0, 0, -1, 5, 0), "no subs: never");
  CHECK(!csync_should_run(1, 1, 0, 1, 1, 0, -1, 5, 0), "in flight: never");
  CHECK(!csync_should_run(1, 0, 0, 1, 0, 0, -1, 5, 0), "not playing: never");
  CHECK(csync_should_run(1, 1, 0, 1, 0, 0, -1, 2.5, 0), "start after a couple of seconds");
  CHECK(!csync_should_run(1, 1, 0, 1, 0, 0, -1, 0.5, 0), "too soon after start");
  CHECK(csync_should_run(1, 1, 0, 1, 0, 10, 3.2, 20, 1), "a few seconds after a seek");
  CHECK(!csync_should_run(1, 1, 0, 1, 0, 10, 1.0, 20, 1), "too soon after a seek");
  CHECK(csync_should_run(1, 1, 0, 1, 0, 150, -1, 200, 1), "every 150s of playback");
  CHECK(!csync_should_run(1, 1, 0, 1, 0, 40, -1, 200, 1), "not yet 150s");
  if (fails) return 1;
  printf("all continuous auto-sync tests passed\n");
  return 0;
}
