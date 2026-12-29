#!/bin/bash
# tests/srcfilt/run.sh : All / Toate combined Sources view on Details and the in-player drawer
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$ROOT/src" \
  "$ROOT/tests/srcfilt/test_srcfilt.c" "$ROOT/src/core/srcfilt.c" \
  -o "$ROOT/build/srcfilt_test"
ASAN_OPTIONS=halt_on_error=1:abort_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  "$ROOT/build/srcfilt_test"
