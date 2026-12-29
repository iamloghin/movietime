#!/bin/bash
# tests/cinemagia/run.sh : Cinemagia parsers (Clayface + Dune Part Three 7-trailer fixture)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g \
  -I"$ROOT/tests/cinemagia/stub" -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/cinemagia/test_cinemagia.c" "$ROOT/tests/cinemagia/stub.c" \
  "$ROOT/src/core/cinemagia.c" "$ROOT/third_party/cjson/cJSON.c" -lpthread -o "$ROOT/build/cinemagia_test"
"$ROOT/build/cinemagia_test" "$ROOT/tests/cinemagia/fixtures"
