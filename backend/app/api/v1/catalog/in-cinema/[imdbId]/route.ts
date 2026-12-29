import { json, options } from "@/lib/http";
import { getInCinema } from "@/lib/in-cinema";

export const dynamic = "force-dynamic";

const CACHE = "public, s-maxage=3600, stale-while-revalidate=21600";

export function OPTIONS() {
  return options();
}

export async function GET(_req: Request, ctx: { params: Promise<{ imdbId: string }> }) {
  const { imdbId } = await ctx.params;
  if (!/^tt\d+$/.test(imdbId)) return json({ error: "Movie not found in the current cinema catalog" }, 404);
  try {
    const { payload, cache } = await getInCinema();
    const meta = payload.metas.find((m) => m.id === imdbId);
    if (!meta) {
      return json({ error: "Movie not found in the current cinema catalog" }, 404, {
        "Cache-Control": CACHE, "CDN-Cache-Control": CACHE, "Vercel-CDN-Cache-Control": CACHE, "X-Cache": cache,
      });
    }
    return json(meta, 200, { "Cache-Control": CACHE, "CDN-Cache-Control": CACHE, "Vercel-CDN-Cache-Control": CACHE, "X-Cache": cache });
  } catch {
    return json({ error: "Catalog temporarily unavailable" }, 503, { "Cache-Control": "no-store" });
  }
}
