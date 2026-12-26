#!/bin/bash
# tests/subsync_cont/run.sh : when continuous auto-sync asks for a pass
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 -g \
  -I"$ROOT/src" \
  "$ROOT/tests/subsync_cont/test_subsync_cont.c" "$ROOT/src/core/subsync_cont.c" -lm \
  -o "$ROOT/build/subsync_cont_test"
"$ROOT/build/subsync_cont_test"
