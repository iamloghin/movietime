#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/prefsubs/test_prefsubs.c" "$ROOT/src/core/prefsubs.c" -o "$ROOT/build/prefsubs_test"
"$ROOT/build/prefsubs_test"
