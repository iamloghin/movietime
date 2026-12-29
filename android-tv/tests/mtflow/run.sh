#!/bin/bash
# tests/mtflow/run.sh : MovieTime start / post-connect / sign-out screen flow
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g \
  ${SB_ASAN:+-fsanitize=address,undefined -fno-omit-frame-pointer} \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/mtflow/test_mtflow.c" "$ROOT/src/core/mtflow.c" \
  -o "$ROOT/build/mtflow_test"
"$ROOT/build/mtflow_test"
