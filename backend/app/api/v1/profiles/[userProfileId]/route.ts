import { nowIso } from "@/lib/db";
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
  return withActiveProfile(userProfileId, (_db, profile) => json(publicProfile(profile)));
}

export async function PATCH(req: Request, ctx: Ctx) {
  const { userProfileId } = await ctx.params;
  let parsed: unknown;
  try {
    parsed = await readJson(req);
  } catch {
    return withActiveProfile(userProfileId, () => json({ error: "Invalid JSON" }, 400));
  }
  return withActiveProfile(userProfileId, (_db, profile) => {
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
    if (nameRaw === undefined && !hasAvatar) {
      return json({ error: "Provide display_name or avatar to update" }, 400);
    }

    // Validate everything before applying any change.
    const name = nameRaw === undefined ? null : validateDisplayName(nameRaw);
    if (name && !name.ok) return json({ error: name.error }, name.status);
    const avatar = hasAvatar ? validateAvatar(body.avatar) : null;
    if (avatar && !avatar.ok) return json({ error: avatar.error }, avatar.status);

    if (name && name.ok) profile.display_name = name.value;
    if (avatar && avatar.ok) profile.avatar = avatar.value;
    profile.updated_at = nowIso();
    return json(publicProfile(profile));
  });
}
