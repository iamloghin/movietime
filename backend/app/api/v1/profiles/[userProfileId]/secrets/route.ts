import { options, json } from "@/lib/http";
import { isAdmin } from "@/lib/auth";
import { listSecrets } from "@/lib/profile-secrets";

export const dynamic = "force-dynamic";
export const runtime = "nodejs";
export function OPTIONS() { return options(); }

// API keys are managed only by the admin.
export async function GET(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const { userProfileId } = await ctx.params;
  return listSecrets(userProfileId, true);
}
