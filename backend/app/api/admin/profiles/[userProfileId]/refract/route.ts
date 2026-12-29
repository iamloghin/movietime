import { findProfile, readDb } from "@/lib/db";
import { json, options, readJson } from "@/lib/http";
import { refractStatusView, runBackfill } from "@/lib/refract-sync";
import { isAdmin } from "@/lib/auth";

export const dynamic = "force-dynamic";
export const runtime = "nodejs";
export const maxDuration = 300;

export function OPTIONS() {
  return options();
}

type Ctx = { params: Promise<{ userProfileId: string }> };

export async function GET(req: Request, ctx: Ctx) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const { userProfileId } = await ctx.params;
  const db = await readDb();
  const profile = findProfile(db, userProfileId);
  if (!profile) return json({ error: "Profile not found" }, 404);
  return json(refractStatusView(db, profile));
}

/** One-time backfill of completed movies/episodes into Refract. Idempotent. Body: { dry_run?: boolean }. */
export async function POST(req: Request, ctx: Ctx) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const { userProfileId } = await ctx.params;
  let dryRun = new URL(req.url).searchParams.get("dry_run") === "1";
  try {
    const body = await readJson(req);
    if (body && typeof body === "object" && (body as Record<string, unknown>).dry_run === true) dryRun = true;
  } catch {
    return json({ error: "Invalid JSON" }, 400);
  }
  const result = await runBackfill(userProfileId, { dryRun });
  if (!result.ok) return json({ error: result.error }, result.status);
  const db = await readDb();
  const profile = findProfile(db, userProfileId);
  return json({ report: result.report, refract: profile ? refractStatusView(db, profile) : null });
}
