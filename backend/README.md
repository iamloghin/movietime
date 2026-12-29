# MovieTime Sync Backend & Admin Panel

Public client sync API (`/api/v1/*`) keyed by `userProfileId`, plus a password-protected Admin Panel.

## Storage

- On Vercel, when `BLOB_READ_WRITE_TOKEN` is set, the database is one JSON document `movietime-db.json` in a private Vercel Blob store.
- Locally, without that token, the database is `/tmp/movietime-db.json`.
- `schema.sql` and `docker-compose.yml` describe the same tables for PostgreSQL or SQLite. Export a SQL dump from the Admin Panel to move the data.

## Environment

- `MOVIETIME_ADMIN_PASSWORD` — admin password. Never commit it.
- `BLOB_READ_WRITE_TOKEN` — injected by the Vercel Blob store connection.

## Client API

- `GET /api/v1/health`
- `GET /api/v1/profiles/:userProfileId/bootstrap`
- `PUT /api/v1/profiles/:userProfileId/settings`
- `GET /api/v1/profiles/:userProfileId/history`
- `POST /api/v1/profiles/:userProfileId/history/sync`
- `GET /api/v1/profiles/:userProfileId/plugins`
- `PUT /api/v1/profiles/:userProfileId/plugins`

Admin routes under `/api/admin/*` require the admin session cookie or `Authorization: Bearer <password>`.

## Ratings and profile secrets

SECRETS_ENC_KEY is a random 32-byte key, base64 or hex encoded, used to encrypt per-profile API keys with AES-256-GCM. Never commit it. Losing it makes stored secrets unreadable.

Provider API keys are stored per profile in profile_secrets. They are omitted from JSON and SQL exports; existing encrypted secrets are retained when importing a backup.

- GET /api/v1/ratings?ids=tt0111161,tt0903747 — up to 50 IMDb IDs. Requires a valid, active profile id in X-MovieTime-Profile or ?profile= (401 otherwise; checked before the CDN cache by middleware). The profile's MDBList key is used when saved. Without a key, uncached titles fall back to Cinemeta's IMDb rating. Ratings are cached and shared across profiles. Data via MDBList (https://mdblist.com).
- API keys are managed only by the admin, in the Admin Panel, which shows saved keys in masked form. All secret routes below require the admin session cookie or an admin bearer token; other requests get 401.
- GET /api/admin/profiles/:userProfileId/secrets — lists whether each provider key is saved, with only a masked suffix.
- PUT /api/admin/profiles/:userProfileId/secrets/:provider with a JSON value — saves or rotates a key. DELETE on the same path removes it. Providers: mdblist, refract, trakt, tmdb, tmdb_token, rpdb.
- The legacy paths /api/v1/profiles/:userProfileId/secrets and /api/v1/profiles/:userProfileId/secrets/:provider are aliases of the admin routes and require the same admin authentication. Apps do not call them.
- PATCH /api/v1/profiles/:userProfileId with rating_sources — sets the ordered rating sources shown for the profile.

## Refract auto-sync

Each profile can save its own Refract personal key (`refract` secret). When a key is saved, watch progress synced by the apps is pushed to that profile's Refract account in the background (after the response):

- completed movie: `POST /v1/history/movies` with a deterministic `Idempotency-Key` (sha256 of profile, IMDb id, watched time rounded to the minute);
- completed episode: `PUT /v1/history/episodes/{show}/{season}/{number}`;
- partial progress: `PUT /v1/progress/...` in seconds, at most once per 2 minutes per title, plus when the same position is reported again (pause/stop).

IMDb to Refract id mappings are cached in the database. `refract_sync_enabled` (profile flag, default on when a Refract key is saved) can be changed with `PATCH /api/v1/profiles/:userProfileId` or in the Admin Panel.

- `GET /api/v1/profiles/:userProfileId/refract` — sync flag and status (last success, last error code, counts).
- `GET /api/admin/profiles/:userProfileId/refract` — same, for the Admin Panel.
- `POST /api/admin/profiles/:userProfileId/refract` — one-time backfill of completed movies/episodes with their original dates. Idempotent: reads Refract history first and skips titles already there. Body `{ "dry_run": true }` previews without writing. A series marked completed/watched as a whole, with no specific season/episode, is synced to Refract as fully watched. The episode list comes from Cinemeta; every already-aired episode of regular seasons (season 0 specials excluded) is marked watched with the original date, skipping episodes Refract already has. The show's Refract library status is then set to completed, or to up_to_date if Refract does not accept completed for a continuing show. Large series syncs stop before the function time limit; unfinished live series continue automatically, and the Admin Panel repeats the backfill until it is finished (`pending` in the report).

## Metadata addon and reviews

- `GET /addon/:profileId/manifest.json` — Stremio-compatible metadata addon for an active profile.
- `GET /addon/:profileId/meta/:type/:imdbId.json` — Cinemeta metadata enriched with TMDB. Also available at `GET /addon/meta/:type/:imdbId.json` with the `X-MovieTime-Profile` header or `?profile=`.
- `GET /api/v1/reviews/:type/:imdbId` — TMDB reviews, Trakt rating distribution and top Trakt comments. Requires an active profile through `X-MovieTime-Profile` or `?profile=`.
- `GET /api/v1/person/:id` — person biography and acting, directing, writing and creator credits. The id is a TMDB person id or an IMDb person id (nm…). Requires an active profile through X-MovieTime-Profile or ?profile= and uses that profile's TMDB key. Cached for 24 hours.

`type` is `movie` or `series`. Each profile uses only its own encrypted secrets: `tmdb_token` (TMDB read access token), falling back to `tmdb` (TMDB API key), and `trakt` (Trakt Client ID). Without a TMDB key the addon returns the original Cinemeta data. Metadata is cached for 12 hours and reviews for 6 hours; partial responses are cached for 2 minutes.
