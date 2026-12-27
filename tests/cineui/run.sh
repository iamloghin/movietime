#!/bin/bash
# tests/cineui/run.sh : Cinemagia trailer chooser closes on select, Back, and screen exit
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g \
  ${SB_ASAN:+-fsanitize=address,undefined -fno-omit-frame-pointer} \
  -I"$ROOT/src" \
  "$ROOT/tests/cineui/test_cineui.c" "$ROOT/src/screens/cineui_state.c" \
  -o "$ROOT/build/cineui_test"
"$ROOT/build/cineui_test"
