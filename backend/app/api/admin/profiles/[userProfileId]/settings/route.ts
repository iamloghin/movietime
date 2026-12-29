import { isAdmin } from "@/lib/auth";
import { findProfile, settingsFor, updateDb } from "@/lib/db";
import { json, options, readJson } from "@/lib/http";
import { RATING_SOURCES_ERROR, settingsRatingSources, validRatingSources } from "@/lib/rating-sources";
import { mergeSettings } from "@/lib/mutate";
import { publicSettings } from "@/lib/serialize";

export const dynamic = "force-dynamic";
export function OPTIONS() { return options(); }

export async function PUT(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const { userProfileId } = await ctx.params;
  let body: unknown = {};
  try { body = await readJson(req); } catch { return json({ error: "Invalid JSON" }, 400); }
  const ratingSources = settingsRatingSources(body);
  if (ratingSources.present && !validRatingSources(ratingSources.value)) {
    return json({ error: RATING_SOURCES_ERROR }, 400);
  }
  const result = await updateDb((db) => {
    const profile = findProfile(db, userProfileId);
    if (!profile) return null;
    const current = settingsFor(db, profile.user_profile_id);
    const next = mergeSettings(current, body);
    const idx = db.settings.findIndex((s) => s.user_profile_id.toUpperCase() === profile.user_profile_id.toUpperCase());
    if (idx >= 0) db.settings[idx] = next;
    else db.settings.push(next);
    return publicSettings(next);
  });
  if (!result) return json({ error: "Profile not found" }, 404);
  return json({ settings: result, updatedAt: result.updated_at });
}
