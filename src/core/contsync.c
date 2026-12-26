#include "core/contsync.h"
#include "core/store.h"
#include <string.h>

void contsync_reset(ContSync *c) {
  memset(c, 0, sizeof *c); c->seekWait = -1;
}
void contsync_set(ContSync *c, int on) {
  c->on = on ? 1 : 0;
  if (!c->on) { c->startPend = 0; c->seekWait = -1; c->playAcc = 0; }
  else { c->startPend = 1; c->startWait = CONTSYNC_AFTER_START; }
}
void contsync_seek(ContSync *c) { if (c->on) c->seekWait = CONTSYNC_AFTER_SEEK; }
void contsync_stop(ContSync *c) { c->playing = 0; c->startPend = 0; c->seekWait = -1; c->playAcc = 0; }

int contsync_tick(ContSync *c, double dt, int playing, int subs, int busy) {
  c->playing = playing; c->subs = subs; c->busy = busy;
  if (!c->on) return 0;
  if (!playing || !subs) return 0;
  if (busy) return 0;
  if (dt < 0) dt = 0; if (dt > 1) dt = 1;
  if (c->startPend) {
    c->startWait -= dt;
    if (c->startWait <= 0) { c->startPend = 0; c->playAcc = 0; return 1; }
    return 0;
  }
  if (c->seekWait >= 0) {
    c->seekWait -= dt;
    if (c->seekWait <= 0) { c->seekWait = -1; c->playAcc = 0; return 1; }
    return 0;
  }
  c->playAcc += dt;
  if (c->playAcc >= CONTSYNC_PERIOD) { c->playAcc = 0; return 1; }
  return 0;
}

int contsync_on(void) { return !strcmp(store_get("subsContSync", "false"), "true"); }
void contsync_store(int on) { store_set("subsContSync", on ? "true" : "false"); }
