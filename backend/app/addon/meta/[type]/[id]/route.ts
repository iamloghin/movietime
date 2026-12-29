import { metaResponse, metadataOptions } from "@/lib/metadata-routes";

export const dynamic = "force-dynamic";
export const runtime = "nodejs";
export const maxDuration = 60;

export function OPTIONS() { return metadataOptions(); }

export async function GET(req: Request, ctx: { params: Promise<{ type: string; id: string }> }) {
  const { type, id } = await ctx.params;
  return metaResponse(req, type, id, null);
}
