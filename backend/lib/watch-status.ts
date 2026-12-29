// Watch status normalization for history items.
import type { HistoryItem } from "./types";

export type WatchStatus = "completed" | "in_progress" | "not_started";

type Loose = Record<string, unknown>;

function truthy(value: unknown): boolean {
  if (value === true) return true;
  if (typeof value === "number") return value > 0;
  if (typeof value === "string") return ["true", "1", "yes", "watched", "completed", "seen"].includes(value.trim().toLowerCase());
  return false;
}

function num(value: unknown): number | null {
  if (typeof value === "number" && Number.isFinite(value)) return value;
  if (typeof value === "string" && value.trim() && Number.isFinite(Number(value))) return Number(value);
  return null;
}

export function normalizeStatusText(value: unknown): WatchStatus | null {
  if (typeof value !== "string") return null;
  const v = value.trim().toLowerCase().replace(/[\s-]+/g, "_");
  if (["completed", "complete", "watched", "finished", "done", "seen"].includes(v)) return "completed";
  if (["in_progress", "inprogress", "progress", "watching", "started", "continue"].includes(v)) return "in_progress";
  if (["not_started", "notstarted", "unwatched", "none", "new"].includes(v)) return "not_started";
  return null;
}

/**
 * Derive watch status from every signal a client may send or that is stored.
 * `raw` is the incoming payload row (may contain aliases not stored directly).
 */
export function deriveWatchStatus(item: HistoryItem, raw?: Loose): { watch_status: WatchStatus; completed: boolean; explicit_unwatched: boolean } {
  const src: Loose = { ...(item as unknown as Loose), ...(raw || {}) };
  const explicit = normalizeStatusText(src.watch_status ?? src.watchStatus ?? src.state ?? src.status);
  const completedFlag = src.completed;
  const times = num(src.times_watched ?? src.timesWatched ?? src.watch_count ?? src.watchCount);
  const flagged = src.flagged_watched ?? src.flaggedWatched;

  // Explicit "mark as unwatched": respect it even if progress would suggest otherwise.
  const explicitUnwatched =
    explicit === "not_started" &&
    (completedFlag === false || completedFlag === 0 || completedFlag === "false") &&
    (times === null || times === 0);
  const unwatched = raw ? explicitUnwatched : item.explicit_unwatched === true;
  if (unwatched) {
    return { watch_status: "not_started", completed: false, explicit_unwatched: true };
  }

  const duration = Number(item.duration) || 0;
  const offset = Number(item.time_offset) || 0;
  const completed =
    explicit === "completed" ||
    truthy(completedFlag) ||
    truthy(item.watched) ||
    truthy(flagged) ||
    (times !== null && times > 0) ||
    (duration > 0 && offset / duration >= 0.9);
  if (completed) return { watch_status: "completed", completed: true, explicit_unwatched: false };

  if (offset > 0 || explicit === "in_progress") return { watch_status: "in_progress", completed: false, explicit_unwatched: false };
  return { watch_status: "not_started", completed: false, explicit_unwatched: false };
}

export function applyWatchStatus(item: HistoryItem, raw?: Loose): HistoryItem {
  const derived = deriveWatchStatus(item, raw);
  item.watch_status = derived.watch_status;
  item.completed = derived.completed;
  item.explicit_unwatched = derived.explicit_unwatched;
  if (derived.explicit_unwatched) item.watched = false;
  else if (derived.completed && !truthy(item.watched)) item.watched = true;
  const src = raw || {};
  const times = num(src.times_watched ?? src.timesWatched);
  if (times !== null) item.times_watched = times;
  else if (item.times_watched === undefined) item.times_watched = item.watch_count ?? null;
  const flagged = src.flagged_watched ?? src.flaggedWatched;
  if (flagged !== undefined) item.flagged_watched = truthy(flagged);
  return item;
}
