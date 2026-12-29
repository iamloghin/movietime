#include <stdio.h>
#include "core/anim.h"

static int fails;
static void ok(int cond, const char *msg) { if (!cond) { fprintf(stderr, "FAIL %s\n", msg); fails++; } else printf("ok %s\n", msg); }

int main(void) {
  anim_set_reduce(1);
  ok(anim_reduce == 1, "reduce animations starts on");
  ok(anim_dur(0.30f) > 0.03f && anim_dur(0.30f) < 0.05f, "a 300 ms transition finishes in about 40 ms");
  ok(anim_dur(0.02f) > 0.019f && anim_dur(0.02f) < 0.021f, "a motion already shorter than 50 ms stays as short");
  Tween tw; tween_set(&tw, 0); tween_to(&tw, 1, 0.30f, EASE_LINEAR);
  ok(tw.dur > 0.03f && tw.dur < 0.05f, "tween_to uses the reduced duration");
  Timer1 tm; timer_start(&tm, 0.40f);
  ok(tm.dur > 0.03f && tm.dur < 0.05f, "timer_start uses the reduced duration");

  anim_set_reduce(0);
  ok(anim_dur(1.0f) > 0.82f && anim_dur(1.0f) < 0.84f, "with reduce off, motion keeps the app speed");
  tween_to(&tw, 0, 1.0f, EASE_LINEAR);
  ok(tw.dur > 0.82f && tw.dur < 0.84f, "tween_to keeps the app speed when reduce is off");
  return fails ? 1 : 0;
}
