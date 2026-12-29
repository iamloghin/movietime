import { isAdmin } from "@/lib/auth";
import { findProfile, newId, nowIso, pluginsFor, updateDb } from "@/lib/db";
import { asBool, asString, json, options, pick, readJson } from "@/lib/http";
import { parsePluginList, replacePlugins } from "@/lib/mutate";
import { publicPlugin } from "@/lib/serialize";
import { attachManifests, fetchAddonManifest } from "@/lib/manifest";

export const dynamic = "force-dynamic";
export function OPTIONS() { return options(); }

export async function PUT(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const { userProfileId } = await ctx.params;
  let body: unknown = {};
  try { body = await readJson(req); } catch { return json({ error: "Invalid JSON" }, 400); }
  const result = await updateDb(async (db) => {
    const profile = findProfile(db, userProfileId);
    if (!profile) return null;
    const parsed = parsePluginList(body, profile.user_profile_id);
    const previous = pluginsFor(db, profile.user_profile_id);
    const withManifests = await attachManifests(parsed, previous);
    replacePlugins(db, profile.user_profile_id, withManifests);
    return pluginsFor(db, profile.user_profile_id).map(publicPlugin);
  });
  if (!result) return json({ error: "Profile not found" }, 404);
  return json({ plugins: result });
}

export async function POST(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const { userProfileId } = await ctx.params;
  let body: Record<string, unknown> = {};
  try {
    const parsed = await readJson(req);
    if (parsed && typeof parsed === "object" && !Array.isArray(parsed)) body = parsed as Record<string, unknown>;
  } catch { return json({ error: "Invalid JSON" }, 400); }

  const result = await updateDb(async (db) => {
    const profile = findProfile(db, userProfileId);
    if (!profile) return { error: "Profile not found", status: 404 as const };
    const cloneFrom = asString(pick(body, "clone_from", "cloneFrom")).trim();
    const at = nowIso();
    if (cloneFrom) {
      const source = findProfile(db, cloneFrom);
      if (!source) return { error: "Source profile not found", status: 404 as const };
      db.plugins = db.plugins.filter((p) => p.user_profile_id !== profile.user_profile_id);
      for (const plugin of pluginsFor(db, source.user_profile_id)) {
        db.plugins.push({ ...plugin, id: newId(), user_profile_id: profile.user_profile_id, created_at: at, updated_at: at });
      }
      return { plugins: pluginsFor(db, profile.user_profile_id).map(publicPlugin) };
    }
    const url = asString(pick(body, "manifest_url", "manifestUrl", "transportUrl")).trim();
    if (!url) return { error: "manifest_url is required", status: 400 as const };
    const provided = pick(body, "manifest");
    const manifest =
      provided && typeof provided === "object" && !Array.isArray(provided)
        ? (provided as Record<string, unknown>)
        : await fetchAddonManifest(url);
    const current = pluginsFor(db, profile.user_profile_id);
    db.plugins.push({
      id: newId(),
      user_profile_id: profile.user_profile_id,
      manifest_url: url,
      manifest,
      name: asString(pick(body, "name"), url),
      enabled: asBool(pick(body, "enabled"), true),
      sort_order: current.length,
      created_at: at,
      updated_at: at,
    });
    return { plugins: pluginsFor(db, profile.user_profile_id).map(publicPlugin) };
  });
  if ("error" in result) return json({ error: result.error }, result.status);
  return json(result);
}
