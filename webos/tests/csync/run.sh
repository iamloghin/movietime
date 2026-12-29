#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
# scheduler only: stub store
cat > "$ROOT/build/csync_store_stub.c" <<'EOF'
#include <string.h>
static char v[16] = "false";
const char *store_get(const char *k, const char *d) { (void)k; return v[0] ? v : d; }
void store_set(const char *k, const char *val) { (void)k; snprintf(v, sizeof v, "%s", val ? val : ""); }
EOF
# the stub uses snprintf
sed -i '1i#include <stdio.h>' "$ROOT/build/csync_store_stub.c"
cc -std=c11 -Wall -Wextra -Werror -O1 -g -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/csync/test.c" "$ROOT/src/core/cinesync.c" "$ROOT/build/csync_store_stub.c" -o "$ROOT/build/csync_test"
"$ROOT/build/csync_test"
