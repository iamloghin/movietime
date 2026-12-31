# Install or update MovieTime

Open the [latest MovieTime release](https://github.com/iamloghin/movietime/releases/latest), expand **Assets** and choose the file for your device. The source archives are for developers. Follow the linked guide for your platform.

| Installation guide | File |
| --- | --- |
| [Android Phone](../android-phone/docs/install.md) | `movietime-android.apk` |
| [Android TV](../android-tv/docs/install.md) | `movietime-androidtv.apk` |
| [Samsung Tizen](../tizen/docs/install.md) | `movietime-tizen.tpk` |
| [LG webOS](../webos/docs/install.md) | `movietime-webos.ipk` |

## Before updating

- Keep your MovieTime profile ID private and available. Check that you can reconnect through your administrator. Record important settings and back up any accessible local files. Profile sync may omit device data. Backup and restoration of local settings, downloads and other device state are not guaranteed.
- MovieTime switched to persistent Android and Tizen signing certificates in v2026.12.30-1. Earlier builds may use different certificates. If an update is rejected, stop and keep your working installation. Do not uninstall it or clear its data to force an update.
- Automatic in-app updating is unverified. Check the release notes and use the platform guide for manual updates. To check a download, compare its SHA-256 digest with the entry in `SHA256SUMS` from the same release.
