#include "core/cinesync.h"
#include "core/store.h"
#include <string.h>

int csync_on(void) { return !strcmp(store_get("subsContSync", "false"), "true"); }
void csync_set(int on) { store_set("subsContSync", on ? "true" : "false"); }

int csync_should_run(int enabled, int playing, int paused, int hasSubs, int inFlight,
                     double playAcc, double sinceSeek, double sinceStart, int startedOnce) {
  if (!enabled || !playing || paused || !hasSubs || inFlight) return 0;
  if (!startedOnce && sinceStart >= 2.0) return 1;                 /* playback start, a couple of seconds in */
  if (sinceSeek >= 0 && sinceSeek >= CSYNC_SEEK_WAIT_S && sinceSeek < CSYNC_SEEK_WAIT_S + 8.0) return 1;
  if (startedOnce && playAcc >= CSYNC_PERIOD_S) return 1;
  return 0;
}
