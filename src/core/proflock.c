#include "core/proflock.h"
#include "core/store.h"
#include "core/profiles.h"
#include <stdio.h>
#include <string.h>

/* stored at the account root so a profile switch cannot hide the lock */
static const char *K_ID = "profLockId";
static const char *K_NEED = "profLockNeed";

void proflock_on_login(void) {
  store_root_set(K_ID, "");
  store_root_set(K_NEED, "true");
}
void proflock_on_logout(void) {
  store_root_remove(K_ID);
  store_root_remove(K_NEED);
}
void proflock_lock(const char *id) {
  if (!id || !*id) return;
  store_root_set(K_ID, id);
  store_root_set(K_NEED, "false");
}
const char *proflock_id(void) { return store_root_get(K_ID, ""); }
int proflock_need_pick(void) { return !strcmp(store_root_get(K_NEED, "false"), "true"); }
int proflock_on(void) {
  const char *id = proflock_id();
  if (!id[0] || proflock_need_pick()) return 0;
  const Profile *p = profiles_get(id);
  return p && !p->del;
}
int proflock_allows(const char *id) {
  if (!proflock_on()) return 1;
  return id && !strcmp(id, proflock_id());
}
int proflock_hide_switchers(void) { return proflock_on(); }
void proflock_tick(void) {
  const char *id = proflock_id();
  if (!id[0]) return;
  if (!profiles_on()) return;
  if (profiles_count() <= 0) { /* no profiles: drop the lock, next start can pick again */
    store_root_set(K_ID, ""); store_root_set(K_NEED, "true"); return;
  }
  const Profile *p = profiles_get(id);
  if (!p || p->del) { /* locked profile gone: clear and ask again */
    fprintf(stderr, "[proflock] locked profile gone: pick again\n");
    store_root_set(K_ID, ""); store_root_set(K_NEED, "true");
  }
}
