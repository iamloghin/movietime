import { parseRefractFlag } from "@/lib/refract-sync";
import { nowIso, settingsFor } from "@/lib/db";
import { RATING_SOURCES_ERROR, settingsRatingSources, validRatingSources } from "@/lib/rating-sources";
import { json, options, pick, readJson } from "@/lib/http";
import { validateAvatar, validateDisplayName } from "@/lib/profile-avatar";
import { withActiveProfile } from "@/lib/profile-guard";
import { publicProfile } from "@/lib/serialize";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return options();
}

type Ctx = { params: Promise<{ userProfileId: string }> };

export async function GET(_req: Request, ctx: Ctx) {
  const { userProfileId } = await ctx.params;
  return withActiveProfile(userProfileId, (db, profile) => json(publicProfile(profile, settingsFor(db, profile.user_profile_id), db)));
}

export async function PATCH(req: Request, ctx: Ctx) {
  const { userProfileId } = await ctx.params;
  let parsed: unknown;
  try {
    parsed = await readJson(req);
  } catch {
    return withActiveProfile(userProfileId, () => json({ error: "Invalid JSON" }, 400));
  }
  return withActiveProfile(userProfileId, (db, profile) => {
    if (!parsed || typeof parsed !== "object" || Array.isArray(parsed)) {
      return json({ error: "Request body must be a JSON object" }, 400);
    }
    const body = parsed as Record<string, unknown>;
    for (const key of ["user_profile_id", "userProfileId"]) {
      if (body[key] !== undefined && body[key] !== profile.user_profile_id) {
        return json({ error: "user_profile_id is read-only and cannot be changed" }, 400);
      }
    }

    const nameRaw = pick<unknown>(body, "display_name", "displayName");
    const hasAvatar = Object.prototype.hasOwnProperty.call(body, "avatar");
    const ratingSources = settingsRatingSources(body);
    const refractFlag = parseRefractFlag(body);
    if (refractFlag.error) return json({ error: refractFlag.error }, 400);
    if (nameRaw === undefined && !hasAvatar && !ratingSources.present && !refractFlag.present) {
      return json({ error: "Provide display_name, avatar, rating_sources or refract_sync_enabled to update" }, 400);
    }
    if (ratingSources.present && !validRatingSources(ratingSources.value)) {
      return json({ error: RATING_SOURCES_ERROR }, 400);
    }

    // Validate everything before applying any change.
    const name = nameRaw === undefined ? null : validateDisplayName(nameRaw);
    if (name && !name.ok) return json({ error: name.error }, name.status);
    const avatar = hasAvatar ? validateAvatar(body.avatar) : null;
    if (avatar && !avatar.ok) return json({ error: avatar.error }, avatar.status);

    if (name && name.ok) profile.display_name = name.value;
    if (avatar && avatar.ok) profile.avatar = avatar.value;
    if (refractFlag.present) profile.refract_sync_enabled = refractFlag.value;
    profile.updated_at = nowIso();
    const settings = settingsFor(db, profile.user_profile_id);
    if (ratingSources.present && validRatingSources(ratingSources.value)) {
      settings.rating_sources = [...ratingSources.value];
      settings.updated_at = profile.updated_at;
    }
    return json(publicProfile(profile, settings, db));
  });
}
