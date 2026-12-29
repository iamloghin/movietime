import { readDb } from "@/lib/db";
import { findProfileByAddonToken, listAllTorboxItems, requestTorboxLink, torboxStatus, type TorboxKind } from "@/lib/torbox-fallback";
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
  if (!result.ok) return reply({}, 502);
  const videos = libraryVideos(result.items);
  if ("play" in data) {
    const video = videos.find(v => v.id === data.play);
    if (!video) return reply({}, 404);
    const [kind, item, file] = video.id.split(":");
    const ip = req.headers.get("x-forwarded-for")?.split(",")[0].trim();
    const url = await requestTorboxLink(kind as TorboxKind, profile.torbox_api_key, Number(item), Number(file), ip);
    if (!url || !url.startsWith("https://") || url.includes(profile.torbox_api_key)) return reply({}, 502);
    return reply({ url });
  }
  const offset = data.offset ?? 0;
  if (!Number.isSafeInteger(offset) || offset < 0) return reply({}, 400);
  return reply({ files: videos.slice(offset, offset + 40), total: videos.length });
}
