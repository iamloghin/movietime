/* Continuous subtitle auto-sync: when the persisted toggle is on, quietly re-run
   auto-sync at playback start, every ~150 s of active playback, and a few seconds
   after a seek. Only while playing with subtitles on and no sync in flight. */
#ifndef SB_CONTSYNC_H
#define SB_CONTSYNC_H

#define CONTSYNC_PERIOD 150.0
#define CONTSYNC_AFTER_SEEK 3.0
#define CONTSYNC_AFTER_START 2.0

typedef struct {
  int on;            /* toggle */
  int playing;       /* actively playing */
  int subs;          /* subtitles active */
  int busy;          /* a sync is in flight */
  double playAcc;    /* seconds of active playback since last run */
  double seekWait;   /* seconds left after a seek; <0 none */
  int startPend;     /* waiting to fire the start run */
  double startWait;
} ContSync;

void contsync_reset(ContSync *c);
void contsync_set(ContSync *c, int on);
void contsync_seek(ContSync *c);
void contsync_stop(ContSync *c);
/* returns 1 when a quiet auto-sync should start now */
int  contsync_tick(ContSync *c, double dt, int playing, int subs, int busy);
int  contsync_on(void);                 /* persisted toggle */
void contsync_store(int on);
#endif
