#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-unused-parameter -O1 -g \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/cinema/test_cinema.c" "$ROOT/src/core/cinema.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$ROOT/build/cinema_test"
"$ROOT/build/cinema_test"
