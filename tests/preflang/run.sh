#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-unused-parameter -O1 -g -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/preflang/test_preflang.c" "$ROOT/src/core/preflang.c" "$ROOT/tests/preflang/stub.c" -o "$ROOT/build/preflang_test"
"$ROOT/build/preflang_test"
