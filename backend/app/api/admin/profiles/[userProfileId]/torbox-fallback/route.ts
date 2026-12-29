import { isAdmin } from "@/lib/auth";
import { findProfile, pluginsFor, updateDb } from "@/lib/db";
import { asBool, asString, json, options, pick, readJson } from "@/lib/http";
import { publicPlugin } from "@/lib/serialize";
import {
  listAllTorboxItems,
  newAddonToken,
  placeTorboxPluginLast,
  removeTorboxPlugin,
  torboxStatus,
} from "@/lib/torbox-fallback";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return options();
}

async function readBody(req: Request): Promise<Record<string, unknown>> {
  try {
    const parsed = await readJson(req);
    if (parsed && typeof parsed === "object" && !Array.isArray(parsed)) return parsed as Record<string, unknown>;
  } catch {
    // empty body is fine
  }
  return {};
}

export async function POST(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const { userProfileId } = await ctx.params;
  const body = await readBody(req);
  const providedKey = asString(pick(body, "torbox_api_key", "torboxApiKey", "api_key", "apiKey")).trim();

  const saved = await updateDb((db) => {
    const profile = findProfile(db, userProfileId);
    if (!profile) return null;
    if (providedKey) profile.torbox_api_key = providedKey;
    if (!profile.torbox_api_key) return { missingKey: true as const };
    if (!profile.torbox_addon_token) profile.torbox_addon_token = newAddonToken();
    if (typeof body.torbox_library_enabled === "boolean") profile.torbox_library_enabled = body.torbox_library_enabled;
    // A new key or disabled library must not silently inherit trust.
    if (!profile.torbox_library_enabled || providedKey || typeof body.trusted_redirect === "boolean") {
      profile.torbox_sessions = [];
      profile.torbox_redirect_secret = profile.torbox_library_enabled && body.trusted_redirect === true
        ? newAddonToken() : null;
    }
    placeTorboxPluginLast(db, profile);
    return {
      missingKey: false as const,
      apiKey: profile.torbox_api_key,
      status: torboxStatus(db, profile),
      plugins: pluginsFor(db, profile.user_profile_id).map(publicPlugin),
    };
  });

  if (!saved) return json({ error: "Profile not found" }, 404);
  if (saved.missingKey) return json({ error: "TorBox API key is required" }, 400);

  const test = await listAllTorboxItems(saved.apiKey);
  const readyItems = test.ok ? test.items.filter((i) => i.ready).length : null;
  const videoFiles = test.ok
    ? test.items.filter((i) => i.ready).reduce((sum, i) => sum + i.files.length, 0)
    : null;

  return json({
    ok: true,
    ...saved.status,
    torbox_ok: test.ok,
    torbox_error: test.ok ? null : test.error ?? "TorBox check failed",
    ready_items: readyItems,
    readyItems,
    file_count: videoFiles,
    plugins: saved.plugins,
  });
}

export async function DELETE(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const { userProfileId } = await ctx.params;
  const body = await readBody(req);
  const url = new URL(req.url);
  const clearKeyRaw = pick(body, "clear_key", "clearKey");
  const clearKey = clearKeyRaw === undefined ? url.searchParams.get("clear_key") !== "false" : asBool(clearKeyRaw, true);

  const result = await updateDb((db) => {
    const profile = findProfile(db, userProfileId);
    if (!profile) return null;
    profile.torbox_library_enabled = false;
    profile.torbox_sessions = [];
    profile.torbox_redirect_secret = null;
    removeTorboxPlugin(db, profile);
    if (clearKey) profile.torbox_api_key = null;
    return {
      status: torboxStatus(db, profile),
      plugins: pluginsFor(db, profile.user_profile_id).map(publicPlugin),
    };
  });
  if (!result) return json({ error: "Profile not found" }, 404);
  return json({ ok: true, ...result.status, plugins: result.plugins });
}
