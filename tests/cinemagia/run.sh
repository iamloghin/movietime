#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-unused-parameter -O1 -g \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/cinemagia/test_cinemagia.c" "$ROOT/src/core/cinemagia.c" \
  "$ROOT/tests/cinemagia/stub_net.c" "$ROOT/tests/cinemagia/stub_i18n.c" \
  "$ROOT/third_party/cjson/cJSON.c" -o "$ROOT/build/cinemagia_test"
"$ROOT/build/cinemagia_test" "$ROOT/tests/cinemagia/fixtures"
