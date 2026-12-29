#!/bin/bash
# tests/settings/run.sh : Settings catalog walk with ASan/UBSan
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  "$ROOT/tests/settings/test_settings.c" \
  -o "$ROOT/build/settings_test"
ASAN_OPTIONS=halt_on_error=1:abort_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  "$ROOT/build/settings_test" "$ROOT"
