#include "core/syncpass.h"
#include <stdio.h>
#include <string.h>

static int fails;
static void ok(int c, const char *m) { if (!c) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); }

/* A stalled harvest and a 0-sample / failing audio fallback must both leave Syncing. */
static void simulate_stall_then_audio_fail(void) {
  SyncPass p;
  syncpass_start(&p, 100.0, 0);
  ok(syncpass_busy(&p), "manual pass starts busy");
  ok(syncpass_syncing(&p), "manual pass starts on Syncing");
  ok(!syncpass_harvest_due(&p, 106.9), "harvest still open before 7 s");
  ok(syncpass_harvest_due(&p, 107.0), "stalled ref-sub harvest is due at 7 s");
  ok(syncpass_syncing(&p), "harvest stall has not yet left Syncing");

  syncpass_begin_audio(&p, 107.0);
  ok(p.phase == SYNCPASS_AUDIO, "audio fallback starts after harvest stall");
  ok(!syncpass_audio_due(&p, 117.9), "audio window still open before 11 s");
  ok(syncpass_audio_due(&p, 118.0), "audio window times out at 11 s");

  /* 0 samples / decoder fail: never hang */
  syncpass_end(&p, syncpass_unavailable());
  ok(!syncpass_busy(&p), "failed audio fallback leaves the busy phase");
  ok(!syncpass_syncing(&p), "failed audio fallback is not still Syncing");
  ok(!strcmp(p.st, "Sync unavailable"), "failed audio fallback ends on Sync unavailable");
}

static void simulate_zero_sample_audio(void) {
  SyncPass p;
  syncpass_start(&p, 0.0, 0);
  syncpass_begin_audio(&p, 0.2);
  /* 0-sample window: treat as fail immediately, do not wait out the clock */
  syncpass_end(&p, syncpass_unavailable());
  ok(!syncpass_busy(&p) && !syncpass_syncing(&p), "0-sample audio fallback exits Syncing at once");
  ok(!strcmp(p.st, syncpass_unavailable()), "0-sample audio fallback is Sync unavailable");
}

static void simulate_overall_watchdog(void) {
  SyncPass p;
  syncpass_start(&p, 0.0, 0);
  syncpass_begin_match(&p);
  ok(syncpass_syncing(&p), "match job still shows a wait status");
  ok(!syncpass_overall_due(&p, 14.9), "overall watchdog is quiet before 15 s");
  ok(syncpass_watchdog(&p, 15.0), "overall watchdog fires at 15 s");
  ok(!syncpass_busy(&p), "watchdog clears the busy phase");
  ok(!syncpass_syncing(&p), "watchdog clears Syncing");
  ok(!strcmp(p.st, "Sync unavailable"), "watchdog ends on Sync unavailable");
}

static void simulate_waiting_terminal(void) {
  SyncPass p;
  syncpass_start(&p, 0.0, 0);
  syncpass_end(&p, syncpass_waiting());
  ok(!syncpass_syncing(&p), "Waiting for dialogue is a terminal status");
  ok(!strcmp(p.st, "Waiting for dialogue..."), "waiting status text");
}

static void simulate_success_clears_syncing(void) {
  SyncPass p;
  syncpass_start(&p, 0.0, 0);
  syncpass_end(&p, "Synced (Ref sub, +1.4s)");
  ok(!syncpass_syncing(&p), "Synced (Ref sub) leaves Syncing");
  syncpass_start(&p, 0.0, 0);
  syncpass_end(&p, "Synced (Audio, -0.8s)");
  ok(!strcmp(p.st, "Synced (Audio, -0.8s)"), "Synced (Audio) is kept");
  ok(!syncpass_syncing(&p), "Synced (Audio) leaves Syncing");
}

static void simulate_empty_end_never_keeps_syncing(void) {
  SyncPass p;
  syncpass_start(&p, 0.0, 0);
  syncpass_end(&p, "");
  ok(!syncpass_syncing(&p), "empty end still leaves Syncing");
  ok(!strcmp(p.st, "Sync unavailable"), "empty end becomes Sync unavailable");
}

int main(void) {
  ok(SYNCPASS_HARVEST_S >= 6.0 && SYNCPASS_HARVEST_S <= 8.0, "harvest timeout is 6-8 s");
  ok(SYNCPASS_AUDIO_S >= 10.0 && SYNCPASS_AUDIO_S <= 12.0, "audio timeout is 10-12 s");
  ok(SYNCPASS_OVERALL_S == 15.0, "overall watchdog is 15 s");

  simulate_stall_then_audio_fail();
  simulate_zero_sample_audio();
  simulate_overall_watchdog();
  simulate_waiting_terminal();
  simulate_success_clears_syncing();
  simulate_empty_end_never_keeps_syncing();

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all syncpass tests passed\n");
  return 0;
}
