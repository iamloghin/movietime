#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-unused-parameter -O1 -g \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/movietime/test.c" "$ROOT/src/core/movietime.c" "$ROOT/third_party/cjson/cJSON.c" \
  -lm -o "$ROOT/build/movietime_test"
"$ROOT/build/movietime_test"
