import { isAdmin } from "@/lib/auth";
import { readDb, updateDb } from "@/lib/db";
import { json, options } from "@/lib/http";
import { filterMissingSubtitleEvents, summarizeMissingSubtitles } from "@/lib/missing-subtitles";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return options();
}

export async function GET(req: Request) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const url = new URL(req.url);
  const limitRaw = Number(url.searchParams.get("limit") ?? "100");
  const limit = Number.isFinite(limitRaw) ? Math.max(1, Math.min(500, Math.round(limitRaw))) : 100;
  const db = await readDb();
  const all = db.missing_subtitle_events ?? [];
  const filtered = filterMissingSubtitleEvents(all, {
    profile: url.searchParams.get("profile"),
    platform: url.searchParams.get("platform"),
    reason: url.searchParams.get("reason"),
    action: url.searchParams.get("action"),
    q: url.searchParams.get("q"),
  });
  return json({
    events: filtered.slice(0, limit),
    matched: filtered.length,
    summary: summarizeMissingSubtitles(filtered),
    stored_total: all.length,
  });
}

export async function DELETE(req: Request) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const url = new URL(req.url);
  const id = (url.searchParams.get("id") || "").trim();
  const profile = (url.searchParams.get("profile") || "").trim().toUpperCase();
  const result = await updateDb((db) => {
    const list = db.missing_subtitle_events ?? [];
    const before = list.length;
    if (id) db.missing_subtitle_events = list.filter((e) => e.id !== id);
    else if (profile && profile !== "ALL") db.missing_subtitle_events = list.filter((e) => e.user_profile_id.toUpperCase() !== profile);
    else db.missing_subtitle_events = [];
    return { deleted: before - db.missing_subtitle_events.length, remaining: db.missing_subtitle_events.length };
  });
  return json({ ok: true, ...result });
}
