#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -Wall -Wextra -Wno-unused-parameter -O1 -g -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/proflock/test_proflock.c" "$ROOT/src/core/proflock.c" -o "$ROOT/build/proflock_test"
"$ROOT/build/proflock_test"
