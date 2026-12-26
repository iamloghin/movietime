#include "core/subsync_cont.h"
#include <math.h>
#include <string.h>

void subsync_cont_reset(SubSyncCont *c) {
  int on = c->on;
  memset(c, 0, sizeof *c);
  c->on = on;
  c->seekPlayed = -1;
  c->want = on;
}
void subsync_cont_set(SubSyncCont *c, int on) {
  on = on ? 1 : 0;
  memset(c, 0, sizeof *c);
  c->on = on;
  c->seekPlayed = -1;
  c->want = on;
}
void subsync_cont_tick(SubSyncCont *c, double dt, double t, int playing, int hasSub, int busy) {
  (void)busy;
  if (!c->on) return;
  if (!hasSub) { c->haveT = 0; c->seekPlayed = -1; return; }
  if (!playing) { c->haveT = 0; return; } /* paused or buffering: the clock does not run, and a resume is not a seek */
  if (dt < 0) dt = 0;
  if (dt > 1) dt = 1; /* a hitch is not two minutes of playback */
  if (c->haveT && fabs(t - c->lastT) > SUBSYNC_CONT_SEEK_JUMP) c->seekPlayed = 0;
  c->lastT = t;
  c->haveT = 1;
  c->played += dt;
  if (c->seekPlayed >= 0) {
    c->seekPlayed += dt;
    if (c->seekPlayed >= SUBSYNC_CONT_SEEK_WAIT) { c->want = 1; c->seekPlayed = -1; }
  }
  if (c->played >= SUBSYNC_CONT_EVERY) c->want = 1;
}
int subsync_cont_take(SubSyncCont *c, int playing, int hasSub, int busy) {
  if (!c->on || !c->want || !playing || !hasSub || busy) return 0;
  c->want = 0;
  return 1;
}
void subsync_cont_did_pass(SubSyncCont *c) { c->played = 0; c->want = 0; }
