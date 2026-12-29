import { manifestResponse, metadataOptions } from "@/lib/metadata-routes";

export const dynamic = "force-dynamic";
export const runtime = "nodejs";
export const maxDuration = 60;

export function OPTIONS() { return metadataOptions(); }

export async function GET(_req: Request, ctx: { params: Promise<{ profileId: string }> }) {
  const { profileId } = await ctx.params;
  return manifestResponse(profileId);
}
export const HEAD = GET;
