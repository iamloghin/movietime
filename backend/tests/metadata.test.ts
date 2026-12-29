import test, { after, before, beforeEach, mock } from "node:test";
import assert from "node:assert/strict";
import { mkdtemp, readFile, rm, writeFile } from "node:fs/promises";
import { randomBytes } from "node:crypto";
import os from "node:os";
import path from "node:path";

const dir = await mkdtemp(path.join(os.tmpdir(), "movietime-metadata-test-"));
process.env.MOVIETIME_DB_FILE = path.join(dir, "db.json");
process.env.SECRETS_ENC_KEY = randomBytes(32).toString("base64");
delete process.env.BLOB_READ_WRITE_TOKEN;

const manifest = await import("../app/addon/[profileId]/manifest.json/route.ts");
const metaRoute = await import("../app/addon/[profileId]/meta/[type]/[id]/route.ts");
const plainRoute = await import("../app/addon/meta/[type]/[id]/route.ts");
const reviewsRoute = await import("../app/api/v1/reviews/[type]/[imdbId]/route.ts");
const { updateDb } = await import("../lib/db.ts");
const { encryptSecret } = await import("../lib/profile-secrets.ts");
const { resetMetadataMemory } = await import("../lib/metadata.ts");
const { resetRatingsMemory } = await import("../lib/ratings.ts");

const HOUR = 3600_000;
const cacheFile = process.env.MOVIETIME_DB_FILE! + ".metadata-cache.json";
const ratingsFile = process.env.MOVIETIME_DB_FILE! + ".ratings-cache.json";
const TOKEN = "eyJ.fake-token.signature";
const KEY = "fake-tmdb-v3-key";
const TRAKT = "fake-trakt-client";

type Call = { url: URL; headers: Headers };
let calls: Call[] = [];
let base: any;
let romanian = true;
let failTmdb = false;
let failTrakt = false;
const originalFetch = globalThis.fetch;

function initial() {
  return {
    meta: {
      id: "tt1000001", type: "series", name: "Example", description: "Plot unknown.",
      cast: ["Old Actor"], background: "https://example.com/old.jpg", moviedb_id: 42,
      imdbRating: "",
      videos: [
        { id: "tt1000001:1:1", season: 1, episode: 1, name: "TBA", overview: "", thumbnail: "" },
        { id: "tt1000001:1:2", season: 1, episode: 2, name: "Existing", overview: "Existing overview", thumbnail: "https://example.com/e2.jpg" },
      ],
    },
  };
}

globalThis.fetch = (async (input: string | URL | Request, init?: RequestInit) => {
  const url = new URL(typeof input === "string" || input instanceof URL ? input : input.url);
  const headers = new Headers(init?.headers);
  calls.push({ url, headers });
  const lang = url.searchParams.get("language");
  if (url.hostname === "v3-cinemeta.strem.io") return Response.json(base);
  if (url.hostname === "api.themoviedb.org") {
    if (failTmdb) throw new Error("failed " + url.toString());
    const p = url.pathname.replace("/3", "");
    if (p.startsWith("/find/")) return Response.json({ movie_results: [{ id: 43 }], tv_results: [{ id: 42 }] });
    if (p.endsWith("/reviews")) {
      return Response.json({ results: lang === "en-US" ? [{
        id: "r1", author: "Reviewer", content: "Good show", created_at: "2026-12-26T00:00:00Z",
        url: "https://www.themoviedb.org/review/r1", author_details: { rating: 9 },
      }] : [] });
    }
    if (p.includes("/season/")) {
      return Response.json({ episodes: [
        { episode_number: 1, name: lang === "ro-RO" ? "Episodul 1" : "Pilot", overview: lang === "ro-RO" ? "" : "First episode", still_path: "/e1.jpg" },
        { episode_number: 2, name: "Changed", overview: "Changed overview", still_path: "/changed.jpg" },
      ] });
    }
    return Response.json({
      id: 42, overview: lang === "ro-RO" ? (romanian ? "Descriere în română." : "") : "English description.",
      first_air_date: base.meta.fixtureDate ?? "2020-01-01",
      release_date: base.meta.fixtureDate ?? "2020-01-01",
      backdrop_path: "/backdrop.jpg",
      credits: { cast: [{ name: "Movie Actor", character: "Hero", profile_path: null, order: 0 }], crew: [{ name: "Director", job: "Director" }] },
      aggregate_credits: p.startsWith("/tv/") ? {
        cast: Array.from({ length: 20 }, (_, i) => ({ name: "Actor " + i, order: i, roles: [{ character: "Role " + i }], profile_path: "/a.jpg" })),
        crew: [{ name: "Writer", jobs: [{ job: "Writer" }] }],
      } : undefined,
      images: { logos: [
        { file_path: "/fr.png", iso_639_1: "fr", vote_average: 10 },
        { file_path: "/en.png", iso_639_1: "en", vote_average: 5 },
      ] },
    });
  }
  if (url.hostname === "api.trakt.tv") {
    if (failTrakt) return Response.json({}, { status: 503 });
    if (url.pathname.endsWith("/ratings")) return Response.json({ rating: 8.80544, votes: 1871, distribution: { "1": 46, "10": 1075 } });
    if (url.pathname.includes("/comments/")) return Response.json([{
      id: 7, comment: "Spoiler comment", spoiler: true, likes: 5, user_rating: 8,
      created_at: "2026-12-25T10:00:00Z", user: { username: "viewer" },
    }]);
  }
  throw new Error("Unexpected fetch in test: " + url.hostname);
}) as typeof fetch;

before(async () => {
  const at = new Date().toISOString();
  await writeFile(process.env.MOVIETIME_DB_FILE!, JSON.stringify({
    version: 1,
    profiles: [
      { user_profile_id: "DEMO01", display_name: "One", is_active: true, created_at: at, updated_at: at },
      { user_profile_id: "DEMO02", display_name: "Two", is_active: true, created_at: at, updated_at: at },
      { user_profile_id: "DISABLED", display_name: "Off", is_active: false, created_at: at, updated_at: at },
    ],
    settings: [], plugins: [], history: [], missing_subtitle_events: [],
  }));
});

beforeEach(async () => {
  mock.timers.reset();
  resetMetadataMemory();
  resetRatingsMemory();
  await rm(cacheFile, { force: true });
  await rm(ratingsFile, { force: true });
  const now = Date.now();
  await writeFile(ratingsFile, JSON.stringify({ entries: {
    tt1000001: { item: { id: "tt1000001", ratings: [{ source: "imdb", value: 8.4, scale: 10 }], updated_at: new Date(now).toISOString() },
      expiresAt: now + 24 * HOUR, storedAt: now, degraded: false },
  }, quotas: {} }));
  calls = [];
  base = initial();
  romanian = true;
  failTmdb = false;
  failTrakt = false;
  await updateDb((db) => {
    db.profile_secrets = [
      encryptSecret("DEMO01", "tmdb", KEY),
      encryptSecret("DEMO01", "tmdb_token", TOKEN),
      encryptSecret("DEMO01", "trakt", TRAKT),
    ];
  });
});

after(async () => {
  globalThis.fetch = originalFetch;
  await rm(dir, { recursive: true, force: true });
});

async function meta(profile = "DEMO01", type = "series") {
  const res = await metaRoute.GET(new Request("http://localhost/addon"), {
    params: Promise.resolve({ profileId: profile, type, id: "tt1000001.json" }),
  });
  return { status: res.status, data: await res.json() as any };
}
async function reviews(query = "", headers: Record<string, string> = {}, type = "series") {
  const res = await reviewsRoute.GET(new Request("http://localhost/api/v1/reviews/x/y" + query, { headers }), {
    params: Promise.resolve({ type, imdbId: "tt1000001" }),
  });
  return { status: res.status, data: await res.json() as any };
}

test("serves a Stremio manifest for active profiles only", async () => {
  const get = (profileId: string) => manifest.GET(new Request("http://localhost/addon"), { params: Promise.resolve({ profileId }) });
  const res = await get("DEMO01");
  assert.equal(res.status, 200);
  assert.equal(res.headers.get("access-control-allow-origin"), "*");
  const data = await res.json();
  assert.deepEqual(data.resources, ["meta"]);
  assert.deepEqual(data.types, ["movie", "series"]);
  assert.equal((await get("DISABLED")).status, 404);
  assert.equal((await meta("MISSING")).status, 404);
});

test("enriches series with bearer token, full cast, episodes and stored rating", async () => {
  const { status, data } = await meta();
  assert.equal(status, 200);
  const m = data.meta;
  assert.equal(m.description, "Descriere în română.");
  assert.equal(m.cast.length, 20);
  assert.equal(m.app_extras.cast[0].character, "Role 0");
  assert.equal(m.logo, "https://image.tmdb.org/t/p/original/en.png");
  assert.equal(m.background, "https://example.com/old.jpg");
  assert.equal(m.imdbRating, "8.4");
  assert.deepEqual(m.videos[0], { id: "tt1000001:1:1", season: 1, episode: 1, name: "Pilot", overview: "First episode", thumbnail: "https://image.tmdb.org/t/p/w500/e1.jpg" });
  assert.deepEqual(m.videos[1], initial().meta.videos[1]);
  const tmdbCalls = calls.filter((c) => c.url.hostname === "api.themoviedb.org");
  assert.ok(tmdbCalls.length > 0);
  for (const c of tmdbCalls) {
    assert.equal(c.headers.get("authorization"), "Bearer " + TOKEN);
    assert.equal(c.url.searchParams.has("api_key"), false);
  }
  const saved = await readFile(cacheFile, "utf8");
  for (const secret of [TOKEN, KEY, TRAKT]) {
    assert.equal(saved.includes(secret), false);
    assert.equal(JSON.stringify(data).includes(secret), false);
  }
});

test("uses v3 key, English fallback and recent movie backdrop", async () => {
  await updateDb((db) => { db.profile_secrets = [encryptSecret("DEMO01", "tmdb", KEY)]; });
  romanian = false;
  base = { meta: { id: "tt1000001", type: "movie", name: "Film", description: "", background: "https://example.com/old.jpg", fixtureDate: new Date().toISOString() } };
  const { status, data } = await meta("DEMO01", "movie");
  assert.equal(status, 200);
  assert.equal(data.meta.description, "English description.");
  assert.deepEqual(data.meta.cast, ["Movie Actor"]);
  assert.equal(data.meta.background, "https://image.tmdb.org/t/p/w1280/backdrop.jpg");
  assert.deepEqual(data.meta.director, ["Director"]);
  assert.ok(calls.some((c) => c.url.searchParams.get("api_key") === KEY));
});

test("does not use another profile's keys and falls back to Cinemeta on TMDB failure", async () => {
  assert.deepEqual((await meta("DEMO02")).data, initial());
  assert.equal(calls.some((c) => c.url.hostname === "api.themoviedb.org"), false);
  const plain = await plainRoute.GET(new Request("http://localhost/addon"), { params: Promise.resolve({ type: "series", id: "tt1000001.json" }) });
  assert.deepEqual(await plain.json(), initial());
  failTmdb = true;
  const failed = await meta("DEMO01");
  assert.equal(failed.status, 200);
  assert.equal(failed.data.meta.description, "Plot unknown.");
  assert.equal(JSON.stringify(failed.data).includes(TOKEN), false);
});

test("caches metadata for 12 hours and restores it after a cold start", async () => {
  const start = Date.now();
  mock.timers.enable({ apis: ["Date"], now: start });
  await meta();
  const count = calls.length;
  resetMetadataMemory();
  await meta();
  assert.equal(calls.length, count);
  mock.timers.setTime(start + 12 * HOUR - 1000);
  await meta();
  assert.equal(calls.length, count);
  mock.timers.setTime(start + 12 * HOUR + 1000);
  await meta();
  assert.ok(calls.length > count);
});

test("returns TMDB reviews and Trakt histogram and comments to valid profiles", async () => {
  assert.equal((await reviews()).status, 401);
  assert.equal((await reviews("?profile=DISABLED")).status, 401);
  assert.equal((await reviews("?profile=MISSING")).status, 401);
  assert.equal(calls.length, 0);
  const start = Date.now();
  mock.timers.enable({ apis: ["Date"], now: start });
  const r = await reviews("", { "X-MovieTime-Profile": "DEMO01" });
  assert.equal(r.status, 200);
  assert.deepEqual(r.data.errors, {});
  assert.deepEqual(r.data.tmdb.reviews[0], {
    author: "Reviewer", rating: 9, content: "Good show", date: "2026-12-26T00:00:00Z", url: "https://www.themoviedb.org/review/r1",
  });
  assert.equal(r.data.trakt.ratings.rating, 8.8);
  assert.equal(r.data.trakt.ratings.distribution["10"], 1075);
  assert.equal(Object.keys(r.data.trakt.ratings.distribution).length, 10);
  assert.equal(r.data.trakt.comments[0].spoiler, true);
  for (const c of calls.filter((x) => x.url.hostname === "api.trakt.tv")) {
    assert.equal(c.headers.get("trakt-api-key"), TRAKT);
    assert.equal(c.headers.get("trakt-api-version"), "2");
  }
  assert.equal((await reviews()).status, 401);
  const count = calls.length;
  mock.timers.setTime(start + 6 * HOUR - 1000);
  assert.deepEqual((await reviews("?profile=DEMO01")).data, r.data);
  assert.equal(calls.length, count);
  mock.timers.setTime(start + 6 * HOUR + 1000);
  await reviews("?profile=DEMO01");
  assert.ok(calls.length > count);

  const other = await reviews("?profile=DEMO02");
  assert.equal(other.data.trakt.available, false);
  assert.equal(other.data.tmdb.available, false);

  const movie = await reviews("?profile=DEMO01", {}, "movie");
  assert.equal(movie.status, 200);
  assert.ok(calls.some((c) => c.url.pathname === "/movies/tt1000001/ratings"));
});

test("keeps TMDB reviews when Trakt fails", async () => {
  failTrakt = true;
  const r = await reviews("?profile=DEMO01");
  assert.equal(r.status, 200);
  assert.equal(r.data.tmdb.reviews.length, 1);
  assert.equal(r.data.errors.trakt_ratings, "TRAKT_HTTP_503");
});
