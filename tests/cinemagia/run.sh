#!/bin/bash
# tests/cinemagia/run.sh : Cinemagia lookup, IMDb confirmation, trailer pick, MP4 extraction, fallback
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/cinemagia/test_cinemagia.c" "$ROOT/src/core/cinemagia.c" "$ROOT/third_party/cjson/cJSON.c" \
  -o "$ROOT/build/cinemagia_test"
# parsers only: stub the async bits the test never calls
# (cine_find / cine_wanted need net + i18n; the test uses the parsers and cine_lang_wants)
"$ROOT/build/cinemagia_test" "$ROOT/tests/cinemagia/fixtures"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/cinemagia/test_cine_deliver.c" "$ROOT/src/core/cinemagia.c" "$ROOT/third_party/cjson/cJSON.c" \
  -o "$ROOT/build/cine_deliver_test"
"$ROOT/build/cine_deliver_test" "$ROOT/tests/cinemagia/fixtures"
