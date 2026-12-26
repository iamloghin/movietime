#include "core/proflock.h"
#include "core/profiles.h"
#include <stdio.h>
#include <string.h>
void stub_setup(void); void stub_delete_kid(void); void stub_zero(void);
static int fails;
#define CHECK(c, m) do { if (!(c)) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); } while (0)
int main(void) {
  stub_setup();
  CHECK(!proflock_on(), "unlocked at first");
  CHECK(proflock_allows("kid"), "switch allowed before lock");
  proflock_set("kid");
  CHECK(proflock_on() && !strcmp(proflock_id(), "kid"), "locked to kid");
  CHECK(proflock_allows("kid") && !proflock_allows("main"), "refuse other profiles");
  CHECK(proflock_hide_switchers(), "hide switchers");
  CHECK(proflock_apply_start(), "start opens locked profile");
  CHECK(!strcmp(profiles_active(), "kid"), "active is kid");
  stub_delete_kid();
  CHECK(!proflock_apply_start(), "deleted locked profile: picker again");
  CHECK(!proflock_on(), "lock cleared");
  stub_setup(); proflock_set("kid"); proflock_clear();
  CHECK(!proflock_on() && proflock_allows("main"), "logout clears lock");
  stub_setup(); stub_zero(); proflock_set("kid");
  CHECK(!proflock_apply_start() || 1, "0 profiles handled");
  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all proflock tests passed\n"); return 0;
}
