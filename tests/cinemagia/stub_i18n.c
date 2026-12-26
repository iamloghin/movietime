#include "core/i18n.h"
static const char *L = "ro";
void stub_lang(const char *l) { L = l; }
const char *i18n_lang(void) { return L; }
const char *T(const char *en) { return en; }
