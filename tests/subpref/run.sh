#!/bin/bash
# tests/subpref/run.sh : preferred subtitle languages, matching, and the source filter
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 -g \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/subpref/test_subpref.c" "$ROOT/src/core/subpref.c" \
  -o "$ROOT/build/subpref_test"
"$ROOT/build/subpref_test"
