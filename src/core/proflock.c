#include "core/proflock.h"
#include "core/store.h"
#include "core/profiles.h"
#include "core/stremio.h"
#include <stdio.h>
#include <string.h>

static char lockId[12];

static void load(void) {
  snprintf(lockId, sizeof lockId, "%s", store_root_get("profileLock", ""));
}

int proflock_on(void) {
  load();
  if (!lockId[0] || !sb_signed_in()) return 0;
  const Profile *p = profiles_get(lockId);
  if (!p || p->del) { store_root_remove("profileLock"); lockId[0] = 0; return 0; }
  return 1;
}

const char *proflock_id(void) { load(); return lockId; }

int proflock_need_pick(void) {
  if (!sb_signed_in() || !profiles_on()) return 0;
  return !proflock_on();
}

void proflock_set(const char *id) {
  if (!id || !*id) return;
  const Profile *p = profiles_get(id); if (!p || p->del) return;
  store_root_set("profileLock", id);
  snprintf(lockId, sizeof lockId, "%s", id);
}

void proflock_clear(void) { store_root_remove("profileLock"); lockId[0] = 0; }

int proflock_allows(const char *id) {
  if (!proflock_on()) return 1;
  return id && !strcmp(id, lockId);
}

void proflock_apply(void) {
  if (!proflock_on()) return;
  if (strcmp(profiles_active(), lockId)) profiles_use(lockId);
}

void proflock_after_login(void) { proflock_clear(); }
