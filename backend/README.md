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
- GET /api/v1/profiles/:userProfileId/secrets — lists whether each provider key is saved, with only a masked suffix.
- PUT /api/v1/profiles/:userProfileId/secrets/:provider with a JSON value — saves or rotates a key. DELETE on the same path removes it. Providers: mdblist, refract, trakt, tmdb, rpdb. Equivalent admin routes are under /api/admin/profiles/:userProfileId/secrets.
- PATCH /api/v1/profiles/:userProfileId with rating_sources — sets the ordered rating sources shown for the profile.

## Refract auto-sync

Each profile can save its own Refract personal key (`refract` secret). When a key is saved, watch progress synced by the apps is pushed to that profile's Refract account in the background (after the response):

- completed movie: `POST /v1/history/movies` with a deterministic `Idempotency-Key` (sha256 of profile, IMDb id, watched time rounded to the minute);
- completed episode: `PUT /v1/history/episodes/{show}/{season}/{number}`;
- partial progress: `PUT /v1/progress/...` in seconds, at most once per 2 minutes per title, plus when the same position is reported again (pause/stop).

IMDb to Refract id mappings are cached in the database. `refract_sync_enabled` (profile flag, default on when a Refract key is saved) can be changed with `PATCH /api/v1/profiles/:userProfileId` or in the Admin Panel.

- `GET /api/v1/profiles/:userProfileId/refract` — sync flag and status (last success, last error code, counts).
- `GET /api/admin/profiles/:userProfileId/refract` — same, for the Admin Panel.
- `POST /api/admin/profiles/:userProfileId/refract` — one-time backfill of completed movies/episodes with their original dates. Idempotent: reads Refract history first and skips titles already there. Body `{ "dry_run": true }` previews without writing. Series marked watched without a season/episode are reported as unresolved.
