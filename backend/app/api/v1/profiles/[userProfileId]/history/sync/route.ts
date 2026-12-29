import { historyFor } from "@/lib/db";
import { json, options, readJson } from "@/lib/http";
import { parseHistoryItems, upsertHistory } from "@/lib/mutate";
import { publicHistory } from "@/lib/serialize";
import { withActiveProfile } from "@/lib/profile-guard";
import { after } from "next/server";
import { runLiveSync, shouldScheduleSync, snapshotHistory } from "@/lib/refract-sync";
import type { HistoryItem } from "@/lib/types";

export const dynamic = "force-dynamic";
export const maxDuration = 300;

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
  let refractJob: { profileId: string; itemIds: string[]; before: Map<string, HistoryItem> } | null = null;
  const response = await withActiveProfile(userProfileId, (db, profile) => {
    const items = parseHistoryItems(body, profile.user_profile_id);
    const before = snapshotHistory(db, profile.user_profile_id);
    const synced = upsertHistory(db, items);
    if (items.length && shouldScheduleSync(db, profile)) {
      refractJob = { profileId: profile.user_profile_id, itemIds: [...new Set(items.map((i) => i.item_id))], before };
    }
    return json({
      synced,
      history: historyFor(db, profile.user_profile_id).map(publicHistory),
      serverTime: new Date().toISOString(),
    });
  });
  // Push to Refract after the response is sent, so app requests are never slowed.
  const job = refractJob as { profileId: string; itemIds: string[]; before: Map<string, HistoryItem> } | null;
  if (job) {
    try {
      after(() => runLiveSync(job.profileId, job.itemIds, job.before));
    } catch {
      void runLiveSync(job.profileId, job.itemIds, job.before);
    }
  }
  return response;
}
