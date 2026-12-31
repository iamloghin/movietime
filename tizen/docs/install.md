# Install MovieTime on a Samsung TV

Read [Installation and migration](../../docs/INSTALL.md) before updating. Download `movietime-tizen.tpk` from the [latest MovieTime release](https://github.com/iamloghin/movietime/releases/latest). Use a computer on the same network as the TV. See [Compatibility](compatibility.md).

## Check the certificates first

Some Samsung TVs require a Samsung distributor certificate that includes the target TV’s device unique ID (DUID). The published developer-signed TPK may be rejected. Ask your administrator about a compatible package for that TV. An update also needs the matching author certificate. If you see “Author certificate not match” or another installation error, stop and preserve the working installation. Do not uninstall it or clear its data.

## Install with Tizen Studio

1. Note your computer’s local IP address. On the TV, open **Apps** and enter **12345** with the remote.
2. Enable **Developer Mode**, enter the computer’s IP address and restart the TV.
3. In Tizen Studio’s **Device Manager**, add the TV by its IP address in **Remote Device Manager**. Connect to the TV and choose **Permit to install applications** if required.
4. With the TV connected, use the Tizen CLI from the download directory. Run `tizen install -n movietime-tizen.tpk -t TV_NAME`, replacing `TV_NAME` with the connected target name.
5. Open **MovieTime** from Apps. Enter the **Profile ID** supplied by your administrator and choose **Connect**.
