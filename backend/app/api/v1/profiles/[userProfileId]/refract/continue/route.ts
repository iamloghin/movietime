import { after } from "next/server";
import { json } from "@/lib/http";
import { runLiveSync, verifyContinuation } from "@/lib/refract-sync";

export const dynamic = "force-dynamic";
export const runtime = "nodejs";
export const maxDuration = 300;

/** Internal continuation of an unfinished whole-series sync. Requires a short-lived signed header. */
export async function POST(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  const { userProfileId } = await ctx.params;
  if (!verifyContinuation(userProfileId, req.headers.get("x-movietime-continuation"))) {
    return json({ error: "Unauthorized" }, 401);
  }
  after(() => runLiveSync(userProfileId, [], new Map(), true));
  return json({ ok: true }, 202);
}
