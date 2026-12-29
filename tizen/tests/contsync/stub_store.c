#include "core/store.h"
#include <stdio.h>
#include <string.h>
static char v[16] = "false";
const char *store_get(const char *key, const char *def) { (void)key; return v[0] ? v : def; }
void store_set(const char *key, const char *value) { (void)key; snprintf(v, sizeof v, "%s", value ? value : ""); }
