import { historyFor } from "@/lib/db";
import { json, options, readJson } from "@/lib/http";
import { parseHistoryItems, upsertHistory } from "@/lib/mutate";
import { publicHistory } from "@/lib/serialize";
import { withActiveProfile } from "@/lib/profile-guard";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return options();
}

export async function POST(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  const { userProfileId } = await ctx.params;
  let body: unknown = {};
  try {
    body = await readJson(req);
  } catch {
    return json({ error: "Invalid JSON" }, 400);
  }
  return withActiveProfile(userProfileId, (db, profile) => {
    const items = parseHistoryItems(body, profile.user_profile_id);
    const synced = upsertHistory(db, items);
    return json({
      synced,
      history: historyFor(db, profile.user_profile_id).map(publicHistory),
      serverTime: new Date().toISOString(),
    });
  });
}
