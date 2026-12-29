import { json, options } from "./http";
import { META_MANIFEST, PersonError, getEnrichedMeta, getPerson, getReviews, profileCredentials, type MetaType } from "./metadata";

export const metadataOptions = () => options();

function parseId(raw: string): string | null {
  let id = raw || "";
  try { id = decodeURIComponent(id); } catch { return null; }
  if (id.endsWith(".json")) id = id.slice(0, -5);
  return /^tt\d{1,20}$/.test(id) ? id : null;
}
function parseType(raw: string): MetaType | null {
  return raw === "movie" || raw === "series" ? raw : null;
}

export async function manifestResponse(profileId: string | null): Promise<Response> {
  try {
    if (profileId !== null && !(await profileCredentials(profileId))) return json({ error: "Profile not found" }, 404);
    return json(META_MANIFEST, 200, { "Cache-Control": "private, max-age=3600" });
  } catch {
    return json({ error: "Unable to load metadata addon" }, 503);
  }
}

export async function metaResponse(req: Request, typeRaw: string, idRaw: string, profileId: string | null): Promise<Response> {
  const type = parseType(typeRaw);
  const id = parseId(idRaw);
  if (!type || !id) return json({ error: "Expected movie or series and an IMDb id" }, 400);
  try {
    const requested = profileId ?? (req.headers.get("X-MovieTime-Profile")?.trim() || new URL(req.url).searchParams.get("profile")?.trim() || null);
    const profile = requested !== null ? await profileCredentials(requested) : null;
    if (requested !== null && !profile) return json({ error: "Profile not found" }, 404);
    const data = await getEnrichedMeta(type, id, profile?.id ?? null, profile?.credentials ?? null);
    return json(data, 200, { "Cache-Control": "private, max-age=300", "CDN-Cache-Control": "no-store", "Vercel-CDN-Cache-Control": "no-store" });
  } catch {
    return json({ error: "Unable to load metadata" }, 502);
  }
}

export async function reviewsResponse(req: Request, typeRaw: string, idRaw: string): Promise<Response> {
  const url = new URL(req.url);
  const requested = req.headers.get("X-MovieTime-Profile")?.trim() || url.searchParams.get("profile")?.trim() || "";
  try {
    const profile = requested ? await profileCredentials(requested) : null;
    if (!profile) {
      return json({ error: "A valid profile id is required (X-MovieTime-Profile header or ?profile=)" }, 401,
        { "Cache-Control": "no-store", "CDN-Cache-Control": "no-store", "Vercel-CDN-Cache-Control": "no-store" });
    }
    const type = parseType(typeRaw);
    const id = parseId(idRaw);
    if (!type || !id) return json({ error: "Expected movie or series and an IMDb id" }, 400);
    const data = await getReviews(type, id, profile.id, profile.credentials);
    return json(data, 200, { "Cache-Control": "private, max-age=300", "CDN-Cache-Control": "no-store", "Vercel-CDN-Cache-Control": "no-store" });
  } catch {
    return json({ error: "Unable to load reviews" }, 502);
  }
}

export async function personResponse(req: Request, rawId: string): Promise<Response> {
  const url = new URL(req.url);
  const requested = req.headers.get("X-MovieTime-Profile")?.trim() || url.searchParams.get("profile")?.trim() || "";
  const noStore = { "Cache-Control": "no-store", "CDN-Cache-Control": "no-store", "Vercel-CDN-Cache-Control": "no-store" };
  try {
    const profile = requested ? await profileCredentials(requested) : null;
    if (!profile) {
      return json({ error: "A valid profile id is required (X-MovieTime-Profile header or ?profile=)" }, 401, noStore);
    }
    let id = "";
    try { id = decodeURIComponent(rawId || ""); } catch { id = ""; }
    if (!/^(?:[1-9]\d{0,9}|nm\d{1,20})$/.test(id)) {
      return json({ error: "Expected a TMDB person id or an IMDb person id (nm…)" }, 400, noStore);
    }
    const data = await getPerson(id, profile.id, profile.credentials);
    return json(data, 200, { "Cache-Control": "private, max-age=300", "CDN-Cache-Control": "no-store", "Vercel-CDN-Cache-Control": "no-store" });
  } catch (err) {
    if (err instanceof PersonError) return json({ error: err.message }, err.status, noStore);
    return json({ error: "Unable to load person details" }, 502, noStore);
  }
}
