#!/usr/bin/env bash
# Post-build signing on a clean runner, with no Gradle or dependency installers.
set -euo pipefail
umask 077
case "$1" in
  android-phone) alias=phone; name=movietime-android ;;
  android-tv) alias=tv; name=movietime-androidtv ;;
  *) exit 2 ;;
esac
: "${MT_P12:?missing owner signing key}" "${MT_PASSWORD:?missing keystore password}"
build_tools="$ANDROID_HOME/build-tools/35.0.0"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
printf '%s' "$MT_P12" | base64 --decode > "$tmp/key.p12"
unset MT_P12
mkdir -p signed
"$build_tools/zipalign" -P 16 -f 4 "$name-unsigned.apk" "$tmp/aligned.apk"
"$build_tools/apksigner" sign --ks "$tmp/key.p12" --ks-key-alias "$alias" \
  --ks-pass env:MT_PASSWORD --out "signed/$name.apk" "$tmp/aligned.apk"
unset MT_PASSWORD
"$build_tools/apksigner" verify --print-certs "signed/$name.apk"
