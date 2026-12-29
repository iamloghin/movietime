import { personResponse, metadataOptions } from "@/lib/metadata-routes";

export const dynamic = "force-dynamic";
export const runtime = "nodejs";
export const maxDuration = 60;

export function OPTIONS() { return metadataOptions(); }

export async function GET(req: Request, ctx: { params: Promise<{ tmdbPersonId: string }> }) {
  const { tmdbPersonId } = await ctx.params;
  return personResponse(req, tmdbPersonId);
}
