#!/usr/bin/env bash
# Run once on a trusted machine with a private, backed-up home directory.
# Do not run this on a disposable runner. No credentials in the checkout.
set -euo pipefail
umask 077
[[ -z ${CI:-} ]] || { echo "Use a trusted local machine"; exit 1; }
dir="$HOME/.movietime-signing"
case "${1:-}" in
  generate)
    command -v keytool >/dev/null
    command -v openssl >/dev/null
    mkdir -m 700 "$dir" || { echo "Refusing to replace existing signing material."; exit 1; }
    cd "$dir"
    for alias in phone tv; do
      openssl rand -hex 32 > "$alias.pass"
      keytool -genkeypair -storetype PKCS12 -keystore "$alias.p12" \
        -storepass:file "$alias.pass" -alias "$alias" -keyalg RSA \
        -keysize 3072 -validity 10000 -dname "CN=MovieTime $alias"
    done
    echo "Keep an encrypted offline backup of $dir before uploading."
    ;;
  upload)
    cd "$dir"
    repo=iamloghin/movietime
    existing=$(gh secret list --repo "$repo" --limit 1000 --json name --jq '.[].name')
    for alias in phone tv; do
      keytool -list -keystore "$alias.p12" -storepass:file "$alias.pass" -alias "$alias" >/dev/null
      prefix=MT_$(echo "$alias" | tr '[:lower:]' '[:upper:]')
      for suffix in P12 PASSWORD; do
        if grep -Fxq "${prefix}_$suffix" <<<"$existing"; then
          echo "Refusing to overwrite ${prefix}_$suffix. Check existing signing material."; exit 1
        fi
      done
    done
    for alias in phone tv; do
      prefix=MT_$(echo "$alias" | tr '[:lower:]' '[:upper:]')
      base64 < "$alias.p12" | tr -d '\r\n' | gh secret set "${prefix}_P12" --repo "$repo"
      gh secret set "${prefix}_PASSWORD" --repo "$repo" < "$alias.pass"
    done
    ;;
  *) echo "Use generate, back up the directory, then use upload."; exit 2 ;;
esac
