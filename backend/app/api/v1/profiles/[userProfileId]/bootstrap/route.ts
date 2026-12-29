import { historyFor, pluginsFor, settingsFor } from "@/lib/db";
import { json, options } from "@/lib/http";
import { hydrateMissingManifests } from "@/lib/hydrate-manifests";
import { publicHistory, publicPlugin, publicProfile, publicSettings } from "@/lib/serialize";
import { withActiveProfile } from "@/lib/profile-guard";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return options();
}

export async function GET(_req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  const { userProfileId } = await ctx.params;
  await hydrateMissingManifests(userProfileId);
  return withActiveProfile(
    userProfileId,
    (db, profile) => {
      const settings = settingsFor(db, profile.user_profile_id);
      return json({
        profile: publicProfile(profile, settings, db),
        settings: publicSettings(settings),
        plugins: pluginsFor(db, profile.user_profile_id, true).map(publicPlugin),
        history: historyFor(db, profile.user_profile_id).map(publicHistory),
        serverTime: new Date().toISOString(),
      });
    },
    { touch: true },
  );
}
