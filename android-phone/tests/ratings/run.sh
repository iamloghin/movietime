#!/bin/bash
# Ratings parse/format/prefs and profile-secret presence. No network.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 -g \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/ratings/test_ratings.c" \
  "$ROOT/src/core/ratings.c" "$ROOT/src/core/secrets.c" "$ROOT/src/core/movietime_json.c" \
  "$ROOT/third_party/cjson/cJSON.c" \
  -lm -lz -o "$ROOT/build/ratings_test"
"$ROOT/build/ratings_test"
