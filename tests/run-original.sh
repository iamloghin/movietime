#!/bin/bash
# Linux unit tests for MovieTime features, then every existing Linux-runnable test.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
fail=0
run() { echo "== $1"; if ! bash "$1"; then echo "FAILED $1"; fail=1; fi; }
run "$ROOT/tests/cinemagia/run.sh"
run "$ROOT/tests/contsync/run.sh"
run "$ROOT/tests/proflock/run.sh"
run "$ROOT/tests/preflang/run.sh"
run "$ROOT/tests/cinema/run.sh"
run "$ROOT/tests/movietime/run.sh"
for d in "$ROOT"/tests/*/run.sh; do
  case "$d" in *cinemagia*|*contsync*|*proflock*|*preflang*|*cinema*|*movietime*) continue;; esac
  case "$d" in
    */face/run.sh|*/dts/run.sh|*/picsubs/run.sh|*/reports/run.sh|*/best/run.sh)
      echo "== skip $d (needs the Mac preview, Mac OpenGL, a Mac dylib, or the web app dir)"
      continue ;;
  esac
  run "$d"
done
exit $fail
