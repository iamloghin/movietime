import { playbackTicket } from "@/lib/torbox-relay";
import { readDb } from "@/lib/db";
import { findProfileByAddonToken, listAllTorboxItems, resolveTorboxLink, torboxStatus, type TorboxKind } from "@/lib/torbox-fallback";
import { libraryVideos } from "@/lib/torbox-library";

function reply(body: object, status = 200) {
  return Response.json(body, { status, headers: { "Cache-Control": "private, no-store" } });
}

export async function POST(req: Request) {
  const bearer = /^Bearer ([a-f0-9]{48})$/.exec(req.headers.get("authorization") || "");
  if (!bearer) return reply({}, 401);
  const db = await readDb();
  const profile = findProfileByAddonToken(db, bearer[1]);
  if (!profile?.is_active || !profile.torbox_api_key ||
      profile.user_profile_id.toUpperCase() !== req.headers.get("x-movietime-profile")?.toUpperCase() ||
      !torboxStatus(db, profile).torbox_library_enabled) return reply({}, 403);

  const data = await req.json().catch(() => null);
  if (!data || typeof data !== "object") return reply({}, 400);
  const result = await listAllTorboxItems(profile.torbox_api_key);
  if (!result.ok) {
    console.warn("torbox.library", { stage: "list", status: result.status });
    return reply({ error: "list_unavailable" }, 502);
  }
  const videos = libraryVideos(result.items);
  if ("play" in data) {
    const video = videos.find(v => v.id === data.play);
    if (!video) return reply({}, 404);
    const [kind, item, file] = video.id.split(":");
    const ip = req.headers.get("x-forwarded-for")?.split(",")[0].trim();
    const link = await resolveTorboxLink(kind as TorboxKind, profile.torbox_api_key, Number(item), Number(file), ip);
    if (!link.ok) {
      // Only bounded diagnostics. Never log IDs, request URLs, upstream bodies or exceptions.
      console.warn("torbox.library", { stage: "requestdl", kind, status: link.status, reason: link.reason, shape: link.shape, hostClass: link.hostClass, scheme: link.scheme, rejection: link.rejection });
      const status = link.status === 429 ? 429 : link.status === 404 ? 404 : link.reason === "timeout" ? 504 : 502;
      return reply({ error: link.reason }, status);
    }
    if ("relay" in link) {
      const url = playbackTicket(profile, link.relay);
      console.info("torbox.library", {stage:"requestdl",kind,reason:"credential_present",mode:url?"relay":"ticket_failed"});
      return url ? reply({url}) : reply({error:"ticket_failed"},502);
    }
    return reply({ url: link.url });
  }
  const offset = data.offset ?? 0;
  if (!Number.isSafeInteger(offset) || offset < 0) return reply({}, 400);
  return reply({ files: videos.slice(offset, offset + 40), total: videos.length });
}
