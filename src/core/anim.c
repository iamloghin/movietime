#include "core/anim.h"
#include "core/store.h"
#include <string.h>

int anim_reduce(void) {
  const char *v = store_get("reduceAnim", "true");
  return !v || strcmp(v, "false") != 0;
}

float anim_dur(float dur) {
  if (dur <= 0) return dur;
  if (!anim_reduce()) return dur;
  return dur < 0.016f ? dur : 0.016f;
}
