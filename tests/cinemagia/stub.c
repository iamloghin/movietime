#include "core/i18n.h"
#include "core/net.h"
#include <stdlib.h>
#include <string.h>
const char *i18n_lang(void) { const char *l = getenv("SB_TEST_LANG"); return l && *l ? l : "ro"; }
const char *T(const char *en) { return en; }
unsigned char *net_fetch_sync_hdr(const char *url, const char *hdr, size_t *len, int *status, int timeoutMs) {
  (void)url; (void)hdr; (void)timeoutMs; if (len) *len = 0; if (status) *status = 0; return NULL;
}
