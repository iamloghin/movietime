#!/bin/bash
# tests/syncpass/run.sh : Auto-Sync timeouts; stalled harvest and failing audio leave Syncing
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g \
  ${SB_ASAN:+-fsanitize=address,undefined -fno-omit-frame-pointer} \
  -I"$ROOT/src" \
  "$ROOT/tests/syncpass/test_syncpass.c" "$ROOT/src/core/syncpass.c" \
  -o "$ROOT/build/syncpass_test"
"$ROOT/build/syncpass_test"
# AudioTap must always return: HTTP open timeout, decode timeout, exception / 0 samples
grep -q 'OPEN_MS' "$ROOT/androidtv/app/src/main/java/app/stremioorigin/tv/AudioTap.java"
grep -q 'DECODE_MS' "$ROOT/androidtv/app/src/main/java/app/stremioorigin/tv/AudioTap.java"
grep -q 'got <= 0' "$ROOT/androidtv/app/src/main/java/app/stremioorigin/tv/AudioTap.java"
grep -q 'SYNCPASS_OVERALL_S' "$ROOT/src/screens/player.c"
grep -q 'SYNCPASS_HARVEST_S' "$ROOT/src/screens/player.c"
echo "ok AudioTap and player watchdog guards"
