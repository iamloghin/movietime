import test, { after, before, beforeEach } from "node:test";
import assert from "node:assert/strict";
import { mkdtemp, rm, writeFile } from "node:fs/promises";
import { randomBytes } from "node:crypto";
import os from "node:os";
import path from "node:path";

const dir = await mkdtemp(path.join(os.tmpdir(), "movietime-refract-series-test-"));
process.env.MOVIETIME_DB_FILE = path.join(dir, "db.json");
process.env.SECRETS_ENC_KEY = randomBytes(32).toString("base64");
process.env.MOVIETIME_ADMIN_PASSWORD = "fake-admin-password";
delete process.env.BLOB_READ_WRITE_TOKEN;

const FAKE = "rfk_fake_series_key_0001";
const at = "2026-01-01T00:00:00.000Z";
const sync = await import("../app/api/v1/profiles/[userProfileId]/history/sync/route.ts");
const continuation = await import("../app/api/v1/profiles/[userProfileId]/refract/continue/route.ts");
const { readDb, updateDb } = await import("../lib/db.ts");
const { parseHistoryItems, upsertHistory } = await import("../lib/mutate.ts");
const { encryptSecret } = await import("../lib/profile-secrets.ts");
const rs = await import("../lib/refract-sync.ts");

type Call = { method: string; host: string; path: string; body: any; auth: string | null };
let calls: Call[] = [];
let watched = new Map<string, string>();
let library = new Map<string, string>();
let clock = Date.parse("2026-06-01T12:00:00Z");
let sleeps: number[] = [];
let limitNext = 0;
let missingEpisodes = new Set<string>();
let active = 0;
let maxActive = 0;
let continuations = 0;
let budget = 210_000;
let advanceOnWrite = 0;

const video = (season: number, number: number, released: string | null = "2020-01-01T00:00:00Z") => ({
  id: "tt2000001:" + season + ":" + number, season, episode: number, released,
});
let videos: any[] = [];

function configure() {
  rs.setRefractDeps({
    now: () => clock,
    sleep: async (ms) => { sleeps.push(ms); clock += ms; },
    bulkBudgetMs: budget,
    continueLater: async () => { continuations++; },
  });
}

globalThis.fetch = (async (input: any, init?: RequestInit) => {
  const url = new URL(typeof input === "string" || input instanceof URL ? String(input) : input.url);
  const headers = new Headers(init?.headers);
  const call: Call = {
    method: init?.method || "GET", host: url.hostname, path: url.pathname,
    body: init?.body ? JSON.parse(String(init.body)) : null, auth: headers.get("authorization"),
  };
  calls.push(call);
  if (url.hostname === "v3-cinemeta.strem.io") {
    if (url.pathname === "/meta/series/tt2000001.json") return Response.json({ meta: { videos } });
    return Response.json({ meta: null }, { status: 404 });
  }
  if (url.hostname !== "getrefract.app") throw new Error("Unexpected fetch");
  active++;
  maxActive = Math.max(maxActive, active);
  try {
    await new Promise((r) => setImmediate(r));
    if (limitNext > 0 && call.method === "PUT") {
      limitNext--;
      return Response.json({ code: "RATE_LIMITED" }, { status: 429, headers: { "Retry-After": "37" } });
    }
    if (url.pathname === "/v1/search/imdb/tt2000001") return Response.json({ data: [{ type: "show", ids: { refract: "rf-series", imdb: "tt2000001" } }] });
    if (url.pathname.startsWith("/v1/search/")) return Response.json({ data: [] });
    if (url.pathname === "/v1/history/movies") return Response.json({ data: [], next_cursor: null, has_more: false });
    if (url.pathname === "/v1/history/episodes") {
      return Response.json({
        data: [...watched].map(([k, v]) => {
          const [season, number] = k.split(":").map(Number);
          return { show: { ids: { refract: "rf-series", imdb: "tt2000001" } }, episode: { season, number }, watched_at: { local: v, tz: null } };
        }),
        next_cursor: null, has_more: false,
      });
    }
    const ep = url.pathname.match(/^\/v1\/history\/episodes\/rf-series\/(\d+)\/(\d+)$/);
    if (ep && call.method === "PUT") {
      const k = ep[1] + ":" + ep[2];
      clock += advanceOnWrite;
      if (missingEpisodes.has(k)) return Response.json({ code: "NOT_FOUND" }, { status: 404 });
      if (watched.has(k)) return Response.json({}, { status: 200 });
      watched.set(k, call.body.watched_at);
      return Response.json({}, { status: 201 });
    }
    if (url.pathname === "/v1/library/rf-series") {
      if (call.method === "GET") return library.has("rf-series") ? Response.json({ status: library.get("rf-series") }) : Response.json({ code: "NOT_FOUND" }, { status: 404 });
      if (call.method === "PUT") {
        library.set("rf-series", call.body.status);
        return Response.json({ status: call.body.status }, { status: 200 });
      }
    }
    return Response.json({ code: "NOT_FOUND" }, { status: 404 });
  } finally {
    active--;
  }
}) as typeof fetch;

const writes = () => calls.filter((c) => c.host === "getrefract.app" && c.method !== "GET");
const episodeWrites = () => writes().filter((c) => c.path.startsWith("/v1/history/episodes/"));

async function store(item: Record<string, unknown>) {
  const db = await readDb();
  const before = rs.snapshotHistory(db, "DEMO01");
  await updateDb((current) => {
    upsertHistory(current, parseHistoryItems({ items: [{ item_id: "tt2000001", item_type: "series", name: "Whole series", ...item }] }, "DEMO01"));
  });
  return before;
}

async function backfill(dryRun = false) {
  const r = await rs.runBackfill("DEMO01", { dryRun });
  assert.equal(r.ok, true);
  if (!r.ok) throw new Error("backfill failed");
  return r.report;
}

before(async () => {
  await writeFile(process.env.MOVIETIME_DB_FILE!, JSON.stringify({
    version: 1,
    profiles: [{ user_profile_id: "DEMO01", display_name: "Demo", is_active: true, allow_user_plugin_edits: false, notes: "", created_at: at, updated_at: at, last_seen_at: null }],
    settings: [], plugins: [], history: [], missing_subtitle_events: [],
  }));
});

beforeEach(async () => {
  calls = []; watched = new Map(); library = new Map(); sleeps = []; limitNext = 0;
  missingEpisodes = new Set(); active = 0; maxActive = 0; continuations = 0;
  budget = 210_000; advanceOnWrite = 0;
  clock = Date.parse("2026-06-01T12:00:00Z");
  videos = [
    video(0, 1),
    video(1, 1), video(1, 2), video(1, 3), video(1, 4),
    video(2, 1), video(2, 2),
    video(2, 2),
    video(2, 3, "2026-07-01T00:00:00Z"),
    video(2, 4, null),
  ];
  configure();
  await updateDb((db) => {
    db.history = []; db.refract_sync = {}; db.refract_id_map = {};
    delete db.profiles[0].refract_sync_enabled;
    db.profile_secrets = [encryptSecret("DEMO01", "refract", FAKE)];
  });
});

after(async () => { await rm(dir, { recursive: true, force: true }); });

test("backfill marks every aired regular episode, skips specials and existing episodes, and is idempotent", async () => {
  watched.set("1:1", "2025-05-05");
  await store({ watch_status: "completed", updated_at: "2026-05-01T10:00:00Z", last_watched_at: "2026-04-30T20:00:00Z" });

  const preview = await backfill(true);
  assert.equal(writes().length, 0);
  assert.equal(preview.series_items[0].marked, 5);
  assert.equal(preview.series_items[0].already_present, 1);

  const r = await backfill();
  assert.equal(r.sent, 1);
  assert.equal(r.unresolved, 0);
  assert.equal(r.failed, 0);
  const s = r.series_items[0];
  assert.deepEqual(
    { total: s.total, marked: s.marked, already_present: s.already_present, failed: s.failed, pending: s.pending, library: s.library_status },
    { total: 6, marked: 5, already_present: 1, failed: 0, pending: 0, library: "completed" },
  );
  assert.deepEqual([...watched.keys()].sort(), ["1:1", "1:2", "1:3", "1:4", "2:1", "2:2"]);
  assert.equal(watched.get("1:1"), "2025-05-05");
  for (const w of episodeWrites()) assert.deepEqual(w.body, { watched_at: "2026-04-30T20:00:00.000Z" });
  assert.equal(library.get("rf-series"), "completed");
  assert.ok(maxActive > 1 && maxActive <= 4, "limited concurrency: " + maxActive);
  assert.ok(calls.filter((c) => c.host === "v3-cinemeta.strem.io").every((c) => c.auth === null));
  assert.equal((await readDb()).refract_sync!.DEMO01.status.episodes_marked, 5);

  calls = [];
  const again = await backfill();
  assert.equal(again.sent, 0);
  assert.equal(again.already_present, 1);
  assert.equal(again.series_items[0].marked, 0);
  assert.equal(again.series_items[0].already_present, 6);
  assert.equal(writes().length, 0);

  // A later live upload of the already backfilled series does not repeat the work.
  const before = await store({ watch_status: "completed", updated_at: "2026-05-02T10:00:00Z" });
  await rs.runLiveSync("DEMO01", ["tt2000001"], before);
  assert.equal(writes().length, 0);
});

test("live sync marks a whole series when the app marks it watched, using updated_at as fallback", async () => {
  watched.set("2:1", "2025-01-01");
  library.set("rf-series", "in_progress");
  const before = await store({ watch_status: "not_started", completed: false, updated_at: "2026-05-01T09:00:00Z" });
  await rs.runLiveSync("DEMO01", ["tt2000001"], before);
  assert.equal(writes().length, 0);

  const res = await sync.POST(new Request("http://localhost/sync", {
    method: "POST", headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ items: [{ item_id: "tt2000001", item_type: "series", name: "Whole series", watch_status: "completed", completed: true, updated_at: "2026-05-01T10:00:00Z" }] }),
  }), { params: Promise.resolve({ userProfileId: "DEMO01" }) });
  assert.equal(res.status, 200);
  for (let i = 0; i < 100; i++) {
    const db = await readDb();
    if (db.refract_sync?.DEMO01?.titles?.["show:tt2000001"]?.completed_marker && !db.refract_sync.DEMO01.bulk_lease) break;
    await new Promise((r) => setTimeout(r, 10));
  }
  assert.equal(watched.size, 6);
  assert.equal(watched.get("2:1"), "2025-01-01");
  assert.equal(watched.get("1:1"), "2026-05-01T10:00:00.000Z");
  assert.equal(watched.has("0:1"), false);
  assert.equal(watched.has("2:3"), false);
  assert.equal(library.get("rf-series"), "completed");

  calls = [];
  const b2 = await store({ watch_status: "completed", completed: true, updated_at: "2026-05-01T11:00:00Z" });
  await rs.runLiveSync("DEMO01", ["tt2000001"], b2);
  assert.equal(writes().length, 0);
});

test("whole-series sync waits the full Retry-After on 429", async () => {
  videos = [video(1, 1), video(1, 2)];
  limitNext = 1;
  await store({ watch_status: "completed", updated_at: "2026-05-01T10:00:00Z" });
  const r = await backfill();
  assert.ok(sleeps.includes(37_000), JSON.stringify(sleeps));
  assert.equal(r.series_items[0].marked, 2);
  assert.equal(r.failed, 0);
});

test("unfinished live series stays queued and resumes without rewriting episodes", async () => {
  videos = Array.from({ length: 26 }, (_, i) => video(1, i + 1)); budget = 3000;
  advanceOnWrite = 1000;
  configure();
  const before = await store({ watch_status: "completed", updated_at: "2026-05-01T10:00:00Z" });
  await rs.runLiveSync("DEMO01", ["tt2000001"], before);
  const first = watched.size;
  assert.ok(first > 0 && first < 26, "partial: " + first);
  let db = await readDb();
  assert.equal(db.refract_sync!.DEMO01.titles["show:tt2000001"].series_pending, true);
  assert.equal(continuations, 1);
  assert.equal(library.size, 0);

  budget = 210_000; advanceOnWrite = 0; configure();
  calls = [];
  await rs.runLiveSync("DEMO01", [], new Map(), true);
  assert.equal(watched.size, 26);
  assert.equal(episodeWrites().length, 26 - first);
  db = await readDb();
  assert.equal(db.refract_sync!.DEMO01.titles["show:tt2000001"].series_pending, false);
  assert.equal(library.get("rf-series"), "completed");
});

test("partial backfill reports pending series and the next run finishes them", async () => {
  videos = Array.from({ length: 26 }, (_, i) => video(1, i + 1)); budget = 3000; advanceOnWrite = 1000; configure();
  await store({ watch_status: "completed", updated_at: "2026-05-01T10:00:00Z" });
  const first = await backfill();
  assert.equal(first.pending, 1);
  assert.ok(first.series_items[0].pending > 0);
  const markedFirst = first.series_items[0].marked;

  budget = 210_000; advanceOnWrite = 0; configure();
  const second = await backfill();
  assert.equal(second.pending, 0);
  assert.equal(second.series_items[0].already_present, markedFirst);
  assert.equal(markedFirst + second.series_items[0].marked, 26);
});

test("reports episode failures and unresolved or unknown series", async () => {
  missingEpisodes.add("1:3");
  await store({ watch_status: "completed", updated_at: "2026-05-01T10:00:00Z" });
  const r = await backfill();
  assert.equal(r.failed, 1);
  assert.equal(r.series_items[0].marked, 5);
  assert.equal(r.series_items[0].failed, 1);
  assert.deepEqual(r.series_items[0].errors, [{ season: 1, number: 3, error: "NOT_FOUND" }]);
  assert.equal(JSON.stringify(r).includes(FAKE), false);

  missingEpisodes.clear();
  calls = [];
  const retry = await backfill();
  assert.equal(retry.failed, 0);
  assert.deepEqual(episodeWrites().map((c) => c.path), ["/v1/history/episodes/rf-series/1/3"]);

  videos = [];
  await updateDb((db) => { db.refract_sync = {}; });
  const empty = await backfill();
  assert.equal(empty.unresolved, 1);
});

test("disabled sync and unauthenticated continuation do nothing", async () => {
  await updateDb((db) => { db.profiles[0].refract_sync_enabled = false; });
  const before = await store({ watch_status: "completed", updated_at: "2026-05-01T10:00:00Z" });
  await rs.runLiveSync("DEMO01", ["tt2000001"], before);
  assert.equal(calls.length, 0);
  const res = await continuation.POST(new Request("http://localhost/continue", { method: "POST" }), { params: Promise.resolve({ userProfileId: "DEMO01" }) });
  assert.equal(res.status, 401);
});
