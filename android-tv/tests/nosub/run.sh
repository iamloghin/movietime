#!/bin/bash
# tests/nosub/run.sh : no-preferred-subtitle popup state, persisted allowlist, sanitised names
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/nosub/test_nosub.c" "$ROOT/src/core/nosubok.c" "$ROOT/src/screens/nosubui_state.c" \
  "$ROOT/third_party/cjson/cJSON.c" \
  -o "$ROOT/build/nosub_test"
ASAN_OPTIONS=halt_on_error=1:abort_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  "$ROOT/build/nosub_test"
