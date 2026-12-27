/* Continuous auto-sync: when the preference is on, a quiet pass is due at the start of playback, again after
   about two and a half minutes of active play, and a few seconds after a seek once playback is steady.
   The player starts the pass; this only says when. Times are seconds. */
#ifndef SB_SUBSYNC_CONT_H
#define SB_SUBSYNC_CONT_H

#define SUBSYNC_CONT_EVERY 150.0
#define SUBSYNC_CONT_RETRY 28.0
#define SUBSYNC_CONT_RETRY2 30.0
#define SUBSYNC_CONT_SEEK_WAIT 3.0
#define SUBSYNC_CONT_SEEK_JUMP 2.5

typedef struct {
  int on;
  int want;          /* a pass is due */
  int haveT;
  double played;     /* active playback since the last finished pass */
  double lastT;
  double seekPlayed; /* active playback since the last seek; < 0 when no seek is waiting */
  double every;      /* 150 once locked; 25-30 after a low-confidence pass, then a bounded backoff */
  int fails;         /* low-confidence passes in a row */
} SubSyncCont;

void subsync_cont_reset(SubSyncCont *c); /* timers cleared; on kept; a pass due again if on */
void subsync_cont_set(SubSyncCont *c, int on);
void subsync_cont_tick(SubSyncCont *c, double dt, double t, int playing, int hasSub, int busy);
int  subsync_cont_take(SubSyncCont *c, int playing, int hasSub, int busy);
void subsync_cont_did_pass(SubSyncCont *c); /* locked: next pass after the steady 150 s */
void subsync_cont_note(SubSyncCont *c, int locked); /* locked 1: 150 s; 0: retry in 25-30 s with backoff */

#endif
