#include "core/proflock.h"
#include "core/store.h"
#include "core/profiles.h"
#include <stdio.h>
#include <string.h>

int proflock_on(void) { const char *id = store_root_get("profLock", ""); return id && id[0]; }
const char *proflock_id(void) { return store_root_get("profLock", ""); }
void proflock_set(const char *id) { if (id && id[0]) store_root_set("profLock", id); }
void proflock_clear(void) { store_root_remove("profLock"); }
int proflock_allows(const char *id) {
  if (!proflock_on()) return 1;
  if (!id) return 0;
  return !strcmp(id, proflock_id());
}
int proflock_hide_switchers(void) { return proflock_on(); }

int proflock_apply_start(void) {
  if (!proflock_on()) return 0;
  if (!profiles_on() || profiles_count() <= 0) { /* 0 profiles: stay on main, keep lock only if main */
    if (strcmp(proflock_id(), PROF_MAIN)) proflock_clear();
    return profiles_count() > 0;
  }
  const char *id = proflock_id();
  const Profile *p = profiles_get(id);
  if (!p || p->del) { /* deleted locked profile: unlock and ask again */
    proflock_clear();
    return 0;
  }
  if (strcmp(profiles_active(), id)) profiles_use(id);
  return 1;
}
