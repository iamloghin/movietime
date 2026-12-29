/* Auto-Sync pass: harvest / audio / match timeouts, and the statuses that leave "Syncing". */
#ifndef SB_SYNCPASS_H
#define SB_SYNCPASS_H

#define SYNCPASS_HARVEST_S 7.0   /* embedded reference lines: 6-8 s */
#define SYNCPASS_AUDIO_S   11.0  /* audio window decode: 10-12 s */
#define SYNCPASS_OVERALL_S 15.0  /* whole pass, including a hung job */

enum { SYNCPASS_IDLE = 0, SYNCPASS_HARVEST = 1, SYNCPASS_MATCH = 2, SYNCPASS_AUDIO = 3 };

typedef struct {
  int phase;
  int quiet;
  double t0, audioAt;
  char st[160];
} SyncPass;

void syncpass_start(SyncPass *p, double now, int quiet);
int  syncpass_busy(const SyncPass *p);
int  syncpass_syncing(const SyncPass *p);          /* UI still shows a wait string */
int  syncpass_harvest_due(const SyncPass *p, double now);
int  syncpass_audio_due(const SyncPass *p, double now);
int  syncpass_overall_due(const SyncPass *p, double now);
void syncpass_begin_audio(SyncPass *p, double now);
void syncpass_begin_match(SyncPass *p);
void syncpass_end(SyncPass *p, const char *why);
int  syncpass_watchdog(SyncPass *p, double now);   /* 1 when the 15 s overall limit ended the pass */
const char *syncpass_unavailable(void);
const char *syncpass_waiting(void);
int  syncpass_is_wait_text(const char *st);

#endif
