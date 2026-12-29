#include "core/syncpass.h"
#include <stdio.h>
#include <string.h>

const char *syncpass_unavailable(void) { return "Sync unavailable"; }
const char *syncpass_waiting(void) { return "Waiting for dialogue..."; }

int syncpass_is_wait_text(const char *st) {
  if (!st || !st[0]) return 0;
  return strstr(st, "Syncing") || strstr(st, "Looking for") || strstr(st, "sincronizeaz") || strstr(st, "caut");
}

void syncpass_start(SyncPass *p, double now, int quiet) {
  if (!p) return;
  memset(p, 0, sizeof *p);
  p->phase = SYNCPASS_HARVEST;
  p->quiet = quiet ? 1 : 0;
  p->t0 = now;
  if (!quiet) snprintf(p->st, sizeof p->st, "Syncing…");
}

int syncpass_busy(const SyncPass *p) { return p && p->phase != SYNCPASS_IDLE; }

int syncpass_syncing(const SyncPass *p) {
  return p && (p->phase != SYNCPASS_IDLE || syncpass_is_wait_text(p->st));
}

int syncpass_harvest_due(const SyncPass *p, double now) {
  return p && p->phase == SYNCPASS_HARVEST && now - p->t0 >= SYNCPASS_HARVEST_S;
}

int syncpass_audio_due(const SyncPass *p, double now) {
  return p && p->phase == SYNCPASS_AUDIO && now - p->audioAt >= SYNCPASS_AUDIO_S;
}

int syncpass_overall_due(const SyncPass *p, double now) {
  return p && p->phase != SYNCPASS_IDLE && now - p->t0 >= SYNCPASS_OVERALL_S;
}

void syncpass_begin_audio(SyncPass *p, double now) {
  if (!p) return;
  p->phase = SYNCPASS_AUDIO;
  p->audioAt = now;
}

void syncpass_begin_match(SyncPass *p) {
  if (!p) return;
  p->phase = SYNCPASS_MATCH;
  if (!p->quiet) snprintf(p->st, sizeof p->st, "Looking for a matching subtitle…");
}

void syncpass_end(SyncPass *p, const char *why) {
  if (!p) return;
  p->phase = SYNCPASS_IDLE;
  p->quiet = 0;
  if (why && why[0]) snprintf(p->st, sizeof p->st, "%s", why);
  else if (syncpass_is_wait_text(p->st) || !p->st[0]) snprintf(p->st, sizeof p->st, "%s", syncpass_unavailable());
}

int syncpass_watchdog(SyncPass *p, double now) {
  if (!syncpass_overall_due(p, now)) return 0;
  syncpass_end(p, syncpass_unavailable());
  return 1;
}
