#include "core/proflock.h"
#include "core/profiles.h"
#include <stdio.h>
#include <string.h>

static int fails;
static void ok(int c, const char *m) { if (!c) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); }

static char lock[12];
static int signedIn = 1, profilesOn = 1;
static Profile mainp = { .id = "main", .name = "Main" };
static Profile kid = { .id = "kid1", .name = "Kid" };
static char active[12] = "main";

const char *store_root_get(const char *k, const char *d) { (void)d; return !strcmp(k, "profileLock") ? lock : ""; }
void store_root_set(const char *k, const char *v) { if (!strcmp(k, "profileLock")) snprintf(lock, sizeof lock, "%s", v); }
void store_root_remove(const char *k) { if (!strcmp(k, "profileLock")) lock[0] = 0; }
int sb_signed_in(void) { return signedIn; }
int profiles_on(void) { return profilesOn; }
const Profile *profiles_get(const char *id) {
  if (!strcmp(id, "main")) return &mainp;
  if (!strcmp(id, "kid1") && !kid.del) return &kid;
  if (!strcmp(id, "kid1") && kid.del) return &kid;
  return NULL;
}
const char *profiles_active(void) { return active; }
int profiles_use(const char *id) { snprintf(active, sizeof active, "%s", id); return 1; }

int main(void) {
  lock[0] = 0; kid.del = 0; snprintf(active, sizeof active, "main");
  ok(!proflock_on(), "no lock at first");
  ok(proflock_need_pick(), "fresh login needs a pick");
  ok(proflock_allows("kid1"), "unlocked: any profile");

  proflock_set("kid1");
  ok(proflock_on(), "locked");
  ok(!strcmp(proflock_id(), "kid1"), "locked id");
  ok(!proflock_need_pick(), "locked: no picker");
  ok(proflock_allows("kid1"), "locked profile allowed");
  ok(!proflock_allows("main"), "other profile refused");
  snprintf(active, sizeof active, "main");
  proflock_apply();
  ok(!strcmp(active, "kid1"), "apply switches to locked profile");

  kid.del = 1;
  ok(!proflock_on(), "deleted locked profile clears lock");
  ok(proflock_need_pick(), "deleted: pick again");
  kid.del = 0;

  proflock_set("main");
  ok(proflock_on() && !strcmp(proflock_id(), "main"), "0 extra profiles: lock to main");

  proflock_after_login();
  ok(!proflock_on() && proflock_need_pick(), "fresh login clears lock");

  proflock_set("kid1");
  proflock_clear();
  ok(!proflock_on(), "logout clears lock");

  signedIn = 0;
  ok(!proflock_need_pick(), "signed out: no pick");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all proflock tests passed\n");
  return 0;
}
