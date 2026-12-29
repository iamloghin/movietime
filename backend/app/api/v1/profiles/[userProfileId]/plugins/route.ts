import { pluginsFor } from "@/lib/db";
import { json, options, readJson } from "@/lib/http";
import { parsePluginList, replacePlugins } from "@/lib/mutate";
import { publicPlugin } from "@/lib/serialize";
import { withActiveProfile } from "@/lib/profile-guard";
import { hydrateMissingManifests } from "@/lib/hydrate-manifests";
import { attachManifests } from "@/lib/manifest";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return options();
}

export async function GET(_req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  const { userProfileId } = await ctx.params;
  await hydrateMissingManifests(userProfileId);
  return withActiveProfile(userProfileId, (db, profile) => {
    return json({ plugins: pluginsFor(db, profile.user_profile_id, true).map(publicPlugin) });
  });
}

export async function PUT(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  const { userProfileId } = await ctx.params;
  let body: unknown = {};
  try {
    body = await readJson(req);
  } catch {
    return json({ error: "Invalid JSON" }, 400);
  }
  return withActiveProfile(userProfileId, async (db, profile) => {
    if (!profile.allow_user_plugin_edits) {
      return json({ error: "Plugin edits are disabled for this profile" }, 403);
    }
    const plugins = parsePluginList(body, profile.user_profile_id);
    const previous = pluginsFor(db, profile.user_profile_id);
    const withManifests = await attachManifests(plugins, previous);
    replacePlugins(db, profile.user_profile_id, withManifests);
    return json({ plugins: pluginsFor(db, profile.user_profile_id).map(publicPlugin) });
  });
}
