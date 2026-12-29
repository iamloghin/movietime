import { options } from "@/lib/http";
import { listSecrets } from "@/lib/profile-secrets";

export const dynamic = "force-dynamic";
export const runtime = "nodejs";
export function OPTIONS() { return options(); }

export async function GET(_req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  const { userProfileId } = await ctx.params;
  return listSecrets(userProfileId);
}
