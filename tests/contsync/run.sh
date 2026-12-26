#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 -g -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/contsync/test_contsync.c" "$ROOT/src/core/contsync.c" "$ROOT/tests/contsync/stub_store.c" -o "$ROOT/build/contsync_test"
"$ROOT/build/contsync_test"
