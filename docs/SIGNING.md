# MovieTime signing

Configure the GitHub environment **movietime-signing** with required reviewers and only one selected deployment branch, exactly main (branch, no tags). Protect main and review workflow, action pins and signing scripts before approving each run. Approval must be possible for the designated reviewer. Do not enable debug logs.

| Alias | Encrypted PKCS#12 environment secret | Public environment variable |
|---|---|---|
| phone | MT_PHONE_P12_B64 | MT_PHONE_SHA256 |
| tv | MT_TV_P12_B64 | MT_TV_SHA256 |
| author | MT_AUTHOR_P12_B64 | MT_AUTHOR_SHA256 |
| distributor | MT_DISTRIBUTOR_P12_B64 | MT_DISTRIBUTOR_SHA256 |

Use four different RSA 3072 private keys, each with one self-signed certificate, standard single-line Base64 of the encrypted P12 and the same key/store password secret MT_P12_PASSWORD. Pins are SHA-256 of certificate DER, lowercase hex without separators. Record the public pins independently before first publication and compare on every subsequent release. Never paste private values into chat, commands, logs, git or artifacts.

## Choose exactly one setup

Preferred for recovery on an owner's trusted workstation with JDK, Python 3 and an already authorized GitHub CLI. Use a random alphanumeric password of at least 24 characters from a password manager. Keep the encrypted backup outside git on an owner-controlled encrypted volume. Run these commands from the reviewed checkout with a new private directory path.

    python3 -I ci/owner-keys.py create /absolute/private/new-directory
    python3 -I ci/owner-keys.py upload /absolute/private/new-directory

Alternatively, Actions-only initialization has **no exportable backup**. Losing the environment or its secrets can permanently prevent updates. Get owner approval for that risk. Create movietime-bootstrap with required review and main-only deployment as above. After reviewing the merged main SHA, create a shortest-lived fine-grained PAT restricted to iamloghin/movietime with Environments read/write and implicit Metadata read only. Repository Secrets permission alone cannot write environment secrets. Environments write can change environment protections across this repository. Restrict exposure to the single reviewed run. Store it only as MT_BOOTSTRAP_TOKEN in movietime-bootstrap. Manually dispatch MovieTime one-time signing setup on main as iamloghin with CREATE-ONCE and review the SHA before approval. The workflow refuses reruns and existing MT_ signing state. It creates keys in a temporary directory and sends secrets via GitHub CLI stdin. Immediately revoke the PAT and delete MT_BOOTSTRAP_TOKEN and the bootstrap environment after success or failure. Check all five secret names and four public pins in movietime-signing. If interrupted, stop and review partial state with the owner. Never reset a published identity or rerun blindly.

## Each release

Dispatch MovieTime persistent signing on reviewed main. Check the commit and approve preflight. Verify all four printed public fingerprints against the owner record. Inspect unsigned build results and approve the isolated signing job for that same SHA. No permanent credentials enter the package jobs. Download only movietime-signed-<SHA>, check sha256sum -c SHA256SUMS, APK apksigner verify --print-certs results, Tizen XML certificate fingerprints and versions, then test on devices. Publish the four packages and SHA256SUMS against that exact SHA only after verification. This workflow never publishes automatically.

Android uses release APKs. New certificates can block upgrades from old installations. Preserve existing installs and back up data. Tizen uses developer XML signatures and cannot guarantee Samsung retail TV installation or replace a Samsung-issued DUID profile. webOS uses ares-package without a local signing key. Optional native libraries for torrent playback, downloading, preview and conversion may be absent. Validate capabilities on each target before advertising support.
