#include "core/mtflow.h"
#include "core/app.h"
#include <stdio.h>
#include <string.h>

static int fails;
static void ok(int c, const char *m) { if (!c) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); }

static char kv[16][2][64]; static int nkv;
static const char *getv(const char *k) {
  for (int i = 0; i < nkv; i++) if (!strcmp(kv[i][0], k)) return kv[i][1];
  return "";
}
const char *store_get(const char *k, const char *d) { const char *v = getv(k); return v[0] ? v : d; }
void store_set(const char *k, const char *v) {
  for (int i = 0; i < nkv; i++) if (!strcmp(kv[i][0], k)) { snprintf(kv[i][1], sizeof kv[i][1], "%s", v ? v : ""); return; }
  if (nkv < 16) { snprintf(kv[nkv][0], sizeof kv[nkv][0], "%s", k); snprintf(kv[nkv][1], sizeof kv[nkv][1], "%s", v ? v : ""); nkv++; }
}
void profiles_set_ask_at_start(int on) { store_set("ask", on ? "true" : "false"); }

int main(void) {
  ok(mtflow_cold_start(0) == MTFLOW_LOGIN, "fresh install opens Profile ID");
  ok(mtflow_cold_start(1) == MTFLOW_HOME, "saved userProfileId cold start opens Home");
  ok(mtflow_after_connect(1) == MTFLOW_HOME, "Connect success goes to Home");
  ok(mtflow_after_connect(0) == MTFLOW_LOGIN, "Connect failure stays on Profile ID");
  ok(mtflow_after_sign_out() == MTFLOW_LOGIN, "Sign Out returns to Profile ID");
  ok(mtflow_after_disabled() == MTFLOW_LOGIN, "403 / disabled profile returns to Profile ID");
  ok(mtflow_show_welcome() == 0, "welcome / tutorial never shown");
  ok(mtflow_show_whos() == 0, "Who's watching never shown");
  ok(mtflow_show_profile_picker() == 0, "profile picker never shown");
  ok(mtflow_after_connect(1) != MTFLOW_LOGIN, "post-connect is not Profile ID");
  ok(mtflow_cold_start(1) != 2, "cold start is not a tutorial screen");

  mtflow_mark_ready();
  ok(!strcmp(store_get("guideSeen", ""), "1"), "Connect marks the guide as seen");
  ok(store_get("whatsNewSeen", "")[0] != 0, "Connect marks What's new as seen");
  ok(!strcmp(store_get("ask", ""), "false"), "Connect turns Ask at start off");

  /* screen ids used by the app: Home is the signed-in destination */
  ok(SCR_HOME != SCR_LOGIN, "Home and Profile ID are different screens");
  ok(mtflow_cold_start(1) == MTFLOW_HOME && SCR_HOME == 1, "Home screen id matches start flow");

  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all mtflow tests passed\n");
  return 0;
}
