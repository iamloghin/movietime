import { readDb } from "@/lib/db";
import { addonJson, addonOptions, findProfileByAddonToken, torboxManifest } from "@/lib/torbox-fallback";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return addonOptions();
}

export async function GET(_req: Request, ctx: { params: Promise<{ token: string }> }) {
  const { token } = await ctx.params;
  const db = await readDb();
  const profile = findProfileByAddonToken(db, token);
  if (!profile) return addonJson({ error: "Not found" }, 404);
  return addonJson(torboxManifest());
}

export const HEAD = GET;
