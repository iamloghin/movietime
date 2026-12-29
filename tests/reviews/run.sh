#!/bin/bash
# MovieTime reviews payload parse. No network.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 -g \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/reviews/test_reviews.c" "$ROOT/src/core/reviews_parse.c" "$ROOT/third_party/cjson/cJSON.c" \
  -lm -o "$ROOT/build/reviews_test"
"$ROOT/build/reviews_test"
