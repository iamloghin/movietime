#include "core/store.h"
#include "core/profiles.h"
#include <stdio.h>
#include <string.h>
static char lockv[16];
static Profile P[2]; static int n = 1; static char active[12] = "main";
const char *store_root_get(const char *k, const char *def) { (void)k; return lockv[0] ? lockv : def; }
void store_root_set(const char *k, const char *v) { (void)k; snprintf(lockv, sizeof lockv, "%s", v ? v : ""); }
void store_root_remove(const char *k) { (void)k; lockv[0] = 0; }
int profiles_on(void) { return 1; }
int profiles_count(void) { return n; }
const Profile *profiles_get(const char *id) { for (int i = 0; i < n; i++) if (!strcmp(P[i].id, id)) return &P[i]; return NULL; }
const char *profiles_active(void) { return active; }
int profiles_use(const char *id) { snprintf(active, sizeof active, "%s", id); return 1; }
void stub_setup(void) { memset(P, 0, sizeof P); snprintf(P[0].id, sizeof P[0].id, "main"); snprintf(P[1].id, sizeof P[1].id, "kid"); n = 2; snprintf(active, sizeof active, "main"); lockv[0] = 0; }
void stub_delete_kid(void) { P[1].del = 1; n = 1; }
void stub_zero(void) { n = 0; }
