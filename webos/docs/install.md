# Install MovieTime on an LG TV

Read [Installation and migration](../../docs/INSTALL.md) before updating. Download `movietime-webos.ipk` from the [latest MovieTime release](https://github.com/iamloghin/movietime/releases/latest). Use a computer on the same network as the TV. The app ID is `tv.movietime.app`.

## Developer Mode

1. **On the TV, open the LG Content Store**, search for **Developer Mode**, and install it.
2. **Open Developer Mode** and sign in with an LG developer account. It is free: you can make one on the [webOS TV developer site](https://webostv.developer.lge.com/).
3. **Turn Dev Mode Status on.** The TV restarts. Open Developer Mode again and **turn Key Server on**. It now shows the TV's **IP address** and a **passphrase**. Keep this screen open.
4. **On the computer, install [Device Manager for webOS](https://github.com/webosbrew/dev-manager-desktop/releases)** and open it.
5. **Add the TV:** choose **Add Device**, type the TV's IP address and the passphrase.
6. **Install the file:** choose the `.ipk` you downloaded and install it.
7. Open **MovieTime**, enter your administrator-provided **Profile ID** and choose **Connect**.

Check the remaining session time in **Developer Mode** and select **Extend** before it expires. Expiry can remove apps installed this way. For manual updates, use the newer IPK from the same release page.
