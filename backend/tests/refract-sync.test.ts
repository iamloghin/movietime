import test, { after, before, beforeEach } from "node:test";
import assert from "node:assert/strict";
import { mkdtemp, readFile, rm, writeFile } from "node:fs/promises";
import { randomBytes } from "node:crypto";
import os from "node:os";
import path from "node:path";

const dir = await mkdtemp(path.join(os.tmpdir(), "movietime-refract-test-"));
process.env.MOVIETIME_DB_FILE = path.join(dir, "db.json");
process.env.SECRETS_ENC_KEY = randomBytes(32).toString("base64");
process.env.MOVIETIME_ADMIN_PASSWORD = "fake-admin-password";
delete process.env.BLOB_READ_WRITE_TOKEN;

const FAKE_RFK = "rfk_fake_demo_key_0001";
const at = "2026-01-01T00:00:00.000Z";

const sync = await import("../app/api/v1/profiles/[userProfileId]/history/sync/route.ts");
const profileRoute = await import("../app/api/v1/profiles/[userProfileId]/route.ts");
const statusRoute = await import("../app/api/v1/profiles/[userProfileId]/refract/route.ts");
const adminRefract = await import("../app/api/admin/profiles/[userProfileId]/refract/route.ts");
const adminProfile = await import("../app/api/admin/profiles/[userProfileId]/route.ts");
const secretRoute = await import("../app/api/v1/profiles/[userProfileId]/secrets/[provider]/route.ts");
const { readDb, updateDb } = await import("../lib/db.ts");
const { parseHistoryItems, upsertHistory } = await import("../lib/mutate.ts");
const { encryptSecret } = await import("../lib/profile-secrets.ts");
const rs = await import("../lib/refract-sync.ts");

type Call = { method: string; path: string; query: URLSearchParams; body: any; idem: string | null; auth: string | null };
let calls: Call[] = [];
let refractMovies: any[] = [];
let refractEpisodes: any[] = [];
let failNext: { status: number; times: number; retryAfter?: string } | null = null;
let clock = Date.parse("2026-06-01T12:00:00Z");
const sleeps: number[] = [];

const catalog: Record<string, string> = {
  "movie:tt0000001": "rf-movie-1",
  "movie:tt0000002": "rf-movie-2",
  "show:tt1000001": "rf-show-1",
};

globalThis.fetch = (async (input: any, init?: RequestInit) => {
  const url = new URL(typeof input === "string" || input instanceof URL ? String(input) : input.url);
  if (url.hostname !== "getrefract.app") throw new Error("Unexpected fetch " + url.hostname);
  const headers = new Headers(init?.headers);
  const call: Call = {
    method: init?.method || "GET",
    path: url.pathname,
    query: url.searchParams,
    body: init?.body ? JSON.parse(String(init.body)) : null,
    idem: headers.get("idempotency-key"),
    auth: headers.get("authorization"),
  };
  calls.push(call);
  if (failNext && failNext.times > 0) {
    failNext.times--;
    return Response.json({ code: failNext.status === 429 ? "RATE_LIMITED" : "SERVER_ERROR" }, {
      status: failNext.status,
      headers: failNext.retryAfter ? { "Retry-After": failNext.retryAfter } : {},
    });
  }
  const search = url.pathname.match(/^\/v1\/search\/imdb\/(tt\d+)$/);
  if (search) {
    const id = catalog[url.searchParams.get("type") + ":" + search[1]];
    return Response.json({ data: id ? [{ type: url.searchParams.get("type"), ids: { refract: id, imdb: search[1] } }] : [] });
  }
  if (url.pathname === "/v1/history/movies" && call.method === "GET") return Response.json({ data: refractMovies, next_cursor: null, has_more: false });
  if (url.pathname === "/v1/history/episodes" && call.method === "GET") return Response.json({ data: refractEpisodes, next_cursor: null, has_more: false });
  if (url.pathname === "/v1/history/movies" && call.method === "POST") return Response.json({ result: "watched", play: {} }, { status: 201 });
  if (call.method === "PUT") return Response.json({}, { status: 200 });
  return Response.json({ code: "NOT_FOUND" }, { status: 404 });
}) as typeof fetch;

rs.setRefractDeps({ sleep: async (ms) => { sleeps.push(ms); }, now: () => clock });

const ctx = (id = "DEMO01") => ({ params: Promise.resolve({ userProfileId: id }) });
const writes = () => calls.filter((c) => c.method !== "GET");

async function postSync(items: unknown[], id = "DEMO01") {
  const res = await sync.POST(new Request("http://localhost/sync", {
    method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ items }),
  }), ctx(id));
  return res.status;
}

async function settle() {
  // The route schedules the sync with after(); outside a request scope it runs in the background.
  for (let i = 0; i < 50; i++) await new Promise((r) => setTimeout(r, 10));
}

async function syncAndRun(items: unknown[], id = "DEMO01") {
  const db = await readDb();
  const before = rs.snapshotHistory(db, id);
  await updateDb((current) => { upsertHistory(current, parseHistoryItems({ items }, id)); });
  await rs.runLiveSync(id, items.map((i: any) => i.item_id), before);
}

before(async () => {
  const base = { is_active: true, allow_user_plugin_edits: false, notes: "", created_at: at, updated_at: at, last_seen_at: null };
  await writeFile(process.env.MOVIETIME_DB_FILE!, JSON.stringify({
    version: 1,
    profiles: [
      { ...base, user_profile_id: "DEMO01", display_name: "Demo" },
      { ...base, user_profile_id: "DEMO02", display_name: "No key" },
    ],
    settings: [], plugins: [], history: [], missing_subtitle_events: [],
  }));
});

beforeEach(async () => {
  calls = [];
  refractMovies = [];
  refractEpisodes = [];
  failNext = null;
  sleeps.length = 0;
  clock += 10 * 60 * 1000;
  await updateDb((db) => {
    db.history = [];
    db.refract_sync = {};
    db.refract_id_map = {};
    for (const p of db.profiles) delete p.refract_sync_enabled;
    db.profile_secrets = [encryptSecret("DEMO01", "refract", FAKE_RFK)];
  });
});

after(async () => {
  await rm(dir, { recursive: true, force: true });
});

test("logs a completed movie with a deterministic Idempotency-Key and does not repeat it", async () => {
  await syncAndRun([{ item_id: "tt0000001", item_type: "movie", name: "One", watch_status: "completed", updated_at: "2026-05-01T10:15:42Z" }]);
  const posts = calls.filter((c) => c.method === "POST" && c.path === "/v1/history/movies");
  assert.equal(posts.length, 1);
  assert.equal(posts[0].auth, "Bearer " + FAKE_RFK);
  assert.deepEqual(posts[0].body, { movie_id: "rf-movie-1", watched_at: "2026-05-01T10:15:42.000Z" });
  assert.equal(posts[0].idem, rs.movieIdempotencyKey("DEMO01", "tt0000001", "2026-05-01T10:15:42Z"));
  assert.equal(rs.movieIdempotencyKey("demo01", "TT0000001", "2026-05-01T10:15:01Z"), posts[0].idem);
  assert.notEqual(rs.movieIdempotencyKey("DEMO01", "tt0000001", "2026-05-01T10:16:00Z"), posts[0].idem);
  assert.ok(calls.some((c) => c.path === "/v1/search/imdb/tt0000001" && c.query.get("type") === "movie"));

  calls = [];
  await syncAndRun([{ item_id: "tt0000001", item_type: "movie", name: "One", watch_status: "completed", updated_at: "2026-05-01T10:15:42Z" }]);
  assert.equal(writes().length, 0);

  const status = (await readDb()).refract_sync!.DEMO01.status;
  assert.equal(status.movies_logged, 1);
  assert.ok(status.last_success_at);
});

test("marks a completed episode with the show id, season and number", async () => {
  await syncAndRun([{ item_id: "tt1000001", item_type: "series", name: "Show", video_id: "tt1000001:2:3", watch_status: "completed", updated_at: "2026-05-02T20:00:00Z" }]);
  const puts = writes();
  assert.equal(puts.length, 1);
  assert.equal(puts[0].method, "PUT");
  assert.equal(puts[0].path, "/v1/history/episodes/rf-show-1/2/3");
  assert.deepEqual(puts[0].body, { watched_at: "2026-05-02T20:00:00.000Z" });
  assert.ok(calls.some((c) => c.path === "/v1/search/imdb/tt1000001" && c.query.get("type") === "show"));

  // Next episode of the same series row is synced too.
  calls = [];
  await syncAndRun([{ item_id: "tt1000001", item_type: "series", name: "Show", video_id: "tt1000001:2:4", watch_status: "completed", updated_at: "2026-05-02T21:00:00Z" }]);
  assert.deepEqual(writes().map((c) => c.path), ["/v1/history/episodes/rf-show-1/2/4"]);
  // Mapping is cached: no second search.
  assert.equal(calls.filter((c) => c.path.startsWith("/v1/search/")).length, 0);
});

test("sends partial progress in seconds, throttled to once per 2 minutes, plus on stop", async () => {
  await syncAndRun([{ item_id: "tt0000002", item_type: "movie", name: "Two", time_offset: 600000, duration: 6000000, updated_at: "2026-05-03T10:00:00Z" }]);
  let puts = writes();
  assert.equal(puts.length, 1);
  assert.equal(puts[0].path, "/v1/progress/movies/rf-movie-2");
  assert.deepEqual(puts[0].body, { position_seconds: 600, duration_seconds: 6000, state: "playing" });

  calls = [];
  clock += 30_000;
  await syncAndRun([{ item_id: "tt0000002", item_type: "movie", name: "Two", time_offset: 630000, duration: 6000000, updated_at: "2026-05-03T10:00:30Z" }]);
  assert.equal(writes().length, 0, "throttled");

  // Same position reported again = stop/pause: sent even inside the throttle window.
  clock += 10_000;
  await syncAndRun([{ item_id: "tt0000002", item_type: "movie", name: "Two", time_offset: 630000, duration: 6000000, updated_at: "2026-05-03T10:00:40Z" }]);
  puts = writes();
  assert.equal(puts.length, 1);
  assert.deepEqual(puts[0].body, { position_seconds: 630, duration_seconds: 6000, state: "paused" });

  calls = [];
  clock += 121_000;
  await syncAndRun([{ item_id: "tt0000002", item_type: "movie", name: "Two", time_offset: 800000, duration: 6000000, updated_at: "2026-05-03T10:03:00Z" }]);
  assert.equal(writes().length, 1);

  calls = [];
  clock += 121_000;
  await syncAndRun([{ item_id: "tt1000001", item_type: "series", video_id: "tt1000001:1:2", time_offset: 90000, duration: 3000000, updated_at: "2026-05-03T10:06:00Z" }]);
  assert.deepEqual(writes().map((c) => c.path), ["/v1/progress/episodes/rf-show-1/1/2"]);
});

test("does nothing without a Refract key or when sync is disabled", async () => {
  await syncAndRun([{ item_id: "tt0000001", item_type: "movie", watch_status: "completed" }], "DEMO02");
  assert.equal(calls.length, 0);

  const patch = await profileRoute.PATCH(new Request("http://localhost/p", {
    method: "PATCH", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ refract_sync_enabled: false }),
  }), ctx());
  assert.equal(patch.status, 200);
  assert.equal((await patch.json() as any).refract_sync_enabled, false);
  await syncAndRun([{ item_id: "tt0000001", item_type: "movie", watch_status: "completed" }]);
  assert.equal(calls.length, 0);

  const bad = await profileRoute.PATCH(new Request("http://localhost/p", {
    method: "PATCH", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ refract_sync_enabled: "yes" }),
  }), ctx());
  assert.equal(bad.status, 400);

  const admin = await adminProfile.PATCH(new Request("http://localhost/p", {
    method: "PATCH", headers: { "Content-Type": "application/json", Authorization: "Bearer fake-admin-password" }, body: JSON.stringify({ refractSyncEnabled: true }),
  }), ctx());
  assert.equal(admin.status, 200);
  const view = await (await statusRoute.GET(new Request("http://localhost/r"), ctx())).json() as any;
  assert.equal(view.refract_sync_enabled, true);
  assert.equal(view.refract_key_saved, true);
});

test("saving a Refract key enables sync by default", async () => {
  await updateDb((db) => { db.profile_secrets = []; });
  const res = await secretRoute.PUT(new Request("http://localhost/s", {
    method: "PUT", headers: { "Content-Type": "application/json", Authorization: "Bearer fake-admin-password" }, body: JSON.stringify({ value: FAKE_RFK }),
  }), { params: Promise.resolve({ userProfileId: "DEMO01", provider: "refract" }) });
  assert.equal(res.status, 200);
  const view = await (await profileRoute.GET(new Request("http://localhost/p"), ctx())).json() as any;
  assert.equal(view.refract_sync_enabled, true);
  assert.equal(view.refract_key_saved, true);
});

test("backs off on 429 using Retry-After and records errors without secrets", async () => {
  failNext = { status: 429, times: 1, retryAfter: "3" };
  await syncAndRun([{ item_id: "tt0000001", item_type: "movie", watch_status: "completed", updated_at: "2026-05-04T10:00:00Z" }]);
  assert.deepEqual(sleeps, [3000]);
  assert.equal(calls.filter((c) => c.path === "/v1/search/imdb/tt0000001").length, 2, "search retried after 429");
  assert.equal(calls.filter((c) => c.method === "POST").length, 1);

  failNext = { status: 503, times: 5 };
  await syncAndRun([{ item_id: "tt0000002", item_type: "movie", watch_status: "completed", updated_at: "2026-05-04T11:00:00Z" }]);
  const st = await (await adminRefract.GET(new Request("http://localhost/a", { headers: { Authorization: "Bearer fake-admin-password" } }), ctx())).json() as any;
  assert.equal(st.status.last_error_code, "SERVER_ERROR");
  assert.ok(st.status.failed >= 1);
  const stored = await readFile(process.env.MOVIETIME_DB_FILE!, "utf8");
  assert.equal(stored.includes(FAKE_RFK), false);
  assert.equal(JSON.stringify(st).includes(FAKE_RFK), false);
});

test("history sync route responds and triggers the sync in the background", async () => {
  assert.equal(await postSync([{ item_id: "tt0000001", item_type: "movie", watch_status: "completed", updated_at: "2026-05-05T10:00:00Z" }]), 200);
  await settle();
  assert.equal(calls.filter((c) => c.method === "POST" && c.path === "/v1/history/movies").length, 1);
});

test("backfill sends completed items with original dates, skips what Refract has, lists unresolved", async () => {
  await updateDb((db) => {
    const row = (o: Record<string, unknown>) => ({
      user_profile_id: "DEMO01", poster: "", video_id: null, time_offset: 0, duration: 0, watched: true, in_library: false,
      last_watched_at: null, updated_at: "2026-04-01T00:00:00Z", ...o,
    }) as any;
    db.history = [
      row({ item_id: "tt0000001", item_type: "movie", name: "One", updated_at: "2026-03-01T10:00:00Z" }),
      row({ item_id: "tt0000002", item_type: "movie", name: "Two", updated_at: "2026-03-02T10:00:00Z" }),
      row({ item_id: "tt1000001", item_type: "series", name: "Show", video_id: "tt1000001:1:5", season: 1, episode: 5 }),
      row({ item_id: "tt1000001x", item_type: "series", name: "Broken id" }),
      row({ item_id: "tt1000002", item_type: "series", name: "Whole show" }),
      row({ item_id: "tt0000009", item_type: "movie", name: "Unknown movie" }),
      row({ item_id: "tt0000003", item_type: "movie", name: "Not finished", watched: false, time_offset: 10, duration: 1000 }),
    ];
  });
  refractMovies = [{ id: "p1", movie: { ids: { refract: "rf-movie-2", imdb: "tt0000002" } }, kind: "first_watch", watched_at: null }];


  const preview = await adminRefract.POST(new Request("http://localhost/a", {
    method: "POST", headers: { Authorization: "Bearer fake-admin-password", "Content-Type": "application/json" }, body: JSON.stringify({ dry_run: true }),
  }), ctx());
  const pv = (await preview.json() as any).report;
  assert.equal(pv.dry_run, true);
  assert.equal(writes().length, 0);

  const run = async () => {
    const res = await adminRefract.POST(new Request("http://localhost/a", {
      method: "POST", headers: { Authorization: "Bearer fake-admin-password" },
    }), ctx());
    assert.equal(res.status, 200);
    return (await res.json() as any).report;
  };
  const r1 = await run();
  assert.equal(r1.candidates, 6);
  assert.equal(r1.sent, 2);
  assert.equal(r1.already_present, 1);
  assert.equal(r1.unresolved, 3);
  assert.deepEqual(r1.unresolved_items.map((u: any) => u.title).sort(), ["Broken id", "Unknown movie", "Whole show"]);
  const post = calls.find((c) => c.method === "POST" && c.path === "/v1/history/movies")!;
  assert.deepEqual(post.body, { movie_id: "rf-movie-1", watched_at: "2026-03-01T10:00:00.000Z" });
  assert.equal(post.idem, rs.movieIdempotencyKey("DEMO01", "tt0000001", "2026-03-01T10:00:00Z"));
  const ep = calls.find((c) => c.path.startsWith("/v1/history/episodes/"))!;
  assert.equal(ep.path, "/v1/history/episodes/rf-show-1/1/5");

  // Second run: Refract now has them, nothing is sent again.
  refractMovies.push({ id: "p2", movie: { ids: { refract: "rf-movie-1", imdb: "tt0000001" } }, kind: "first_watch", watched_at: null });
  refractEpisodes.push({ show: { ids: { refract: "rf-show-1", imdb: "tt1000001" } }, episode: { season: 1, number: 5 } });
  calls = [];
  const r2 = await run();
  assert.equal(r2.sent, 0);
  assert.equal(r2.already_present, 3);
  assert.equal(writes().length, 0);

  const st = (await readDb()).refract_sync!.DEMO01.status;
  assert.equal(st.last_backfill!.already_present, 3);
  assert.equal(st.last_backfill!.unresolved_titles.length, 3);
});

test("parses title references", () => {
  const base = { user_profile_id: "DEMO01", name: "", poster: "", time_offset: 0, duration: 0, watched: null, in_library: false, last_watched_at: null, updated_at: at };
  assert.equal(rs.titleRef({ ...base, item_id: "tt123", item_type: "movie", video_id: "tt123" }).kind, "movie");
  const ep = rs.titleRef({ ...base, item_id: "tt123", item_type: "series", video_id: "tt123:1:2" });
  assert.deepEqual([ep.kind, (ep as any).season, (ep as any).number], ["episode", 1, 2]);
  assert.equal(rs.titleRef({ ...base, item_id: "tt123:3:4", item_type: "series", video_id: null }).kind, "episode");
  assert.equal(rs.titleRef({ ...base, item_id: "tt123", item_type: "series", video_id: null }).kind, "series_without_episode");
  assert.equal(rs.titleRef({ ...base, item_id: "kitsu:5", item_type: "series", video_id: null }).kind, "unsupported");
});
