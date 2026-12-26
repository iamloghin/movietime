#include "core/net.h"
#include <stdlib.h>
unsigned net_get_hdr(const char *url, const char *extraHeader, NetCb cb, void *ud) { (void)url; (void)extraHeader; (void)cb; (void)ud; return 1; }
void net_cancel(unsigned id) { (void)id; }
