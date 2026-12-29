#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-unused-parameter -O1 -g \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/mtparse/test.c" "$ROOT/src/core/ratings.c" "$ROOT/src/core/person.c" "$ROOT/src/core/reviews_parse.c" \
  "$ROOT/third_party/cjson/cJSON.c" -lm -o "$ROOT/build/mtparse_test"
"$ROOT/build/mtparse_test"
