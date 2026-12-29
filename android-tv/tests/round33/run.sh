#!/bin/bash
# tests/round33/run.sh : ratings, reviews, person parsers and release tags
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/round33/test_round33.c" "$ROOT/tests/round33/stubs.c" "$ROOT/src/core/ratings.c" "$ROOT/src/core/reviews_parse.c" "$ROOT/src/core/person.c" \
  "$ROOT/third_party/cjson/cJSON.c" \
  -o "$ROOT/build/round33_test" -lm
ASAN_OPTIONS=halt_on_error=1:abort_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  "$ROOT/build/round33_test"
