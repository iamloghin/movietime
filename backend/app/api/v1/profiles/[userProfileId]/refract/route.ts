import { findProfile, readDb } from "@/lib/db";
import { json, options } from "@/lib/http";
import { refractStatusView } from "@/lib/refract-sync";
import { withActiveProfile } from "@/lib/profile-guard";
import { isAdmin } from "@/lib/auth";

export const dynamic = "force-dynamic";
export const runtime = "nodejs";

export function OPTIONS() {
  return options();
}

type Ctx = { params: Promise<{ userProfileId: string }> };

export async function GET(_req: Request, ctx: Ctx) {
  const { userProfileId } = await ctx.params;
  return withActiveProfile(userProfileId, (db, profile) => json(refractStatusView(db, profile)));
}
