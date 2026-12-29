import { settingsFor } from "@/lib/db";
import { json, options, readJson } from "@/lib/http";
import { appendMissingSubtitleEvent, parseMissingSubtitleEvent } from "@/lib/missing-subtitles";
import { withActiveProfile } from "@/lib/profile-guard";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return options();
}

export async function POST(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  const { userProfileId } = await ctx.params;
  let body: unknown = {};
  try {
    body = await readJson(req);
  } catch {
    return json({ error: "Invalid JSON" }, 400);
  }
  return withActiveProfile(userProfileId, (db, profile) => {
    const settings = settingsFor(db, profile.user_profile_id);
    const event = parseMissingSubtitleEvent(body, profile.user_profile_id, settings);
    if (!event) return json({ error: "item_id or video_id is required" }, 400);
    appendMissingSubtitleEvent(db, event);
    return json({ ok: true, id: event.id }, 201);
  });
}
