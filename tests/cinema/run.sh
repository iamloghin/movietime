#!/bin/bash
# tests/cinema/run.sh : in-cinemas / no digital release classification
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -DCINEMA_TEST -Wall -Wextra -Werror -O1 -g \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/cinema/test_cinema.c" "$ROOT/src/core/cinema.c" \
  -o "$ROOT/build/cinema_test"
"$ROOT/build/cinema_test"
