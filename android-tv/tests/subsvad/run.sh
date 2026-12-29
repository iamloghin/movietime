#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/subsvad/test_subsvad.c" "$ROOT/src/core/subsvad.c" -lm \
  -o "$ROOT/build/subsvad_test"
"$ROOT/build/subsvad_test"
