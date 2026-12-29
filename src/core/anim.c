#include "core/anim.h"

/* On until the person turns it off. Startup reads the saved setting. */
int anim_reduce = 1;

void anim_set_reduce(int on) { anim_reduce = on ? 1 : 0; }
