# Rebuilding MovieTime without a persistent build server

Run **MovieTime native test builds** in Actions after installation on the default branch. Each platform gets a disposable Ubuntu runner. The workflow uploads individual ZIP archives for seven days. Extract the package before testing. These archives are for testing only.

- Android TV and phone use temporary Android debug signatures and include ARM64 and ARMv7 libraries. The phone package is universal.
- Samsung uses the repository's developer signer on a clean runner. A TV may require Samsung-issued certificates for its device. Check acceptance on hardware before distributing.
- LG uses the webOS native SDK and ares-package. Test with Developer Mode enabled on a spare device.

Do not uninstall a working app to try these builds. A different signing identity may require removal and local data loss. Confirm profile recovery and back up local settings first. These tests deliberately use no private API keys. Optional torrents, downloads, conversion and seek preview libraries are outside this baseline. Test basic navigation, ratings and playback separately from those features.

## Android signing

Use a trusted workstation with a JDK, OpenSSL and an authenticated GitHub CLI that can manage Actions secrets for iamloghin/movietime. Review the script before running it.

1. Run `bash release/android-keys.sh generate` once. The keys and passwords stay in `~/.movietime-signing` outside the repository. Never paste them into messages or attach them to a workflow.
2. Save an encrypted offline backup of the entire directory and verify it is readable. Losing these files could force another reinstall.
3. Run `bash release/android-keys.sh upload` from the same account. Existing secret names stop the upload. If the upload is interrupted, preserve the original keys and reconcile the repository secret names before retrying.
4. Once the workflow is on main, manually run **MovieTime Android signed candidates** on main. The signing jobs accept only the two unsigned APKs built by that run and use fresh runners. Verify both signing certificate fingerprints against your backed-up keystores.

## Before publishing

These workflows do not create tags or publish releases. Check app versions and the embedded release tag in all four clients, restore required feature libraries and service configuration, and verify install and update behavior on real hardware. Retain the Samsung author identity and obtain the appropriate distributor certificate for the intended devices. Do not distribute temporary signing material or a test APK as a production update. Keep GPL notices and source availability with every distribution.
