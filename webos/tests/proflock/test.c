#include "core/proflock.h"
#include "core/profiles.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, m) do { if (!(c)) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); } while (0)

static char rootk[8][32], rootv[8][64]; static int nr;
static int findk(const char *k) { for (int i = 0; i < nr; i++) if (!strcmp(rootk[i], k)) return i; return -1; }
const char *store_root_get(const char *k, const char *def) { int i = findk(k); return i < 0 ? def : rootv[i]; }
void store_root_set(const char *k, const char *val) { int i = findk(k); if (i < 0) { i = nr++; snprintf(rootk[i], 32, "%s", k); } snprintf(rootv[i], 64, "%s", val ? val : ""); }
void store_root_remove(const char *k) { int i = findk(k); if (i >= 0) { rootk[i][0] = 0; rootv[i][0] = 0; } }

static Profile P[3]; static int np, pon = 1;
int profiles_on(void) { return pon; }
int profiles_count(void) { int n = 0; for (int i = 0; i < np; i++) if (!P[i].del) n++; return n; }
const Profile *profiles_get(const char *id) { for (int i = 0; i < np; i++) if (!strcmp(P[i].id, id)) return &P[i]; return NULL; }

int main(void) {
  memset(P, 0, sizeof P); np = 2;
  snprintf(P[0].id, sizeof P[0].id, "main"); snprintf(P[1].id, sizeof P[1].id, "kid");
  proflock_on_logout();
  CHECK(!proflock_on() && !proflock_need_pick(), "logged out: no lock");
  proflock_on_login();
  CHECK(proflock_need_pick() && !proflock_on(), "fresh login needs a pick");
  CHECK(proflock_allows("kid"), "before lock, switches allowed");
  proflock_lock("kid");
  CHECK(proflock_on() && !strcmp(proflock_id(), "kid"), "locked to kid");
  CHECK(proflock_allows("kid") && !proflock_allows("main"), "refuse other profiles");
  CHECK(proflock_hide_switchers(), "hide switchers while locked");
  /* later launch: lock still stored */
  CHECK(proflock_on() && !proflock_need_pick(), "subsequent launch stays locked");
  P[1].del = 1;
  proflock_tick();
  CHECK(proflock_need_pick() && !proflock_on(), "deleted locked profile: pick again");
  P[1].del = 0; np = 0;
  proflock_lock("main");
  proflock_tick();
  CHECK(proflock_need_pick(), "0 profiles: graceful");
  np = 2; proflock_lock("main");
  proflock_on_logout();
  CHECK(!proflock_on() && !proflock_id()[0], "logout clears the lock");
  if (fails) return 1;
  printf("all profile lock tests passed\n");
  return 0;
}
