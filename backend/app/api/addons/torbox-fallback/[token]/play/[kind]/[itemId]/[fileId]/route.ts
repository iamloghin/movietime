import { readDb } from "@/lib/db";
import {
  addonCorsHeaders,
  addonJson,
  addonOptions,
  findProfileByAddonToken,
  requestTorboxLink,
  type TorboxKind,
} from "@/lib/torbox-fallback";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return addonOptions();
}

function clientIp(req: Request): string | null {
  const fwd = req.headers.get("x-forwarded-for");
  if (!fwd) return null;
  const first = fwd.split(",")[0].trim();
  return /^\d{1,3}(\.\d{1,3}){3}$/.test(first) ? first : null;
}

async function handle(req: Request, ctx: { params: Promise<{ token: string; kind: string; itemId: string; fileId: string }> }) {
  const { token, kind, itemId, fileId } = await ctx.params;
  if (kind !== "torrent" && kind !== "webdl" && kind !== "usenet") return addonJson({ error: "Not found" }, 404);
  const item = Number(itemId);
  const file = Number(fileId);
  if (!Number.isInteger(item) || !Number.isInteger(file) || item < 0 || file < 0) return addonJson({ error: "Not found" }, 404);

  const db = await readDb();
  const profile = findProfileByAddonToken(db, token);
  if (!profile || !profile.is_active) return addonJson({ error: "Not found" }, 404);
  const apiKey = profile.torbox_api_key || "";
  if (!apiKey) return addonJson({ error: "Not found" }, 404);

  const link = await requestTorboxLink(kind as TorboxKind, apiKey, item, file, clientIp(req));
  if (!link) return addonJson({ error: "Stream unavailable" }, 502);

  return new Response(null, {
    status: 302,
    headers: { ...addonCorsHeaders, Location: link, "Cache-Control": "no-store" },
  });
}

export const GET = handle;
export const HEAD = handle;
