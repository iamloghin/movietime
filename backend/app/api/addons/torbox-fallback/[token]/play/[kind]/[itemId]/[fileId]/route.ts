import { activatePlayback, allowedDelivery, redeemPlayback, sessionActive } from "@/lib/torbox-permit";
import { libraryVideos } from "@/lib/torbox-library";
import { listAllTorboxItems } from "@/lib/torbox-fallback";
import { readDb, updateDb } from "@/lib/db";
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
  const scoped = token.startsWith("d1.");
  const id = [kind,itemId,fileId].join(":");
  const profile = scoped ? redeemPlayback(db,token,id,req) : findProfileByAddonToken(db, token);
  if (!profile || !profile.is_active) return addonJson({ error: "Not found" }, 404);
  const apiKey = profile.torbox_api_key || "";
  if (!apiKey) return addonJson({ error: "Not found" }, 404);

  if (scoped) {
    const list = await listAllTorboxItems(apiKey);
    if (!list.ok || !libraryVideos(list.items).some(video=>video.id===id))
      return new Response(null,{status:404,headers:{"Cache-Control":"private, no-store"}});
    const destination = await requestTorboxLink(kind,apiKey,item,file,clientIp(req),"discover");
    if (!destination || !allowedDelivery(destination,apiKey))
      return new Response(null,{status:502,headers:{"Cache-Control":"private, no-store"}});
    // A HEAD probe cannot convert an unused startup permit into a session.
    if (req.method==="GET" && !sessionActive(profile,token)) {
      const started=await updateDb(current=>activatePlayback(current,token,id,req));
      if (!started) return new Response(null,{status:404,headers:{"Cache-Control":"private, no-store"}});
    }
    return new Response(null,{status:302,headers:{
      Location:new URL(destination).href,"Cache-Control":"private, no-store",
      "Referrer-Policy":"no-referrer","X-Content-Type-Options":"nosniff",
    }});
  }
  const link = await requestTorboxLink(kind as TorboxKind, apiKey, item, file, clientIp(req));
  if (!link) return addonJson({ error: "Stream unavailable" }, 502);

  return new Response(null, {
    status: 302,
    headers: { ...addonCorsHeaders, Location: link, "Cache-Control": "no-store" },
  });
}

export const GET = handle;
export const HEAD = handle;
