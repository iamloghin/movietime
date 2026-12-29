import test, { after, before, beforeEach, mock } from "node:test";
import assert from "node:assert/strict";
import { mkdtemp, readFile, rm, writeFile } from "node:fs/promises";
import { randomBytes } from "node:crypto";
import os from "node:os";
import path from "node:path";

const dir = await mkdtemp(path.join(os.tmpdir(), "movietime-person-test-"));
process.env.MOVIETIME_DB_FILE = path.join(dir, "db.json");
process.env.SECRETS_ENC_KEY = randomBytes(32).toString("base64");
delete process.env.BLOB_READ_WRITE_TOKEN;

const personRoute = await import("../app/api/v1/person/[tmdbPersonId]/route.ts");
const metaRoute = await import("../app/addon/[profileId]/meta/[type]/[id]/route.ts");
const { updateDb } = await import("../lib/db.ts");
const { encryptSecret } = await import("../lib/profile-secrets.ts");
const { resetMetadataMemory } = await import("../lib/metadata.ts");

const HOUR = 3600_000;
const TOKEN = "eyJ.person-token.signature";
const OTHER = "other-profile-tmdb-key";
const cacheFile = process.env.MOVIETIME_DB_FILE! + ".metadata-cache.json";
const originalFetch = globalThis.fetch;

type Call = { url: URL; headers: Headers; method: string };
let calls: Call[] = [];
let many = false;
let romanian = true;
let failPerson = false;
let active = 0;
let maxActive = 0;

const movie = (id: number, popularity: number, date: string, extra: Record<string, unknown> = {}) => ({
  id, media_type: "movie", title: "Movie " + id, release_date: date, popularity, poster_path: "/m" + id + ".jpg", ...extra,
});
const tv = (id: number, popularity: number, date: string, extra: Record<string, unknown> = {}) => ({
  id, media_type: "tv", name: "Series " + id, first_air_date: date, popularity, poster_path: "/t" + id + ".jpg", ...extra,
});

globalThis.fetch = (async (input: string | URL | Request, init?: RequestInit) => {
  const url = new URL(typeof input === "string" || input instanceof URL ? input : input.url);
  const headers = new Headers(init?.headers);
  calls.push({ url, headers, method: init?.method ?? "GET" });

  if (url.hostname === "v3-cinemeta.strem.io") {
    const m = url.pathname.match(/\/meta\/(movie|series)\//)!;
    return Response.json({ meta: {
      id: "tt1000001", type: m[1], name: "Title", description: "A".repeat(100),
      imdbRating: "7", background: "https://example.com/bg.jpg",
      app_extras: { custom: "keep", cast: [{ name: "Actor", original: "preserved" }] },
    } });
  }
  if (url.hostname === "images.metahub.space") {
    return new Response(null, { status: url.pathname.includes("tt0000004") ? 404 : 200 });
  }
  if (url.hostname !== "api.themoviedb.org") throw new Error("Unexpected fetch: " + url.hostname);
  const p = url.pathname.replace("/3", "");

  if (p === "/find/tt1000001") return Response.json({ movie_results: [{ id: 43 }], tv_results: [{ id: 42 }] });
  if (p === "/find/nm0000100") {
    assert.equal(url.searchParams.get("external_source"), "imdb_id");
    return Response.json({ person_results: [{ id: 100 }] });
  }
  if (p.startsWith("/find/nm")) return Response.json({ person_results: [] });

  const ext = /^\/(person|movie|tv)\/(\d+)\/external_ids$/.exec(p);
  if (ext) {
    active++;
    maxActive = Math.max(maxActive, active);
    await new Promise((r) => setTimeout(r, 1));
    active--;
    const id = Number(ext[2]);
    if (ext[1] === "person") {
      if (id === 2) return Response.json({ id, imdb_id: null });
      return Response.json({ id, imdb_id: "nm" + String(id).padStart(7, "0") });
    }
    if (ext[1] === "movie" && id === 1) return Response.json({ id, imdb_id: null });
    if (ext[1] === "tv") return Response.json({ id, imdb_id: "tt1" + String(id).padStart(6, "0") });
    return Response.json({ id, imdb_id: "tt" + String(id).padStart(7, "0") });
  }

  if (p === "/tv/42") {
    return Response.json({
      id: 42, first_air_date: "2000-01-01",
      created_by: [{ id: 10, name: "Creator Person", profile_path: "/creator.jpg" }],
      aggregate_credits: {
        cast: [
          { id: 1, name: "Actor", order: 0, profile_path: "/actor.jpg", roles: [{ character: "Hero" }] },
          { id: 2, name: "Unknown Actor", order: 1, profile_path: null, roles: [{ character: "Extra" }] },
        ],
        crew: [
          { id: 20, name: "Director Person", department: "Directing", total_episode_count: 3, profile_path: "/dir.jpg", jobs: [{ job: "Director" }] },
          { id: 30, name: "Writer Person", department: "Writing", total_episode_count: 2, profile_path: "/writer.jpg", jobs: [{ job: "Screenplay" }] },
        ],
      },
      credits: { cast: [], crew: [] },
      images: { logos: [] },
    });
  }
  if (p === "/movie/43") {
    return Response.json({
      id: 43, release_date: "2000-01-01",
      credits: {
        cast: [{ id: 1, name: "Actor", order: 0, character: "Lead", profile_path: "/actor.jpg" }],
        crew: [
          { id: 20, name: "Director Person", job: "Director", profile_path: "/dir.jpg" },
          { id: 30, name: "Writer Person", job: "Writer", profile_path: "/writer.jpg" },
          { id: 30, name: "Writer Person", job: "Story", profile_path: "/writer.jpg" },
        ],
      },
      images: { logos: [] },
    });
  }

  if (p === "/person/404") return Response.json({}, { status: 404 });
  if (p === "/person/100" || p === "/person/101") {
    if (failPerson) throw new Error("upstream failed with " + TOKEN);
    const id = Number(p.split("/")[2]);
    const cast = many
      ? Array.from({ length: 80 }, (_, i) => movie(i + 1, 100 - i, "2020-01-01", { character: "Role" }))
      : [
          movie(2, 10, "2010-01-01", { character: "Older" }),
          tv(2, 20, "2018-01-01", { character: "TV role" }),
          movie(1, 100, "2021-01-01", { character: "No IMDb" }),
          movie(2, 10, "2010-01-01", { character: "Older twin" }),
          movie(4, 10, "2020-01-01", { character: "Newer" }),
        ];
    return Response.json({
      id, name: "Person " + id, profile_path: "/person.jpg",
      biography: romanian ? "Biografie în română." : "",
      birthday: "1980-01-02", deathday: null, place_of_birth: "Iași", known_for_department: "Directing",
      external_ids: { imdb_id: "nm0000" + id },
      translations: { translations: [{ iso_639_1: "en", iso_3166_1: "US", data: { biography: "English biography." } }] },
      combined_credits: {
        cast,
        crew: [
          tv(2, 20, "2018-01-01", { job: "Director", department: "Directing" }),
          tv(2, 20, "2018-01-01", { job: "Director", department: "Directing" }),
          tv(2, 20, "2018-01-01", { job: "Creator", department: "Writing" }),
          movie(2, 10, "2010-01-01", { job: "Writer", department: "Writing" }),
          movie(2, 10, "2010-01-01", { job: "Screenplay", department: "Writing" }),
          movie(5, 50, "2000-01-01", { job: "Producer", department: "Production" }),
        ],
      },
    });
  }
  throw new Error("Unexpected TMDB path: " + p);
}) as typeof fetch;

before(async () => {
  const at = new Date().toISOString();
  await writeFile(process.env.MOVIETIME_DB_FILE!, JSON.stringify({
    version: 1,
    profiles: [
      { user_profile_id: "DEMO01", display_name: "One", is_active: true, created_at: at, updated_at: at },
      { user_profile_id: "DEMO02", display_name: "Two", is_active: true, created_at: at, updated_at: at },
      { user_profile_id: "DEMO03", display_name: "Three", is_active: true, created_at: at, updated_at: at },
      { user_profile_id: "DISABLED", display_name: "Off", is_active: false, created_at: at, updated_at: at },
    ],
    settings: [], plugins: [], history: [], missing_subtitle_events: [],
  }));
});

beforeEach(async () => {
  mock.timers.reset();
  resetMetadataMemory();
  await rm(cacheFile, { force: true });
  calls = [];
  many = false;
  romanian = true;
  failPerson = false;
  active = 0;
  maxActive = 0;
  await updateDb((db) => {
    db.profile_secrets = [
      encryptSecret("DEMO01", "tmdb_token", TOKEN),
      encryptSecret("DEMO02", "tmdb", OTHER),
    ];
  });
});

after(async () => {
  globalThis.fetch = originalFetch;
  await rm(dir, { recursive: true, force: true });
});

async function person(id = "100", profile: string | null = "DEMO01", query = "") {
  const headers: Record<string, string> = {};
  if (profile !== null) headers["X-MovieTime-Profile"] = profile;
  const res = await personRoute.GET(new Request("http://localhost/api/v1/person/" + id + query, { headers }), {
    params: Promise.resolve({ tmdbPersonId: id }),
  });
  return { status: res.status, data: await res.json() as any };
}

async function meta(type = "series") {
  const res = await metaRoute.GET(new Request("http://localhost/addon"), {
    params: Promise.resolve({ profileId: "DEMO01", type, id: "tt1000001.json" }),
  });
  assert.equal(res.status, 200);
  return (await res.json() as any).meta;
}

test("adds person ids to series cast, directors, writers and creators", async () => {
  // The fixture uses moviedb_id only after the find lookup; verify the enriched result.
  const m = await meta();
  const e = m.app_extras;
  assert.equal(e.custom, "keep");
  assert.deepEqual(m.cast, ["Actor", "Unknown Actor"]);
  assert.deepEqual(m.director, ["Director Person"]);
  assert.deepEqual(m.writer, ["Creator Person", "Writer Person"]);
  assert.deepEqual(e.cast, [
    { name: "Actor", character: "Hero", photo: "https://image.tmdb.org/t/p/w185/actor.jpg", original: "preserved", tmdb_id: 1, imdb_id: "nm0000001" },
    { name: "Unknown Actor", character: "Extra", photo: null, tmdb_id: 2 },
  ]);
  assert.deepEqual(e.directors, [
    { name: "Director Person", tmdb_id: 20, imdb_id: "nm0000020", photo: "https://image.tmdb.org/t/p/w185/dir.jpg", job: "Director" },
  ]);
  assert.deepEqual(e.creators, [
    { name: "Creator Person", tmdb_id: 10, imdb_id: "nm0000010", photo: "https://image.tmdb.org/t/p/w185/creator.jpg", job: "Creator" },
  ]);
  assert.deepEqual(e.writers, [
    { name: "Creator Person", tmdb_id: 10, imdb_id: "nm0000010", photo: null, job: "Creator" },
    { name: "Writer Person", tmdb_id: 30, imdb_id: "nm0000030", photo: "https://image.tmdb.org/t/p/w185/writer.jpg", job: "Screenplay" },
  ]);

  const personLookups = () => calls.filter((c) => /^\/3\/person\/\d+\/external_ids$/.test(c.url.pathname)).length;
  assert.equal(personLookups(), 5);
  const f = await meta("movie");
  assert.equal(personLookups(), 5, "person mappings persist across titles");
  assert.equal(f.app_extras.cast[0].tmdb_id, 1);
  assert.equal(f.app_extras.writers.length, 1);
  assert.equal(f.app_extras.writers[0].imdb_id, "nm0000030");
  assert.equal(f.app_extras.writers[0].job, "Writer / Story");
  assert.equal(f.app_extras.creators, undefined);
});

test("requires an active profile and uses only that profile's TMDB key", async () => {
  assert.equal((await person("100", null)).status, 401);
  assert.equal((await person("100", "DISABLED")).status, 401);
  assert.equal((await person("100", "MISSING")).status, 401);
  assert.equal(calls.length, 0);
  assert.equal((await person("100", "DEMO03")).status, 409);
  assert.equal(calls.length, 0);
  assert.equal((await person("abc")).status, 400);
  assert.equal((await person("0")).status, 400);

  assert.equal((await person("100")).status, 200);
  for (const c of calls.filter((x) => x.url.hostname === "api.themoviedb.org")) {
    assert.equal(c.headers.get("authorization"), "Bearer " + TOKEN);
  }
  calls = [];
  assert.equal((await person("100", null, "?profile=DEMO02")).status, 200);
  const other = calls.filter((x) => x.url.hostname === "api.themoviedb.org");
  assert.ok(other.length > 0);
  for (const c of other) assert.equal(c.url.searchParams.get("api_key"), OTHER);
  assert.equal((await person("100", null)).status, 401);

  const saved = await readFile(cacheFile, "utf8");
  assert.equal(saved.includes(TOKEN), false);
  assert.equal(saved.includes(OTHER), false);
});

test("returns biography and sorted, deduplicated credits with IMDb ids", async () => {
  const { status, data } = await person();
  assert.equal(status, 200);
  const { credits, ...details } = data;
  assert.deepEqual(details, {
    id: 100, imdb_id: "nm0000100", name: "Person 100",
    photo: "https://image.tmdb.org/t/p/w342/person.jpg",
    biography: "Biografie în română.", birthday: "1980-01-02", deathday: null,
    place_of_birth: "Iași", known_for_department: "Directing",
  });
  assert.deepEqual(credits.acting, [
    { imdb_id: "tt1000002", type: "series", name: "Series 2", year: 2018, poster: "https://images.metahub.space/poster/small/tt1000002/img", character: "TV role", popularity: 20 },
    { imdb_id: "tt0000004", type: "movie", name: "Movie 4", year: 2020, poster: "https://image.tmdb.org/t/p/w342/m4.jpg", character: "Newer", popularity: 10 },
    { imdb_id: "tt0000002", type: "movie", name: "Movie 2", year: 2010, poster: "https://images.metahub.space/poster/small/tt0000002/img", character: "Older / Older twin", popularity: 10 },
  ]);
  assert.equal(credits.directing.length, 1);
  assert.equal(credits.directing[0].job, "Director");
  assert.deepEqual(credits.writing.map((c: any) => [c.name, c.job]), [["Series 2", "Creator"], ["Movie 2", "Writer / Screenplay"]]);
  assert.deepEqual(credits.creator.map((c: any) => [c.name, c.job]), [["Series 2", "Creator"]]);

  const external = calls.map((c) => c.url.pathname).filter((p) => p.endsWith("/external_ids"));
  assert.deepEqual(external.sort(), [
    "/3/movie/1/external_ids", "/3/movie/2/external_ids", "/3/movie/4/external_ids", "/3/tv/2/external_ids",
  ]);
  const detailsCall = calls.find((c) => c.url.pathname === "/3/person/100")!;
  assert.equal(detailsCall.url.searchParams.get("language"), "ro-RO");
  assert.match(detailsCall.url.searchParams.get("append_to_response") ?? "", /combined_credits/);
});

test("resolves IMDb person ids and falls back to the English biography", async () => {
  romanian = false;
  const r = await person("nm0000100");
  assert.equal(r.status, 200);
  assert.equal(r.data.id, 100);
  assert.equal(r.data.biography, "English biography.");
  assert.equal((await person("nm9999999")).status, 404);
  assert.equal((await person("404")).status, 404);
  failPerson = true;
  const failed = await person("101");
  assert.equal(failed.status, 502);
  assert.equal(JSON.stringify(failed.data).includes(TOKEN), false);
});

test("caches person pages for 24 hours and reuses title mappings across people", async () => {
  const start = Date.now();
  mock.timers.enable({ apis: ["Date"], now: start });
  const first = await person();
  const count = calls.length;
  resetMetadataMemory();
  assert.deepEqual((await person()).data, first.data);
  assert.equal(calls.length, count);

  await person("101");
  assert.equal(calls.slice(count).filter((c) => c.url.pathname.endsWith("/external_ids")).length, 0);

  mock.timers.setTime(start + 24 * HOUR - 1000);
  let before = calls.length;
  await person();
  assert.equal(calls.length, before);

  mock.timers.setTime(start + 24 * HOUR + 1000);
  before = calls.length;
  await person();
  assert.ok(calls.length > before);
});

test("caps each section at 60 and limits concurrent lookups", async () => {
  many = true;
  const { status, data } = await person();
  assert.equal(status, 200);
  assert.equal(data.credits.acting.length, 60);
  assert.equal(data.credits.acting[0].name, "Movie 2");
  assert.equal(data.credits.acting[59].name, "Movie 61");
  for (const c of data.credits.acting) assert.match(c.imdb_id, /^tt\d+$/);
  assert.ok(maxActive > 1 && maxActive <= 24, "max concurrency " + maxActive);
});
