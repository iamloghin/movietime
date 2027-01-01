#!/usr/bin/env bash
# Unsigned packaging only. No signing credentials are used on this runner.
set -euo pipefail
platform=${1:?platform}
case "$platform" in android-phone|android-tv|tizen|webos) ;; *) exit 2;; esac
root=$(pwd)
out=$root/packages
export ORIGIN_BUILD="$HOME/origin-build"
p=$ORIGIN_BUILD
mkdir "$p" || { echo "Use a fresh runner with no ~/origin-build"; exit 1; }
mkdir -p "$p"/{mac,src,android,sdk} "$out"
export MOVIETIME_RELEASE="${MOVIETIME_RELEASE:?Explicit release tag required}"
cd "$platform"
python3 -I "$root/ci/release_meta.py" stage "$platform"
fetch() { curl --fail --location --retry 3 --proto '=https' "$1" -o "$p/src/${1##*/}"; }
if [[ $platform != webos ]]; then
  fetch https://github.com/libsdl-org/SDL/releases/download/release-2.30.12/SDL2-2.30.12.tar.gz
fi
if [[ $platform == android-* ]]; then
  sdkmanager "platforms;android-36" "build-tools;35.0.0" "ndk;27.2.12479018"
  ln -s "$ANDROID_HOME" "$p/android/sdk"
  export NDK="$ANDROID_HOME/ndk/27.2.12479018"
  fetch https://services.gradle.org/distributions/gradle-8.11.1-bin.zip
  unzip -q "$p/src/gradle-8.11.1-bin.zip" -d "$p/android"
  fetch https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.2/mbedtls-3.6.2.tar.bz2
  fetch https://curl.se/download/curl-8.11.1.tar.xz
  tar xf "$p/src/SDL2-2.30.12.tar.gz" -C "$p/mac"
  if [[ $platform == android-tv ]]; then
    tools=tools/androidtv
    name=movietime-androidtv
    project=androidtv
    apk=app-release-unsigned.apk
  else
    tools=tools/phone
    name=movietime-android
    project=android-phone
    apk=app-universal-release-unsigned.apk
  fi
  for abi in arm64-v8a armeabi-v7a; do
    bash "$tools/build-deps.sh" "$abi"
    if [[ $platform == android-tv ]]; then
      target=atv-arm64
      if [[ $abi == armeabi-v7a ]]; then target=atv-armv7; fi
      bash tools/build.sh "$target"
    else
      bash tools/phone/build.sh "$abi"
    fi
  done
  # Remove the historical auto-generation block in this disposable checkout.
  grep -q '^# Release keystore, created once\.' "$tools/apk.sh"
  sed -i '/^# Release keystore, created once\./,/^fi$/d' "$tools/apk.sh"
  ! grep -q 'genkeypair' "$tools/apk.sh" || exit 1
  bash "$tools/apk.sh" release
  cp "$project/app/build/outputs/apk/release/$apk" "$out/$name.apk"
  exit 0
fi
python3 -m venv "$p/venv"
source "$p/venv/bin/activate"
pip install ziglang==0.13.0 cryptography lxml pyelftools
export ZIG="$(python -c 'import ziglang,os; print(os.path.dirname(ziglang.__file__))')/zig"
url=https://github.com/openlgtv/buildroot-nc4/releases/latest/download/arm-webos-linux-gnueabi_sdk-buildroot-x86_64.tar.gz
fetch "$url"
tar xf "$p/src/${url##*/}" -C "$p/sdk"
sdkroot=$(find "$p/sdk" -name relocate-sdk.sh -print -quit)
test -n "$sdkroot"
(cd "$(dirname "$sdkroot")" && bash ./relocate-sdk.sh)
export SDK="$(find "$(dirname "$sdkroot")" -name sysroot -print -quit)"
test -n "$SDK"
test -f "$SDK/usr/lib/libGLESv2.so"
if [[ $platform == webos ]]; then
  npm install --prefix "$p/cli" @webos-tools/cli
  export PATH="$p/cli/node_modules/.bin:$PATH"
  bash tools/package.sh
  cp dist/*.ipk "$out/movietime-webos.ipk"
  ar t "$out/movietime-webos.ipk"
else
  fetch https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz
  mkdir -p "$HOME/.dotnet"
  if [[ ! -x "$HOME/.dotnet/dotnet" ]]; then ln -s "$(readlink -f "$(command -v dotnet)")" "$HOME/.dotnet/dotnet"; fi
  bash tools/build-tizen-deps.sh
  # Skip the former build machine's optional artifact copy.
  sed -i '/\/opt\/cursor\/artifacts/d' tools/build-tpk.sh
  sed -i '/^if .*signer\/sign.js/,/^fi$/c cp "$RAW_TPK" "$OUT_TPK"' tools/build-tpk.sh
  if grep -q 'sign-tpk.py' tools/build-tpk.sh; then exit 1; fi
  bash tools/build-tpk.sh
  cp dist/*.tpk "$out/movietime-tizen.tpk"
  unzip -tq "$out/movietime-tizen.tpk"
fi
