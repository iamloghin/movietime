# MovieTime

MovieTime is a private fork of Stremio Origin for Android Phone, Android TV, Samsung Tizen, and LG webOS, with a self-hosted sync backend.

## Install MovieTime

Read [installation and migration](docs/INSTALL.md) before updating. Download the file for your device from the [latest MovieTime release](https://github.com/iamloghin/movietime/releases/latest).

## Platforms

| Folder | Platform | Package ID |
| --- | --- | --- |
| [android-phone/](android-phone/) | Android Phone | `app.movietime.phone` |
| [android-tv/](android-tv/) | Android TV | `app.movietime.tv` |
| [tizen/](tizen/) | Samsung Tizen | `MovTime01.MovieTime` |
| [webos/](webos/) | LG webOS | `tv.movietime.app` |
| [backend/](backend/) | Sync backend and admin dashboard | — |

## Folder map

```
backend/        Next.js sync backend and admin dashboard
android-phone/  Android Phone app
android-tv/     Android TV app
tizen/          Samsung TV app
webos/          LG TV app
```

## Build

- Backend: see [backend/README.md](backend/README.md)
- Android Phone: see [android-phone/README.md](android-phone/README.md)
- Android TV: see [android-tv/README.md](android-tv/README.md)
- Samsung Tizen: see [tizen/README.md](tizen/README.md)
- LG webOS: see [webos/README.md](webos/README.md)

## License

The TV and Android apps are licensed under GPL-3.0. See each app folder's `LICENSE` file.
