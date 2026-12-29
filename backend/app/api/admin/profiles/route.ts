import { isAdmin } from "@/lib/auth";
import {
  canonicalId,
  defaultSettings,
  findProfile,
  generateProfileId,
  isValidProfileId,
  nowIso,
  readDb,
  updateDb,
} from "@/lib/db";
import { asBool, asString, json, options, pick, readJson } from "@/lib/http";
import { publicPlugin, publicProfile, publicSettings } from "@/lib/serialize";
import { pluginsFor, settingsFor } from "@/lib/db";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return options();
}

export async function GET(req: Request) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const db = await readDb();
  const profiles = db.profiles
    .slice()
    .sort((a, b) => a.user_profile_id.localeCompare(b.user_profile_id))
    .map((p) => ({
      ...publicProfile(p, db.settings.find((s) => s.user_profile_id.toUpperCase() === p.user_profile_id.toUpperCase())),
      plugin_count: pluginsFor(db, p.user_profile_id).length,
      history_count: db.history.filter((h) => h.user_profile_id === p.user_profile_id).length,
    }));
  return json({ profiles });
}

export async function POST(req: Request) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  let body: Record<string, unknown> = {};
  try {
    const parsed = await readJson(req);
    if (parsed && typeof parsed === "object" && !Array.isArray(parsed)) body = parsed as Record<string, unknown>;
  } catch {
    return json({ error: "Invalid JSON" }, 400);
  }

  const result = await updateDb((db) => {
    const requested = asString(pick(body, "user_profile_id", "userProfileId")).trim();
    const existing = new Set(db.profiles.map((p) => p.user_profile_id.toUpperCase()));
    let id = requested ? canonicalId(requested) : generateProfileId(existing);
    if (!isValidProfileId(id)) return { error: "userProfileId must be alphanumeric", status: 400 as const };
    if (existing.has(id)) return { error: "Profile already exists", status: 409 as const };
    const at = nowIso();
    const profile = {
      user_profile_id: id,
      display_name: asString(pick(body, "display_name", "displayName"), id),
      avatar: null,
      is_active: asBool(pick(body, "is_active", "isActive"), true),
      allow_user_plugin_edits: asBool(pick(body, "allow_user_plugin_edits", "allowUserPluginEdits"), false),
      notes: asString(pick(body, "notes")),
      created_at: at,
      updated_at: at,
      last_seen_at: null,
    };
    db.profiles.push(profile);
    db.settings.push(defaultSettings(id, at));
    const cloneFrom = asString(pick(body, "clone_plugins_from", "clonePluginsFrom")).trim();
    if (cloneFrom) {
      const source = findProfile(db, cloneFrom);
      if (source) {
        for (const plugin of pluginsFor(db, source.user_profile_id)) {
          db.plugins.push({
            ...plugin,
            id: crypto.randomUUID(),
            user_profile_id: id,
            created_at: at,
            updated_at: at,
          });
        }
      }
    }
    return {
      profile: publicProfile(profile),
      settings: publicSettings(settingsFor(db, id)),
      plugins: pluginsFor(db, id).map(publicPlugin),
    };
  });

  if ("error" in result) return json({ error: result.error }, result.status);
  return json(result, 201);
}
