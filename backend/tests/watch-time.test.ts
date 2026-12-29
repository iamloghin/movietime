import test from "node:test";
import assert from "node:assert/strict";
import { parseHistoryItems, upsertHistory } from "../lib/mutate.ts";
import { buildStats } from "../lib/stats.ts";
import type { Database } from "../lib/types.ts";

function db(): Database {
  return { version: 1, profiles: [{ user_profile_id: "T", display_name: "T", is_active: true, allow_user_plugin_edits: true, notes: "", created_at: "2026-01-01T00:00:00Z", updated_at: "2026-01-01T00:00:00Z", last_seen_at: null }], settings: [], plugins: [], history: [], missing_subtitle_events: [] } as unknown as Database;
}
let clock = 0;
function sync(d: Database, row: Record<string, unknown>) {
  clock++;
  const at = new Date(Date.UTC(2026, 0, 1, 0, clock)).toISOString();
  upsertHistory(d, parseHistoryItems([{ updated_at: at, ...row }], "T"));
  return d.history.find((h) => h.item_id === row.item_id)!;
}

test("completed movie with time_offset=0, duration=9353984 counts its duration", () => {
  const d = db();
  const row = sync(d, { item_id: "tt1160419", name: "Dune", time_offset: 0, duration: 9353984, watch_status: "completed" });
  assert.equal(row.watch_status, "completed");
  assert.ok((row.time_watched_ms ?? 0) >= 9353984);
  const stats = buildStats(d);
  assert.equal(stats.totals.totalWatchTimeSeconds, Math.round(9353984 / 1000));
});

test("completed movie stored earlier without time_watched_ms still counts duration in stats", () => {
  const d = db();
  d.history.push({ user_profile_id: "T", item_id: "m", item_type: "movie", name: "M", poster: "", video_id: null, time_offset: 0, duration: 9353984, watched: true, in_library: false, last_watched_at: null, updated_at: "2026-01-01T00:00:00Z" });
  assert.equal(buildStats(d).totals.totalWatchTimeSeconds, Math.round(9353984 / 1000));
});

test("series switching S01E01 -> S01E02 accumulates both episodes", () => {
  const d = db();
  sync(d, { item_id: "s", item_type: "series", video_id: "s:1:1", season: 1, episode: 1, time_offset: 1_200_000, duration: 1_500_000 });
  const row = sync(d, { item_id: "s", item_type: "series", video_id: "s:1:2", season: 1, episode: 2, time_offset: 300_000, duration: 1_500_000 });
  assert.equal(row.time_watched_ms, 1_500_000);
  assert.equal(buildStats(d).totals.totalWatchTimeSeconds, 1500);
});

test("same episode cursor advance accumulates the advance", () => {
  const d = db();
  sync(d, { item_id: "e", video_id: "e", time_offset: 100_000, duration: 5_000_000 });
  let row = sync(d, { item_id: "e", video_id: "e", time_offset: 160_000, duration: 5_000_000 });
  assert.equal(row.time_watched_ms, 160_000);
  row = sync(d, { item_id: "e", video_id: "e", time_offset: 220_000, duration: 5_000_000 });
  assert.equal(row.time_watched_ms, 220_000);
});

test("explicit time_watched_delta_ms (snake and camel) is added and capped", () => {
  const d = db();
  sync(d, { item_id: "d", time_offset: 0, duration: 9_000_000 });
  let row = sync(d, { item_id: "d", time_offset: 10_000, time_watched_delta_ms: 45_000 });
  assert.equal(row.time_watched_ms, 45_000);
  row = sync(d, { item_id: "d", time_offset: 20_000, timeWatchedDeltaMs: 30_000 });
  assert.equal(row.time_watched_ms, 75_000);
  row = sync(d, { item_id: "d", time_offset: 20_000, time_watched_delta_ms: 7 * 3600 * 1000 });
  assert.equal(row.time_watched_ms, 75_000);
  row = sync(d, { item_id: "d", time_offset: 20_000, timeWatchedMs: 500_000 });
  assert.equal(row.time_watched_ms, 500_000);
});

test("time_watched_ms never decreases (monotonic), even on rewinds and older syncs", () => {
  const d = db();
  sync(d, { item_id: "r", video_id: "r", time_offset: 600_000, duration: 5_000_000 });
  let row = sync(d, { item_id: "r", video_id: "r", time_offset: 50_000, duration: 5_000_000 });
  assert.equal(row.time_offset, 50_000);
  assert.equal(row.time_watched_ms, 600_000);
  row = sync(d, { item_id: "r", video_id: "r", time_offset: 0, time_watched_ms: 10, updated_at: "2020-01-01T00:00:00Z" });
  assert.equal(row.time_watched_ms, 600_000);
  row = sync(d, { item_id: "r", video_id: "r", time_offset: 0, watch_status: "completed" });
  assert.ok((row.time_watched_ms ?? 0) >= 5_000_000);
  row = sync(d, { item_id: "r", video_id: "r", time_offset: 0, watch_status: "not_started", completed: false, times_watched: 0 });
  assert.ok((row.time_watched_ms ?? 0) >= 5_000_000);
});
