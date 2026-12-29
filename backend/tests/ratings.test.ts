import test, { after, before, beforeEach, mock } from "node:test";
import assert from "node:assert/strict";
import { mkdtemp, readFile, rm, writeFile } from "node:fs/promises";
import { randomBytes } from "node:crypto";
import os from "node:os";
import path from "node:path";

const dir = await mkdtemp(path.join(os.tmpdir(), "movietime-ratings-test-"));
process.env.MOVIETIME_DB_FILE = path.join(dir, "db.json");
process.env.SECRETS_ENC_KEY = randomBytes(32).toString("base64");
process.env.MOVIETIME_ADMIN_PASSWORD = "fake-admin-password";
delete process.env.BLOB_READ_WRITE_TOKEN;

const FAKE = "fake-mdblist-key-1234";
const OTHER = "fake-mdblist-key-5678";
const ROTATED = "fake-mdblist-key-9012";
const at = "2026-01-01T00:00:00.000Z";
const cacheFile = process.env.MOVIETIME_DB_FILE + ".ratings-cache.json";

const ratings = await import("../app/api/v1/ratings/route.ts");
const profile = await import("../app/api/v1/profiles/[userProfileId]/route.ts");
const settings = await import("../app/api/v1/profiles/[userProfileId]/settings/route.ts");
const bootstrap = await import("../app/api/v1/profiles/[userProfileId]/bootstrap/route.ts");
const secrets = await import("../app/api/v1/profiles/[userProfileId]/secrets/route.ts");
const secret = await import("../app/api/v1/profiles/[userProfileId]/secrets/[provider]/route.ts");
const adminSecrets = await import("../app/api/admin/profiles/[userProfileId]/secrets/route.ts");
const adminSecret = await import("../app/api/admin/profiles/[userProfileId]/secrets/[provider]/route.ts");
const adminProfile = await import("../app/api/admin/profiles/[userProfileId]/route.ts");
const exportJson = await import("../app/api/admin/export/json/route.ts");
const exportSql = await import("../app/api/admin/export/sql/route.ts");
const { readDb, updateDb } = await import("../lib/db.ts");
const { resetRatingsMemory, normalizeRatings } = await import("../lib/ratings.ts");
const { encryptSecret, decryptSecret } = await import("../lib/profile-secrets.ts");

type Call = { url: URL; ids?: string[] };
let calls: Call[] = [];
let mode: "ok" | "429" | "error" = "ok";
const originalFetch = globalThis.fetch;

const rich = [
  { source: "imdb", value: 9.3, score: 93, votes: 3000000 },
  { source: "tomatoes", value: 89, score: 89 },
  { source: "popcorn", value: 98, score: 98 },
  { source: "metacritic", value: 82, score: 82 },
  { source: "metacriticuser", value: 9.4, score: 94 },
  { source: "letterboxd", value: 9.2, score: 92 },
  { source: "tmdb", value: 87, score: 87 },
  { source: "trakt", value: 91, score: 91 },
  { source: "rogerebert", value: 3.5, score: null },
  { source: "myanimelist", value: 8.7, score: 87 },
];

globalThis.fetch = (async (input: string | URL | Request, init?: RequestInit) => {
  const url = new URL(typeof input === "string" || input instanceof URL ? input : input.url);
  if (url.hostname === "api.mdblist.com") {
    const ids = JSON.parse(String(init?.body)).ids as string[];
    calls.push({ url, ids });
    if (mode === "429") return Response.json({ error: "API rate limit exceeded!" }, { status: 429, headers: { "Retry-After": "120" } });
    if (mode === "error") throw new Error("Network failure for " + url.toString());
    return Response.json(ids.flatMap((id) => {
      if (id === "tt9999999") return [];
      if (id === "tt0000002") return [{ ids: { imdb: id }, type: "show", ratings: [
        { source: "imdb", value: null }, { source: "tomatoes", value: 0 }, { source: "trakt", value: 70, score: 70 },
      ] }];
      return [{ ids: { imdb: id }, type: "movie", ratings: rich }];
    }));
  }
  if (url.hostname === "v3-cinemeta.strem.io") {
    calls.push({ url });
    const m = url.pathname.match(/\/meta\/(movie|series)\/(tt\d+)\.json$/);
    if (!m) return Response.json({}, { status: 404 });
    if (m[2] === "tt9999999") return Response.json({ meta: null });
    if (m[2] === "tt0000002" && m[1] === "movie") return Response.json({ meta: null });
    return Response.json({ meta: { id: m[2], imdbRating: "7.1" } });
  }
  throw new Error("Unexpected fetch in test");
}) as typeof fetch;

const ctx = (id = "DEMO01") => ({ params: Promise.resolve({ userProfileId: id }) });
const sctx = (provider = "mdblist", id = "DEMO01") => ({ params: Promise.resolve({ userProfileId: id, provider }) });
let client = 0;
async function getRatings(ids: string, opts: { header?: string; query?: string } = {}) {
  const qs = new URLSearchParams({ ids });
  if (opts.query) qs.set("profile", opts.query);
  const headers: Record<string, string> = { "x-forwarded-for": "test-" + ++client };
  if (opts.header) headers["X-MovieTime-Profile"] = opts.header;
  // Ratings now require a profile; anonymous calls are covered by the dedicated 401 test.
  else if (!opts.query && !(opts as { anonymous?: boolean }).anonymous) headers["X-MovieTime-Profile"] = "DEMO01";
  const res = await ratings.GET(new Request("http://localhost/api/v1/ratings?" + qs, { headers }));
  return { status: res.status, data: await res.json() as any, headers: res.headers };
}
async function put(provider: string, value: unknown, id = "DEMO01") {
  const res = await secret.PUT(new Request("http://localhost/secret", {
    method: "PUT", headers: { "Content-Type": "application/json", Authorization: "Bearer fake-admin-password" }, body: JSON.stringify({ value }),
  }), sctx(provider, id));
  return { status: res.status, data: await res.json() as any };
}
async function patch(body: unknown) {
  const res = await profile.PATCH(new Request("http://localhost/profile", {
    method: "PATCH", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body),
  }), ctx());
  return { status: res.status, data: await res.json() as any };
}
const mdbCalls = () => calls.filter((c) => c.url.hostname === "api.mdblist.com");

before(async () => {
  const base = { is_active: true, allow_user_plugin_edits: false, notes: "", created_at: at, updated_at: at, last_seen_at: null };
  await writeFile(process.env.MOVIETIME_DB_FILE!, JSON.stringify({
    version: 1,
    profiles: [
      { ...base, user_profile_id: "DEMO01", display_name: "Demo" },
      { ...base, user_profile_id: "DEMO02", display_name: "Demo 2" },
      { ...base, user_profile_id: "DISABLED", display_name: "Disabled", is_active: false },
    ],
    settings: [], plugins: [], history: [], missing_subtitle_events: [],
  }));
});
beforeEach(async () => {
  resetRatingsMemory();
  await rm(cacheFile, { force: true });
  calls = [];
  mode = "ok";
  await updateDb((db) => { db.profile_secrets = [
    encryptSecret("DEMO01", "mdblist", FAKE),
    encryptSecret("DEMO02", "mdblist", OTHER),
  ]; });
});
after(async () => {
  globalThis.fetch = originalFetch;
  await rm(dir, { recursive: true, force: true });
});

test("validates and deduplicates IMDb IDs", async () => {
  for (const ids of ["", "abc", "tt", "TT123", "tt123,", "tt1,../x", Array.from({ length: 51 }, (_, i) => "tt" + (i + 1)).join(",")]) {
    assert.equal((await getRatings(ids)).status, 400, ids);
  }
  assert.equal(calls.length, 0);
  const r = await getRatings("tt0111161,tt0111161,tt0000003", { header: "DEMO01" });
  assert.equal(r.status, 200);
  assert.deepEqual(r.data.items.map((i: any) => i.id), ["tt0111161", "tt0000003"]);
  assert.equal(mdbCalls().length, 1);
  assert.deepEqual(mdbCalls()[0].ids, ["tt0111161", "tt0000003"]);
});

test("returns normalized ratings from a single batch and caches publicly", async () => {
  const r = await getRatings("tt0111161,tt9999999", { header: "demo01" });
  assert.equal(r.status, 200);
  assert.equal(mdbCalls()[0].url.pathname, "/imdb/any/");
  assert.equal(mdbCalls()[0].url.searchParams.get("apikey"), FAKE);
  const got = Object.fromEntries(r.data.items[0].ratings.map((x: any) => [x.source, [x.value, x.scale]]));
  assert.deepEqual(got, {
    imdb: [9.3, 10], tomatoes: [89, 100], tomatoesAudience: [98, 100],
    metacritic: [82, 100], metacriticUser: [94, 100], letterboxd: [4.6, 5],
    tmdb: [8.7, 10], trakt: [91, 100], rogerebert: [3.5, 4], myanimelist: [8.7, 10],
  });
  assert.equal(r.data.items[0].ratings[0].votes, 3000000);
  assert.deepEqual(r.data.items[1].ratings, []);
  assert.ok(Date.parse(r.data.items[0].updated_at));
  assert.equal(r.headers.get("cache-control"), "public, s-maxage=3600, stale-while-revalidate=86400");
});

test("omits missing and zero ratings and supports legacy scales", () => {
  assert.deepEqual(normalizeRatings([
    { source: "imdb", value: null }, { source: "tomatoes", value: 0 },
    { source: "metacritic", value: "" }, { source: "unknown", value: 5 },
  ]), []);
  assert.deepEqual(normalizeRatings([
    { source: "letterboxd", value: 4.5, score: 90 },
    { source: "tmdb", value: 8.1, score: 81 },
    { source: "tomatoesaudience", value: 75, score: 75 },
  ]).map((r) => [r.source, r.value]), [["tomatoesAudience", 75], ["letterboxd", 4.5], ["tmdb", 8.1]]);
});

test("shares persisted cache across profiles and expires full and empty entries", async () => {
  await getRatings("tt0111161,tt9999999", { query: "DEMO01" });
  const saved = JSON.parse(await readFile(cacheFile, "utf8"));
  assert.equal(saved.entries.tt0111161.expiresAt - saved.entries.tt0111161.storedAt, 24 * 3600000);
  assert.equal(saved.entries.tt9999999.expiresAt - saved.entries.tt9999999.storedAt, 6 * 3600000);

  calls = [];
  resetRatingsMemory();
  const cached = await getRatings("tt0111161,tt9999999", { header: "DEMO02" });
  assert.equal(calls.length, 0);
  assert.equal(cached.headers.get("x-cache"), "HIT");
  assert.equal(cached.data.items[0].ratings.length, 10);
  assert.equal((await getRatings("tt0111161")).data.items[0].ratings.length, 10);

  const realNow = Date.now();
  const clock = mock.method(Date, "now", () => realNow + 7 * 3600000);
  try {
    await getRatings("tt0111161,tt9999999", { header: "DEMO02" });
    assert.deepEqual(mdbCalls()[0].ids, ["tt9999999"]);
    assert.equal(mdbCalls()[0].url.searchParams.get("apikey"), OTHER);
    calls = [];
    clock.mock.mockImplementation(() => realNow + 25 * 3600000);
    await getRatings("tt0111161", { header: "DEMO02" });
    assert.deepEqual(mdbCalls()[0].ids, ["tt0111161"]);
  } finally {
    clock.mock.restore();
  }
});

test("deduplicates concurrent requests for the same title", async () => {
  await Promise.all([
    getRatings("tt0111161", { header: "DEMO01" }),
    getRatings("tt0111161", { header: "DEMO02" }),
  ]);
  assert.equal(mdbCalls().length, 1);
});

test("uses only Cinemeta IMDb when the profile has no MDBList key", async () => {
  await updateDb((db) => { db.profile_secrets = []; });
  for (const [opts, id] of [[{ header: "DEMO01" }, "tt0000010"], [{ query: "DEMO02" }, "tt0000002"], [{ header: "DEMO02" }, "tt0000011"]] as const) {
    const r = await getRatings(id, opts);
    assert.equal(r.status, 200);
    assert.deepEqual(r.data.items[0].ratings, [{ source: "imdb", value: 7.1, scale: 10 }]);
  }
  assert.equal(mdbCalls().length, 0);

  await put("mdblist", FAKE);
  const upgraded = await getRatings("tt0000010", { header: "DEMO01" });
  assert.equal(upgraded.data.items[0].ratings.length, 10);
  assert.equal(mdbCalls().length, 1);
});

test("falls back for individual missing IMDb ratings", async () => {
  const r = await getRatings("tt0000002", { header: "DEMO01" });
  assert.deepEqual(r.data.items[0].ratings, [
    { source: "imdb", value: 7.1, scale: 10 },
    { source: "trakt", value: 70, scale: 100 },
  ]);
  assert.equal(calls.filter((c) => c.url.pathname.includes("/series/")).length, 1);
});

test("respects upstream 429 per profile and retains stale ratings", async () => {
  await getRatings("tt0111161", { header: "DEMO01" });
  const realNow = Date.now();
  const clock = mock.method(Date, "now", () => realNow + 25 * 3600000);
  try {
    mode = "429";
    calls = [];
    const r = await getRatings("tt0111161,tt0000003", { header: "DEMO01" });
    assert.equal(r.status, 200);
    assert.equal(r.data.items[0].ratings.length, 10);
    assert.deepEqual(r.data.items[1].ratings, [{ source: "imdb", value: 7.1, scale: 10 }]);
    assert.equal(mdbCalls().length, 1);
    await getRatings("tt0000004", { header: "DEMO01" });
    assert.equal(mdbCalls().length, 1);
    mode = "ok";
    const other = await getRatings("tt0000005", { header: "DEMO02" });
    assert.equal(other.data.items[0].ratings.length, 10);
    assert.equal(mdbCalls().length, 2);
  } finally {
    clock.mock.restore();
  }
});

test("limits excessive client requests", async () => {
  await getRatings("tt0111161", { header: "DEMO01" });
  let last = 0;
  for (let i = 0; i < 121; i++) {
    const res = await ratings.GET(new Request("http://localhost/api/v1/ratings?ids=tt0111161", {
      headers: { "x-forwarded-for": "same-client", "X-MovieTime-Profile": "DEMO01" },
    }));
    last = res.status;
    if (last === 429) { assert.ok(res.headers.get("retry-after")); break; }
  }
  assert.equal(last, 429);
});

test("returns default rating sources and saves ordered profile choices", async () => {
  let r = await profile.GET(new Request("http://localhost/profile"), ctx());
  assert.deepEqual(((await r.json()) as any).rating_sources, ["imdb", "tomatoes", "metacritic", "letterboxd"]);
  const chosen = ["letterboxd", "trakt", "imdb"];
  const p = await patch({ rating_sources: chosen });
  assert.equal(p.status, 200);
  assert.deepEqual(p.data.rating_sources, chosen);
  assert.deepEqual(p.data.ratingSources, chosen);
  await patch({ display_name: "Demo" });
  const b = await bootstrap.GET(new Request("http://localhost/bootstrap"), ctx());
  const data = await b.json() as any;
  assert.deepEqual(data.profile.rating_sources, chosen);
  assert.deepEqual(data.settings.rating_sources, chosen);
  await updateDb((db) => {
    const s = (db.settings.find((x) => x.user_profile_id === "DEMO01"))!;
    assert.deepEqual(s.rating_sources, chosen);
  });
});

test("rejects invalid rating sources atomically and accepts an empty list", async () => {
  const before = await patch({ rating_sources: ["imdb"] });
  assert.equal(before.status, 200);
  for (const value of [null, "imdb", ["unknown"], ["imdb", "imdb"], [1], Array(11).fill("imdb")]) {
    const r = await patch({ display_name: "Changed", rating_sources: value });
    assert.equal(r.status, 400);
    const s = await settings.PUT(new Request("http://localhost/settings", {
      method: "PUT", body: JSON.stringify({ rating_sources: value }),
    }), ctx());
    assert.equal(s.status, 400);
  }
  const db = await readDb();
  assert.equal(db.profiles[0].display_name, "Demo");
  assert.deepEqual(db.settings[0].rating_sources, ["imdb"]);

  const admin = await adminProfile.PATCH(new Request("http://localhost/admin", {
    method: "PATCH", headers: { Authorization: "Bearer fake-admin-password" },
    body: JSON.stringify({ ratingSources: ["tmdb", "rpdb"] }),
  }), ctx());
  assert.equal(admin.status, 400);
  const validAdmin = await adminProfile.PATCH(new Request("http://localhost/admin", {
    method: "PATCH", headers: { Authorization: "Bearer fake-admin-password" },
    body: JSON.stringify({ ratingSources: ["tmdb"] }),
  }), ctx());
  assert.equal(validAdmin.status, 200);
  assert.deepEqual(((await validAdmin.json()) as any).profile.rating_sources, ["tmdb"]);
  assert.deepEqual((await patch({ rating_sources: [] })).data.rating_sources, []);
});

test("encrypts secrets with unique IVs and authenticates profile and provider", () => {
  const a = encryptSecret("DEMO01", "mdblist", FAKE);
  const b = encryptSecret("DEMO01", "mdblist", FAKE);
  assert.equal(decryptSecret(a), FAKE);
  assert.notEqual(a.iv, b.iv);
  assert.notEqual(a.ciphertext, b.ciphertext);
  assert.equal(JSON.stringify(a).includes(FAKE), false);
  assert.throws(() => decryptSecret({ ...a, profile_id: "DEMO02" }));
  assert.throws(() => decryptSecret({ ...a, provider: "trakt" }));
  assert.throws(() => decryptSecret({ ...a, tag: Buffer.alloc(16).toString("base64") }));
});

test("sets, masks, rotates and deletes profile secrets", async () => {
  const initial = await secrets.GET(new Request("http://localhost", { headers: { Authorization: "Bearer fake-admin-password" } }), ctx());
  const list = (await initial.json() as any).secrets;
  assert.deepEqual(list.map((s: any) => s.provider), ["mdblist", "refract", "trakt", "tmdb", "tmdb_token", "rpdb"]);
  assert.equal(list[0].present, true);
  assert.equal(list[0].last4, "1234");
  assert.equal(list[0].masked, "••••1234");
  assert.equal(list[1].present, false);
  assert.equal(list[1].updated_at, null);

  const rotated = await put("mdblist", ROTATED);
  assert.equal(rotated.status, 200);
  assert.equal(rotated.data.secrets[0].last4, "9012");
  await getRatings("tt0111161", { header: "DEMO01" });
  assert.equal(mdbCalls()[0].url.searchParams.get("apikey"), ROTATED);

  assert.equal((await put("refract", "invalid-key-value")).status, 400);
  assert.equal((await put("refract", "rfk_fake_personal_1234")).status, 200);
  assert.equal((await put("unknown", FAKE)).status, 400);
  assert.equal((await put("tmdb", "")).status, 400);
  assert.equal((await put("tmdb", 123)).status, 400);
  assert.equal((await put("tmdb", FAKE, "MISSING")).status, 404);
  assert.equal((await put("tmdb", FAKE, "DISABLED")).status, 200);

  const short = await put("rpdb", "short");
  assert.equal(short.data.secrets[0].last4, null);

  const removed = await secret.DELETE(new Request("http://localhost", { method: "DELETE", headers: { Authorization: "Bearer fake-admin-password" } }), sctx());
  assert.equal(removed.status, 200);
  const db = await readDb();
  assert.equal(db.profile_secrets!.some((s) => s.profile_id === "DEMO01" && s.provider === "mdblist"), false);
  assert.equal(db.profile_secrets!.some((s) => s.profile_id === "DEMO02" && s.provider === "mdblist"), true);

  const admin = await adminSecret.PUT(new Request("http://localhost", {
    method: "PUT", headers: { Authorization: "Bearer fake-admin-password" }, body: JSON.stringify({ value: "fake-trakt-token-7777" }),
  }), sctx("trakt"));
  assert.equal(admin.status, 200);
  assert.equal((await admin.json() as any).secrets[0].last4, "7777");
});

test("only the admin can list, save or delete profile secrets", async () => {
  const before = structuredClone((await readDb()).profile_secrets);
  const attempts: Record<string, string>[] = [
    {},
    { "X-MovieTime-Profile": "DEMO01" },
    { Authorization: "Bearer wrong-password" },
    { Authorization: "Bearer DEMO01" },
  ];
  for (const headers of attempts) {
    for (const [list, item] of [[secrets, secret], [adminSecrets, adminSecret]] as const) {
      const responses = [
        await list.GET(new Request("http://localhost/s?profile=DEMO01", { headers }), ctx()),
        await item.PUT(new Request("http://localhost/s", {
          method: "PUT", headers: { ...headers, "Content-Type": "application/json" },
          body: JSON.stringify({ value: ROTATED }),
        }), sctx()),
        await item.DELETE(new Request("http://localhost/s", { method: "DELETE", headers }), sctx()),
      ];
      for (const res of responses) {
        assert.equal(res.status, 401);
        const text = await res.text();
        assert.equal(text.includes(FAKE), false);
        assert.equal(text.includes("1234"), false);
      }
    }
  }
  assert.deepEqual((await readDb()).profile_secrets, before);

  const adminHeaders = { Authorization: "Bearer fake-admin-password", "Content-Type": "application/json" };
  const saved = await adminSecret.PUT(new Request("http://localhost/s", {
    method: "PUT", headers: adminHeaders, body: JSON.stringify({ value: ROTATED }),
  }), sctx("tmdb"));
  assert.equal(saved.status, 200);
  const listed = await adminSecrets.GET(new Request("http://localhost/s", { headers: adminHeaders }), ctx());
  const tmdb = ((await listed.json()) as any).secrets.find((s: any) => s.provider === "tmdb");
  assert.equal(tmdb.masked, "••••9012");
  const deleted = await adminSecret.DELETE(new Request("http://localhost/s", { method: "DELETE", headers: adminHeaders }), sctx("tmdb"));
  assert.equal(deleted.status, 200);
  assert.equal((await readDb()).profile_secrets!.some((s) => s.profile_id === "DEMO01" && s.provider === "tmdb"), false);
});

test("fails closed when the encryption key is missing", async () => {
  const saved = process.env.SECRETS_ENC_KEY;
  delete process.env.SECRETS_ENC_KEY;
  try {
    assert.equal((await put("mdblist", ROTATED)).status, 503);
    const r = await getRatings("tt0111161", { header: "DEMO01" });
    assert.deepEqual(r.data.items[0].ratings, [{ source: "imdb", value: 7.1, scale: 10 }]);
    assert.equal(mdbCalls().length, 0);
  } finally {
    process.env.SECRETS_ENC_KEY = saved;
  }
});

test("never exposes plaintext secrets in storage, responses, exports or logs", async () => {
  const output: string[] = [];
  const spies = (["log", "info", "warn", "error", "debug"] as const).map((name) =>
    mock.method(console, name, (...args: unknown[]) => { output.push(args.map(String).join(" ")); }));
  try {
    output.push(JSON.stringify((await put("mdblist", ROTATED)).data));
    output.push(JSON.stringify((await put("refract", "rfk_fake_personal_1234")).data));
    const req = (auth = false) => new Request("http://localhost", {
      headers: auth ? { Authorization: "Bearer fake-admin-password" } : {},
    });
    for (const res of [
      await secrets.GET(req(true), ctx()),
      await adminSecrets.GET(req(true), ctx()),
      await profile.GET(req(), ctx()),
      await bootstrap.GET(req(), ctx()),
      await settings.GET(req(), ctx()),
      await adminProfile.GET(req(true), ctx()),
      await exportJson.GET(req(true)),
      await exportSql.GET(req(true)),
      await ratings.GET(new Request("http://localhost/api/v1/ratings?ids=tt0111161", { headers: { "X-MovieTime-Profile": "DEMO01" } })),
    ]) {
      assert.equal(res.status, 200);
      output.push(await res.text());
    }
    mode = "error";
    output.push(JSON.stringify((await getRatings("tt0000003", { header: "DEMO01" })).data));
    output.push(await readFile(process.env.MOVIETIME_DB_FILE!, "utf8"));
    output.push(await readFile(cacheFile, "utf8"));
    for (const value of [FAKE, OTHER, ROTATED, "rfk_fake_personal_1234", process.env.SECRETS_ENC_KEY!]) {
      assert.equal(output.some((s) => s.includes(value)), false);
    }
  } finally {
    for (const spy of spies) spy.mock.restore();
  }
});

test("deletes a profile's secrets with the profile", async () => {
  await updateDb((db) => {
    db.profiles.push({ ...db.profiles[1], user_profile_id: "DEMO03" });
    db.profile_secrets!.push(encryptSecret("DEMO03", "tmdb", "fake-delete-key-0000"));
  });
  const res = await adminProfile.DELETE(new Request("http://localhost", {
    method: "DELETE", headers: { Authorization: "Bearer fake-admin-password" },
  }), ctx("DEMO03"));
  assert.equal(res.status, 200);
  assert.equal((await readDb()).profile_secrets!.some((s) => s.profile_id === "DEMO03"), false);
});


test("requires a valid existing profile id", async () => {
  const { middleware } = await import("../middleware.ts");
  const { NextRequest } = await import("next/server");
  const anon = await getRatings("tt0111161", { anonymous: true } as { anonymous: boolean });
  assert.equal(anon.status, 401);
  assert.equal(anon.headers.get("cache-control"), "no-store");
  for (const opts of [{ header: "NOPE99" }, { query: "NOPE99" }, { header: "DISABLED" }, { header: "bad id!" }]) {
    assert.equal((await getRatings("tt0111161", opts)).status, 401, JSON.stringify(opts));
  }
  assert.equal(calls.length, 0);
  const ok = await getRatings("tt0111161", { query: "demo01" });
  assert.equal(ok.status, 200);
  assert.equal(ok.headers.get("vary"), null);

  const mw = async (url: string, headers: Record<string, string> = {}) => {
    const res = await middleware(new NextRequest("http://localhost" + url, { headers }));
    return { status: res.status, next: res.headers.get("x-middleware-next") === "1" };
  };
  assert.equal((await mw("/api/v1/ratings?ids=tt0111161")).status, 401);
  assert.equal((await mw("/api/v1/ratings?ids=tt0111161&profile=NOPE99")).status, 401);
  assert.equal((await mw("/api/v1/ratings?ids=tt0111161", { "x-movietime-profile": "DISABLED" })).status, 401);
  assert.equal((await mw("/api/v1/ratings?ids=tt0111161&profile=DEMO01")).next, true);
  assert.equal((await mw("/api/v1/ratings?ids=tt0111161", { "x-movietime-profile": "demo02" })).next, true);
});
