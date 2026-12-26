/* Continuous subtitle auto-sync: when the persisted toggle is on, re-run auto-sync at playback
   start, about every 150 s of active playback, and a few seconds after a seek. Quiet, no popups. */
#ifndef SB_CINESYNC_H
#define SB_CINESYNC_H

#define CSYNC_PERIOD_S 150.0
#define CSYNC_SEEK_WAIT_S 3.0

int  csync_on(void);
void csync_set(int on);

/* Pure scheduler used by the player and the tests.
   playing: actively playing; paused: paused; hasSubs: a downloaded subtitle is on;
   inFlight: a sync job is running; playAcc: seconds of active playback since last sync;
   sinceSeek: seconds since the last seek (-1 if none); sinceStart: seconds since playback start. */
int csync_should_run(int enabled, int playing, int paused, int hasSubs, int inFlight,
                     double playAcc, double sinceSeek, double sinceStart, int startedOnce);
#endif
