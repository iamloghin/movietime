/* Continuous auto-sync schedule: due at the start, after active playback, and after a seek; never while off,
   paused, without a subtitle, or while a pass is already running. */
#include "core/subsync_cont.h"
#include <stdio.h>

static int fails, checks;
#define CHECK(c, what) do { checks++; if (!(c)) { fails++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

static void play(SubSyncCont *c, double seconds, double *t) {
  for (double left = seconds; left > 0; ) {
    double dt = left > 0.5 ? 0.5 : left;
    *t += dt;
    subsync_cont_tick(c, dt, *t, 1, 1, 0);
    left -= dt;
  }
}

int main(void) {
  SubSyncCont c; double t = 10;
  subsync_cont_set(&c, 0);
  subsync_cont_tick(&c, 0.5, t, 1, 1, 0);
  CHECK(!subsync_cont_take(&c, 1, 1, 0), "off: no pass");

  subsync_cont_set(&c, 1);
  CHECK(subsync_cont_take(&c, 1, 1, 0), "on: the first pass is due at once");
  subsync_cont_did_pass(&c);
  CHECK(!subsync_cont_take(&c, 1, 1, 0), "just finished: not due again");

  play(&c, 149, &t);
  CHECK(!subsync_cont_take(&c, 1, 1, 0), "under the interval: still waiting");
  play(&c, 2, &t);
  CHECK(c.want, "about two and a half minutes of play: due");
  CHECK(!subsync_cont_take(&c, 1, 1, 1), "a pass already running: held");
  CHECK(subsync_cont_take(&c, 1, 1, 0), "free again: the held pass starts");
  subsync_cont_did_pass(&c);

  /* pause does not count, and coming back is not treated as a seek */
  double pausedAt = t;
  subsync_cont_tick(&c, 0.5, pausedAt, 0, 1, 0);
  play(&c, 20, &t);
  CHECK(!c.want, "twenty seconds after a pause: not yet due");

  /* a seek, then a few seconds of steady play */
  t += 40;
  subsync_cont_tick(&c, 0.2, t, 1, 1, 0);
  CHECK(!subsync_cont_take(&c, 1, 1, 0), "right after the seek: waiting for playback to settle");
  play(&c, 2.0, &t);
  CHECK(!subsync_cont_take(&c, 1, 1, 0), "two seconds after the seek: still settling");
  play(&c, 1.2, &t);
  CHECK(subsync_cont_take(&c, 1, 1, 0), "a few seconds after the seek: due");
  subsync_cont_did_pass(&c);

  subsync_cont_tick(&c, 0.5, t, 1, 0, 0);
  CHECK(!subsync_cont_take(&c, 1, 0, 0), "no subtitle: no pass");

  subsync_cont_set(&c, 0);
  CHECK(!c.want && !c.on, "turned off: timers cleared");

  printf(fails ? "%d of %d checks FAILED\n" : "all ok (%d checks)\n", fails ? fails : checks, checks);
  return fails ? 1 : 0;
}
