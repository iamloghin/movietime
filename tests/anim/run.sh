#!/bin/bash
# tests/anim/run.sh : Reduce animations shortens tweens and is on by default
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/anim/test_anim.c" "$ROOT/src/core/anim.c" -lm -o "$ROOT/build/anim_test"
"$ROOT/build/anim_test"
