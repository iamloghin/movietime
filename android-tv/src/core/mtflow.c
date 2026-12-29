#include "core/mtflow.h"
#include "core/store.h"
#include "core/profiles.h"
#include <string.h>

int mtflow_cold_start(int signed_in) { return signed_in ? MTFLOW_HOME : MTFLOW_LOGIN; }
int mtflow_after_connect(int bootstrap_ok) { return bootstrap_ok ? MTFLOW_HOME : MTFLOW_LOGIN; }
int mtflow_after_sign_out(void) { return MTFLOW_LOGIN; }
int mtflow_after_disabled(void) { return MTFLOW_LOGIN; }
int mtflow_show_welcome(void) { return 0; }
int mtflow_show_whos(void) { return 0; }
int mtflow_show_profile_picker(void) { return 0; }

void mtflow_mark_ready(void) {
  store_set("guideSeen", "1");
  if (!store_get("whatsNewSeen", "")[0]) store_set("whatsNewSeen", "movietime");
  store_set("guideVer", "1.2");
  profiles_set_ask_at_start(0);
}
