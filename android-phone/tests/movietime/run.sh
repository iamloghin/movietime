#!/bin/bash
# tests/movietime/run.sh : MovieTime sync payloads, status errors, settings, history telemetry, plugin lock, profile name and avatar
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 -g \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/movietime/test_movietime.c" "$ROOT/src/core/movietime_json.c" "$ROOT/third_party/cjson/cJSON.c" \
  -lm -lz -o "$ROOT/build/movietime_test"
"$ROOT/build/movietime_test"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 -g \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" -I"$ROOT/third_party/stb" \
  "$ROOT/tests/movietime/test_profile.c" "$ROOT/src/core/movietime_json.c" "$ROOT/src/core/movietime_avatar.c" "$ROOT/third_party/cjson/cJSON.c" \
  -lm -lz -o "$ROOT/build/movietime_profile_test"
"$ROOT/build/movietime_profile_test"
"$ROOT/tests/ratings/run.sh"
bash "$ROOT/tests/nosub/run.sh"
bash "$ROOT/tests/reviews/run.sh"
