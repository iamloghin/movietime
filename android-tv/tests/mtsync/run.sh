#!/bin/bash
# tests/mtsync/run.sh : MovieTime history watch_status and subtitle appearance settings sync
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/mtsync/test_mtsync.c" "$ROOT/src/core/mtsync.c" "$ROOT/third_party/cjson/cJSON.c" \
  -o "$ROOT/build/mtsync_test"
ASAN_OPTIONS=halt_on_error=1:abort_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  "$ROOT/build/mtsync_test"
