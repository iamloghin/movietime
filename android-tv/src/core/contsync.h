/* Continuous auto-sync scheduler: when to quietly re-run Auto-sync. */
#ifndef SB_CONTSYNC_H
#define SB_CONTSYNC_H

#define CONTSYNC_PERIOD_S 150.0
#define CONTSYNC_SEEK_DELAY_S 3.0
#define CONTSYNC_WAIT_S 28.0
#define CONTSYNC_WAIT_MAX_S 84.0

typedef struct {
  int on;            /* toggle */
  int playing;       /* actively playing */
  int subsOn;        /* a subtitle is active */
  int inFlight;      /* a sync job is running */
  double playAcc;    /* seconds of active playback since last run */
  double seekAt;     /* monotonic time of last seek, 0 none */
  double now;
  int started;       /* playback start already synced */
  int locked;        /* last pass found a lock: 150 s period */
  int misses;        /* consecutive passes with no dialogue */
  double waitS;      /* current no-dialogue retry, 25-30 s with bounded backoff */
} ContSync;
void contsync_note_lock(ContSync *s, int locked);

int  contsync_enabled(void);
void contsync_set(int on);
/* 1 when a quiet re-run should start now */
int  contsync_due(ContSync *s);
void contsync_mark_ran(ContSync *s);
void contsync_note_seek(ContSync *s, double now);
void contsync_reset(ContSync *s);
#endif
