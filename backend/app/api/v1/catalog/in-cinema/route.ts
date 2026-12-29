import { json, options } from "@/lib/http";
import { getInCinema } from "@/lib/in-cinema";

export const dynamic = "force-dynamic";

const CACHE = "public, s-maxage=3600, stale-while-revalidate=21600";

export function OPTIONS() {
  return options();
}

export async function GET() {
  try {
    const { payload, cache } = await getInCinema();
    return json(payload, 200, { "Cache-Control": CACHE, "CDN-Cache-Control": CACHE, "Vercel-CDN-Cache-Control": CACHE, "X-Cache": cache });
  } catch {
    return json({ title: "În cinema", updatedAt: new Date().toISOString(), metas: [], error: "Catalog temporarily unavailable" }, 503, {
      "Cache-Control": "no-store",
    });
  }
}

