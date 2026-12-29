#!/bin/bash
# Live C parser check against the MovieTime bootstrap. Prints profile/settings/plugin names only.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
ID="${1:?profile id required}"
TMP="$(mktemp)"
trap 'rm -f "$TMP"' EXIT
CODE=$(curl -sS -o "$TMP" -w '%{http_code}' -A 'MovieTime-parser-test' --compressed \
  "https://movietime-sync.vercel.app/api/v1/profiles/${ID}/bootstrap")
BYTES=$(wc -c < "$TMP")
echo "http $CODE bytes $BYTES"
[ "$CODE" = 200 ] || { echo "expected HTTP 200"; exit 1; }
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/mtsync/parse_boot.c" "$ROOT/src/core/mtsync.c" "$ROOT/third_party/cjson/cJSON.c" \
  -o "$ROOT/build/mtsync_parse_boot"
"$ROOT/build/mtsync_parse_boot" "$TMP"
