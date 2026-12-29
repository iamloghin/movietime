#include "core/subsvad.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
static void ok(int c, const char *m) { if (!c) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); }

int main(void) {
  SubRefTrack tr[4] = {
    { 1, "eng", "English SDH", 1, 1, 0 },
    { 2, "eng", "English", 1, 0, 0 },
    { 3, "ron", "Romanian", 1, 0, 0 },
    { 4, "eng", "PGS", 0, 0, 0 },
  };
  ok(subsvad_pick_ref(tr, 4) == 1, "prefers English non-SDH text");
  ok(subsvad_is_bitmap_codec("S_HDMV/PGS"), "PGS is bitmap");
  ok(subsvad_is_bitmap_codec("S_VOBSUB"), "VobSub is bitmap");
  ok(!subsvad_is_bitmap_codec("S_TEXT/UTF8"), "UTF8 is text");

  /* 5.1: speech bursts on the centre channel at 1.0s and 2.0s */
  int rate = 16000, ch = 6, secs = 4, ns = rate * secs * ch;
  short *pcm = calloc((size_t)ns, sizeof *pcm);
  for (int t = 0; t < rate * secs; t++) {
    double sec = t / (double)rate;
    int on = (sec > 1.0 && sec < 1.25) || (sec > 2.0 && sec < 2.25);
    short v = on ? (short)(12000 * sin(2 * 3.14159265 * 800 * sec)) : 0;
    pcm[t * ch + 2] = v; /* FC */
  }
  unsigned char *mask = NULL; int nm = 0; double step = 0;
  ok(subsvad_speech_mask(pcm, ns, ch, rate, &mask, &nm, &step), "centre-channel VAD finds speech");
  Cue cues[2] = { { 1.05, 1.3, "hello" }, { 2.02, 2.3, "there" } };
  double d = 99; float sc = 0;
  /* cues already aligned: delay near 0 */
  int hit = subsvad_match(cues, 2, mask, nm, step, 0, &d, &sc);
  /* two cues is below the matcher floor of 4: add two more */
  Cue more[4] = { { 1.05, 1.3, "hello" }, { 2.02, 2.3, "there" }, { 1.08, 1.28, "hi" }, { 2.05, 2.28, "yo" } };
  hit = subsvad_match(more, 4, mask, nm, step, 0, &d, &sc);
  ok(hit && fabs(d) < 0.25, "audio match near zero when aligned");

  /* shift cues early by 0.4s: matcher should recover about +0.4 */
  Cue late[4] = { { 0.65, 0.9, "hello" }, { 1.62, 1.9, "there" }, { 0.68, 0.88, "hi" }, { 1.65, 1.88, "yo" } };
  hit = subsvad_match(late, 4, mask, nm, step, 0, &d, &sc);
  ok(hit && d > 0.2 && d < 0.6, "audio match recovers a positive delay");

  char st[80];
  subsvad_status(st, sizeof st, "Ref sub", 1.4, 0);
  ok(!strcmp(st, "Synced (Ref sub, +1.4s)"), "status Ref sub");
  subsvad_status(st, sizeof st, "Audio", -0.8, 0);
  ok(!strcmp(st, "Synced (Audio, -0.8s)"), "status Audio");
  subsvad_status(st, sizeof st, NULL, 0, 1);
  ok(!strcmp(st, "Waiting for dialogue..."), "waiting status");
  ok(strcmp(st, "Syncing…") != 0, "waiting is not Syncing");

  free(pcm); free(mask);
  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all subsvad tests passed\n");
  return 0;
}
