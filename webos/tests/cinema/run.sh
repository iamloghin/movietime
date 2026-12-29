#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 -g -I"$ROOT/src" \
  "$ROOT/tests/cinema/test.c" "$ROOT/src/core/cinemabadge.c" -o "$ROOT/build/cinema_test"
"$ROOT/build/cinema_test"
