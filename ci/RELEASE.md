# Official release review

Run MovieTime persistent signing on reviewed main with one explicit vYYYY.MM.DD-N tag. Use a real calendar date and revision 1–99 without padding. Validation rejects a tag at or below GitHub Latest, a reused tag and stale main. Signing approvals, environment, keys and certificate checks stay unchanged.

Both Android version codes are YYYYMMDDNN (maximum year 2099). TV keeps the full tag as versionName. Phone, Tizen and LG use a numeric triple formed from the two-digit year, whole tens of day-of-year, and the remaining day digit times 100 plus revision. For example v2026.12.30-2 becomes 26.36.402 and Android code 2026123002. The change from 1.x is intentional. Stage runs in disposable CI copies only. The updater compares the full calendar tag on all platforms. Local builds without an explicit version retain development defaults.

Before final approval check the inspect job for all four package IDs, versions, native updater records and hashes. The sign job repeats the checks on downloaded packages and validates the signed files against SHA256SUMS. The artifact is movietime-signed-<tag>-<sha>. No publication runs automatically. Before publishing, verify the exact run, SHA, requested tag, artifact digest and public certificate pins from docs/SIGNING.md. Extract the five files to signed/ on an Android SDK host with build-tools 35.0.0 and run:

    MOVIETIME_RELEASE="$TAG" python3 -I ci/release_meta.py signed
    (cd signed && sha256sum -c SHA256SUMS)

Only publish the verified files for that exact tag and SHA. Keep the update page on Samsung and LG user-initiated. A successful package inspection does not establish device installation or automatic update support.
