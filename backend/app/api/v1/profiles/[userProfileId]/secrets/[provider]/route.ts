import { options } from "@/lib/http";
import { deleteSecret, putSecret } from "@/lib/profile-secrets";

export const dynamic = "force-dynamic";
export const runtime = "nodejs";
export function OPTIONS() { return options(); }

type Ctx = { params: Promise<{ userProfileId: string; provider: string }> };

export async function PUT(req: Request, ctx: Ctx) {
  const { userProfileId, provider } = await ctx.params;
  return putSecret(req, userProfileId, provider);
}

export async function DELETE(_req: Request, ctx: Ctx) {
  const { userProfileId, provider } = await ctx.params;
  return deleteSecret(userProfileId, provider);
}
