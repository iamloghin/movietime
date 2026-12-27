#!/bin/bash
# tests/subsync_align/run.sh : embedded cue alignment, voice DSP, retry cadence, audio fallback
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 -g \
  -I"$ROOT/src" \
  "$ROOT/tests/subsync_align/test_subsync_align.c" \
  "$ROOT/src/core/subsync_align.c" "$ROOT/src/core/subsync_cont.c" -lm \
  -o "$ROOT/build/subsync_align_test"
"$ROOT/build/subsync_align_test"
