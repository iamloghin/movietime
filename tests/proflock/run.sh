#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-unused-parameter -O1 -g -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/proflock/test_proflock.c" "$ROOT/src/core/proflock.c" "$ROOT/tests/proflock/stub.c" -o "$ROOT/build/proflock_test"
"$ROOT/build/proflock_test"
