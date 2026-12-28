#!/bin/bash
# tests/playersrc/run.sh : in-player Sources, episode-switch reload, and the combined All / Toate view
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$ROOT/build/playersrc"
mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-unused-parameter -g \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/playersrc/test_rows.c" "$ROOT/src/core/addons.c" "$ROOT/third_party/cjson/cJSON.c" \
  -o "$OUT/rows"
"$OUT/rows"
awk '/^\/\* ---- streams/{on=1} /^\/\* ---- search suggestions/{on=0} on' "$ROOT/src/core/stremio.c" > "$OUT/streams-section.inc"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -g \
  -I"$OUT" -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/playersrc/test_reload.c" "$ROOT/src/core/addons.c" "$ROOT/third_party/cjson/cJSON.c" \
  -o "$OUT/reload"
"$OUT/reload"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-unused-parameter -g \
  -I"$ROOT/src" \
  "$ROOT/tests/playersrc/test_all.c" \
  -o "$OUT/all"
"$OUT/all"
