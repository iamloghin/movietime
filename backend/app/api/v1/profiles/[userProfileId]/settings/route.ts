import { settingsFor } from "@/lib/db";
import { json, options, readJson } from "@/lib/http";
import { RATING_SOURCES_ERROR, settingsRatingSources, validRatingSources } from "@/lib/rating-sources";
import { mergeSettings } from "@/lib/mutate";
import { publicSettings } from "@/lib/serialize";
import { withActiveProfile } from "@/lib/profile-guard";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return options();
}

export async function PUT(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  const { userProfileId } = await ctx.params;
  let body: unknown = {};
  try {
    body = await readJson(req);
  } catch {
    return json({ error: "Invalid JSON" }, 400);
  }
  const ratingSources = settingsRatingSources(body);
  if (ratingSources.present && !validRatingSources(ratingSources.value)) {
    return json({ error: RATING_SOURCES_ERROR }, 400);
  }
  return withActiveProfile(userProfileId, (db, profile) => {
    const current = settingsFor(db, profile.user_profile_id);
    const next = mergeSettings(current, body);
    const idx = db.settings.findIndex((s) => s.user_profile_id.toUpperCase() === profile.user_profile_id.toUpperCase());
    if (idx >= 0) db.settings[idx] = next;
    else db.settings.push(next);
    profile.updated_at = next.updated_at;
    return json({ settings: publicSettings(next), updatedAt: next.updated_at });
  });
}

export async function GET(_req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  const { userProfileId } = await ctx.params;
  return withActiveProfile(userProfileId, (db, profile) => {
    const settings = settingsFor(db, profile.user_profile_id);
    return json({ settings: publicSettings(settings), updatedAt: settings.updated_at });
  });
}
