import { reviewsResponse, metadataOptions } from "@/lib/metadata-routes";

export const dynamic = "force-dynamic";
export const runtime = "nodejs";
export const maxDuration = 60;

export function OPTIONS() { return metadataOptions(); }

export async function GET(req: Request, ctx: { params: Promise<{ type: string; imdbId: string }> }) {
  const { type, imdbId } = await ctx.params;
  return reviewsResponse(req, type, imdbId);
}
