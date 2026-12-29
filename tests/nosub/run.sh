#!/bin/bash
# Missing-subtitle popup layout and dismiss flags.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 -g \
  -I"$ROOT/src" \
  "$ROOT/tests/nosub/test_nosub.c" "$ROOT/src/phone/nosub_modal.c" \
  -lm -o "$ROOT/build/nosub_test"
"$ROOT/build/nosub_test"
