import { readDb } from "@/lib/db";
import {
  addonJson,
  addonOptions,
  buildStreams,
  fetchCinemeta,
  findCandidates,
  findProfileByAddonToken,
  listAllTorboxItems,
  parseStreamId,
  resolveTmdbToImdb,
} from "@/lib/torbox-fallback";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return addonOptions();
}

export async function GET(_req: Request, ctx: { params: Promise<{ token: string; type: string; id: string }> }) {
  const { token, type, id } = await ctx.params;
  const empty = () => addonJson({ streams: [] });

  const db = await readDb();
  const profile = findProfileByAddonToken(db, token);
  if (!profile) return addonJson({ error: "Not found" }, 404);
  if (!profile.is_active) return empty();

  const apiKey = profile.torbox_api_key || "";
  if (!apiKey) return empty();

  const req = parseStreamId(type, id);
  if (!req) return empty();

  const metaType = req.type === "series" ? "series" : "movie";
  if (!req.imdbId && req.tmdbId) {
    const resolved = await resolveTmdbToImdb(metaType, req.tmdbId);
    if (!resolved) return empty();
    req.imdbId = resolved;
  }
  const [meta, list] = await Promise.all([fetchCinemeta(metaType, req.imdbId), listAllTorboxItems(apiKey)]);
  if (!meta || !list.ok) return empty();

  const candidates = findCandidates(list.items, req, meta);
  return addonJson({ streams: buildStreams(candidates, token) });
}
