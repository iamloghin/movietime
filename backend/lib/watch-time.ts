import type { HistoryItem } from "./types";
import { deriveWatchStatus } from "./watch-status";

export const MAX_DELTA_MS = 6 * 3600 * 1000;
export const MAX_CURSOR_ADVANCE_MS = 600_000;
export const MAX_NEW_EPISODE_MS = 7_200_000;

type Loose = HistoryItem & { __timeWatchedDeltaMs?: number | null; __timeWatchedProvided?: boolean };

function n(value: unknown): number {
  const v = typeof value === "number" ? value : typeof value === "string" ? Number(value) : 0;
  return Number.isFinite(v) && v > 0 ? v : 0;
}

function sameEpisode(a: HistoryItem, b: HistoryItem): boolean {
  const aHas = a.season != null || a.episode != null;
  const bHas = b.season != null || b.episode != null;
  if (aHas || bHas) return (a.season ?? null) === (b.season ?? null) && (a.episode ?? null) === (b.episode ?? null);
  if (a.video_id && b.video_id) return a.video_id === b.video_id;
  return true;
}

function completedFloor(item: HistoryItem): number {
  const times = item.times_watched ?? item.watch_count ?? 0;
  const completed = item.watch_status === "completed" || item.completed === true || (typeof times === "number" && times >= 1) || deriveWatchStatus(item).completed;
  return completed && n(item.duration) > 0 ? n(item.duration) : 0;
}

/** Cumulative watched time for a brand-new history row. */
export function initialTimeWatched(incoming: HistoryItem): number {
  const inc = incoming as Loose;
  let next = 0;
  const delta = n(inc.__timeWatchedDeltaMs);
  if (delta > 0 && delta <= MAX_DELTA_MS) next += delta;
  const absolute = n(incoming.time_watched_ms);
  if (absolute > 0) next = Math.max(next, absolute);
  if (!(delta > 0) && !(absolute > 0)) next = Math.max(next, n(incoming.time_offset));
  next = Math.max(next, completedFloor(incoming));
  return Math.round(next);
}

/**
 * Cumulative watched time after merging `incoming` into `existing`.
 * `merged` is the row after the normal field merge (used for completion/duration).
 */
export function accumulateTimeWatched(existing: HistoryItem, incoming: HistoryItem, merged: HistoryItem): number {
  const inc = incoming as Loose;
  const stored = n(existing.time_watched_ms);
  let prev = stored;
  // Seed from the previous resume cursor when nothing cumulative was stored yet.
  if (stored === 0) prev = Math.max(prev, n(existing.time_offset));
  let next = prev;

  const delta = n(inc.__timeWatchedDeltaMs);
  const hasDelta = delta > 0 && delta <= MAX_DELTA_MS;
  if (hasDelta) next = prev + delta;

  const absolute = n(incoming.time_watched_ms);
  const higherAbsolute = absolute > next;
  if (absolute > 0) next = Math.max(next, absolute);

  if (!hasDelta && !higherAbsolute && !(absolute > 0)) {
    const incomingOffset = n(incoming.time_offset);
    const existingOffset = n(existing.time_offset);
    if (sameEpisode(existing, incoming)) {
      if (incomingOffset > existingOffset) {
        if (stored === 0) next = Math.max(next, incomingOffset);
        else next = next + Math.min(incomingOffset - existingOffset, MAX_CURSOR_ADVANCE_MS);
      }
    } else if (incomingOffset > 0) {
      const limit = n(incoming.duration) > 0 ? n(incoming.duration) : MAX_NEW_EPISODE_MS;
      if (incomingOffset <= limit) next = prev + incomingOffset;
    }
  }

  next = Math.max(next, completedFloor(merged), stored, prev);
  return Math.round(next);
}
