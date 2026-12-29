import { isAdmin } from "@/lib/auth";
import { findProfile, historyFor, updateDb } from "@/lib/db";
import { json, options } from "@/lib/http";
import { publicHistory } from "@/lib/serialize";

export const dynamic = "force-dynamic";
export function OPTIONS() { return options(); }

export async function DELETE(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const { userProfileId } = await ctx.params;
  const url = new URL(req.url);
  const itemId = url.searchParams.get("item_id") || url.searchParams.get("itemId");
  const result = await updateDb((db) => {
    const profile = findProfile(db, userProfileId);
    if (!profile) return null;
    if (itemId) {
      db.history = db.history.filter((h) => !(h.user_profile_id === profile.user_profile_id && h.item_id === itemId));
    } else {
      db.history = db.history.filter((h) => h.user_profile_id !== profile.user_profile_id);
    }
    return historyFor(db, profile.user_profile_id).map(publicHistory);
  });
  if (!result) return json({ error: "Profile not found" }, 404);
  return json({ history: result });
}
