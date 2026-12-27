#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g \
  ${SB_ASAN:+-fsanitize=address,undefined -fno-omit-frame-pointer} \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/mtsync/test_mtsync.c" "$ROOT/src/core/mtsync.c" "$ROOT/third_party/cjson/cJSON.c" \
  -o "$ROOT/build/mtsync_test"
"$ROOT/build/mtsync_test"
