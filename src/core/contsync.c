#include "core/contsync.h"
#include "core/store.h"
#include <string.h>

int contsync_enabled(void) { return !strcmp(store_get("contSync", "false"), "true"); }
void contsync_set(int on) { store_set("contSync", on ? "true" : "false"); }

void contsync_reset(ContSync *s) {
  if (!s) return;
  s->playAcc = 0; s->seekAt = 0; s->started = 0; s->inFlight = 0; s->locked = 0; s->misses = 0; s->waitS = CONTSYNC_WAIT_S;
}
void contsync_note_lock(ContSync *s, int locked) {
  if (!s) return;
  if (locked) { s->locked = 1; s->misses = 0; s->waitS = CONTSYNC_WAIT_S; }
  else { s->locked = 0; s->misses++; if (s->waitS < CONTSYNC_WAIT_S) s->waitS = CONTSYNC_WAIT_S; s->waitS *= 1.25; if (s->waitS > CONTSYNC_WAIT_MAX_S) s->waitS = CONTSYNC_WAIT_MAX_S; }
}

void contsync_note_seek(ContSync *s, double now) { if (s) s->seekAt = now; }

void contsync_mark_ran(ContSync *s) {
  if (!s) return;
  s->playAcc = 0; s->seekAt = 0; s->started = 1; s->inFlight = 1;
}

int contsync_due(ContSync *s) {
  if (!s || !s->on || !s->playing || !s->subsOn || s->inFlight) return 0;
  if (!s->started) return 1; /* playback start */
  if (s->seekAt > 0 && s->now - s->seekAt >= CONTSYNC_SEEK_DELAY_S) return 1;
  if (!s->locked && s->playAcc >= (s->waitS > 0 ? s->waitS : CONTSYNC_WAIT_S)) return 1;
  if (s->playAcc >= CONTSYNC_PERIOD_S) return 1;
  return 0;
}
