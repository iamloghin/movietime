#include "core/anim.h"
#include <stdio.h>
#include <string.h>

static int fails;
static void ok(int c, const char *m) { if (!c) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); }

static char reduce[8] = "true";
const char *store_get(const char *k, const char *d) { (void)d; return !strcmp(k, "reduceAnim") ? reduce : d; }

int main(void) {
  ok(anim_reduce(), "reduce animations defaults on");
  ok(anim_dur(0.28f) <= 0.016f + 1e-6f, "a reduced tween lasts one frame");
  Tween t; memset(&t, 0, sizeof t); tween_to(&t, 1, 0.28f, EASE_ROW);
  ok(t.dur <= 0.016f + 1e-6f, "tween_to uses the reduced duration");
  snprintf(reduce, sizeof reduce, "false");
  ok(!anim_reduce(), "the setting can turn full motion back on");
  ok(anim_dur(0.28f) > 0.2f, "full motion keeps the asked duration");
  return fails ? 1 : 0;
}
