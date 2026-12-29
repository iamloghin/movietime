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
