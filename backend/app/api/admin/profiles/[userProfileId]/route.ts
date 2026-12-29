import { parseRefractFlag } from "@/lib/refract-sync";
import { isAdmin } from "@/lib/auth";
import { canonicalId, findProfile, historyFor, nowIso, pluginsFor, readDb, settingsFor, updateDb } from "@/lib/db";
import { asBool, asString, json, options, pick, readJson } from "@/lib/http";
import { publicHistory, publicPlugin, publicProfile, publicSettings } from "@/lib/serialize";
import { applyWatchStatus } from "@/lib/watch-status";
import { torboxStatus } from "@/lib/torbox-fallback";
import { validateAvatar, validateDisplayName } from "@/lib/profile-avatar";
import { RATING_SOURCES_ERROR, settingsRatingSources, validRatingSources } from "@/lib/rating-sources";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return options();
}

export async function GET(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const { userProfileId } = await ctx.params;
  const db = await updateDb((current) => {
    // Persist normalized watch_status / completed on stored history rows.
    for (const h of current.history) applyWatchStatus(h);
    return current;
  });
  const profile = findProfile(db, userProfileId);
  if (!profile) return json({ error: "Profile not found" }, 404);
  return json({
    profile: publicProfile(profile, settingsFor(db, profile.user_profile_id), db),
    settings: publicSettings(settingsFor(db, profile.user_profile_id)),
    plugins: pluginsFor(db, profile.user_profile_id).map(publicPlugin),
    history: historyFor(db, profile.user_profile_id).map(publicHistory),
    torbox_fallback: torboxStatus(db, profile),
  });
}

export async function PATCH(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const { userProfileId } = await ctx.params;
  let body: Record<string, unknown> = {};
  try {
    const parsed = await readJson(req);
    if (parsed && typeof parsed === "object" && !Array.isArray(parsed)) body = parsed as Record<string, unknown>;
  } catch {
    return json({ error: "Invalid JSON" }, 400);
  }
  const result = await updateDb((db) => {
    const profile = findProfile(db, userProfileId);
    if (!profile) return null;
    const ratingSources = settingsRatingSources(body);
    if (ratingSources.present && !validRatingSources(ratingSources.value)) {
      return { error: RATING_SOURCES_ERROR, status: 400 };
    }
    const refractFlag = parseRefractFlag(body);
    if (refractFlag.error) return { error: refractFlag.error, status: 400 };
    const name = pick<unknown>(body, "display_name", "displayName");
    const avatar = Object.prototype.hasOwnProperty.call(body, "avatar") ? validateAvatar(body.avatar) : null;
    if (avatar && !avatar.ok) return { error: avatar.error, status: avatar.status };
    // Older profiles may have names outside the new limits; only validate when the name is changed.
    if (name !== undefined && name !== profile.display_name) {
      const checked = validateDisplayName(name);
      if (!checked.ok) return { error: checked.error, status: checked.status };
      profile.display_name = checked.value;
    }
    if (avatar && avatar.ok) profile.avatar = avatar.value;
    if (refractFlag.present) profile.refract_sync_enabled = refractFlag.value;
    const notes = pick<unknown>(body, "notes");
    if (notes !== undefined) profile.notes = asString(notes);
    const active = pick<unknown>(body, "is_active", "isActive");
    if (active !== undefined) profile.is_active = asBool(active, profile.is_active);
    const edits = pick<unknown>(body, "allow_user_plugin_edits", "allowUserPluginEdits");
    if (edits !== undefined) profile.allow_user_plugin_edits = asBool(edits, profile.allow_user_plugin_edits);
    profile.updated_at = nowIso();
    const settings = settingsFor(db, profile.user_profile_id);
    if (ratingSources.present && validRatingSources(ratingSources.value)) {
      settings.rating_sources = [...ratingSources.value];
      settings.updated_at = profile.updated_at;
    }
    return publicProfile(profile, settings, db);
  });
  if (!result) return json({ error: "Profile not found" }, 404);
  if ("error" in result) return json({ error: result.error }, result.status);
  return json({ profile: result });
}

export async function DELETE(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const { userProfileId } = await ctx.params;
  const id = canonicalId(userProfileId);
  const removed = await updateDb((db) => {
    const before = db.profiles.length;
    db.profiles = db.profiles.filter((p) => p.user_profile_id.toUpperCase() !== id);
    db.settings = db.settings.filter((p) => p.user_profile_id.toUpperCase() !== id);
    db.plugins = db.plugins.filter((p) => p.user_profile_id.toUpperCase() !== id);
    db.history = db.history.filter((p) => p.user_profile_id.toUpperCase() !== id);
    db.profile_secrets = (db.profile_secrets ?? []).filter((s) => s.profile_id.toUpperCase() !== id);
    if (db.refract_sync) delete db.refract_sync[id];
    db.missing_subtitle_events = (db.missing_subtitle_events ?? []).filter((e) => e.user_profile_id.toUpperCase() !== id);
    return db.profiles.length !== before;
  });
  if (!removed) return json({ error: "Profile not found" }, 404);
  return json({ ok: true });
}
