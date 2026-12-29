import { json, options } from "@/lib/http";
import { resolveProfileSecret } from "@/lib/profile-secrets";
import { findProfile, isValidProfileId, readDb } from "@/lib/db";
import { checkRatingsRateLimit, getRatings, parseRatingIds } from "@/lib/ratings";

export const dynamic = "force-dynamic";
export const runtime = "nodejs";
export const maxDuration = 30;

const CACHE = "public, s-maxage=3600, stale-while-revalidate=86400";

export function OPTIONS() { return options(); }

async function validRatingsProfile(req: Request, params: URLSearchParams): Promise<string | null> {
  const raw = req.headers.get("X-MovieTime-Profile")?.trim() || params.get("profile")?.trim() || "";
  if (!raw) return null;
  let id = "";
  try {
    id = decodeURIComponent(raw).trim().toUpperCase();
  } catch {
    return null;
  }
  if (!isValidProfileId(id)) return null;
  try {
    const db = await readDb();
    const found = findProfile(db, id);
    return found && found.is_active ? found.user_profile_id.toUpperCase() : null;
  } catch {
    return null;
  }
}

export async function GET(req: Request) {
  const params = new URL(req.url).searchParams;
  const parsed = parseRatingIds(params.get("ids"));
  if (!parsed.ok) return json({ error: parsed.error }, 400);
  if (params.getAll("ids").length > 1) return json({ error: "Provide a single comma-separated ids parameter" }, 400);

  // Ratings are for MovieTime profiles only (MDBList free tier is personal/household use).
  const profile = await validRatingsProfile(req, params);
  if (!profile) {
    return json({ error: "A valid profile id is required (X-MovieTime-Profile header or ?profile=)" }, 401, {
      "Cache-Control": "no-store", "CDN-Cache-Control": "no-store", "Vercel-CDN-Cache-Control": "no-store",
    });
  }

  const retry = checkRatingsRateLimit(req);
  if (retry) return json({ error: "Too many requests" }, 429, { "Retry-After": String(retry) });

  const { items, degraded, cached, keyless } = await getRatings(
    parsed.ids,
    () => resolveProfileSecret(profile, "mdblist"),
  );
  // Do not let a fallback-only response hide richer ratings from another profile.
  // Full results are public and shared across all profiles.
  const cache = keyless || degraded ? "no-store" : CACHE;
  return json({ items }, 200, {
    "Cache-Control": cache,
    "CDN-Cache-Control": cache,
    "Vercel-CDN-Cache-Control": cache,
    "X-Cache": cached ? "HIT" : "MISS",
  });
}
