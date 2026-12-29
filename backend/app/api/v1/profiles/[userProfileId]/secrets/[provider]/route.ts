import { options, json } from "@/lib/http";
import { isAdmin } from "@/lib/auth";
import { deleteSecret, putSecret } from "@/lib/profile-secrets";

export const dynamic = "force-dynamic";
export const runtime = "nodejs";
export function OPTIONS() { return options(); }

type Ctx = { params: Promise<{ userProfileId: string; provider: string }> };

// API keys are managed only by the admin.
export async function PUT(req: Request, ctx: Ctx) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const { userProfileId, provider } = await ctx.params;
  return putSecret(req, userProfileId, provider, true);
}

export async function DELETE(req: Request, ctx: Ctx) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const { userProfileId, provider } = await ctx.params;
  return deleteSecret(userProfileId, provider, true);
}
