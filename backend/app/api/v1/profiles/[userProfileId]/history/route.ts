import { historyFor } from "@/lib/db";
import { json, options } from "@/lib/http";
import { publicHistory } from "@/lib/serialize";
import { withActiveProfile } from "@/lib/profile-guard";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return options();
}

export async function GET(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  const { userProfileId } = await ctx.params;
  const since = new URL(req.url).searchParams.get("since");
  return withActiveProfile(userProfileId, (db, profile) => {
    return json({
      history: historyFor(db, profile.user_profile_id, since).map(publicHistory),
      serverTime: new Date().toISOString(),
    });
  });
}
