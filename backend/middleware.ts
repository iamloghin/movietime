import { NextResponse, type NextRequest } from "next/server";
import { findProfile, isValidProfileId, readDb } from "@/lib/db";

export const runtime = "nodejs";

export const config = { matcher: ["/api/v1/ratings"] };

const NO_STORE = {
  "Cache-Control": "no-store",
  "CDN-Cache-Control": "no-store",
  "Vercel-CDN-Cache-Control": "no-store",
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Headers": "Content-Type, Authorization, X-MovieTime-Profile",
};

function deny(message: string) {
  return NextResponse.json({ error: message }, { status: 401, headers: NO_STORE });
}

/**
 * /api/v1/ratings is CDN-cached (the body is public rating data), and a CDN hit never reaches the
 * route handler. So the profile check runs here, before the cache, on every request.
 */
export async function middleware(req: NextRequest) {
  if (req.method === "OPTIONS") return NextResponse.next();
  const raw = req.headers.get("x-movietime-profile")?.trim() || req.nextUrl.searchParams.get("profile")?.trim() || "";
  if (!raw) return deny("A valid profile id is required (X-MovieTime-Profile header or ?profile=)");
  let id = "";
  try {
    id = decodeURIComponent(raw).trim().toUpperCase();
  } catch {
    id = "";
  }
  if (!isValidProfileId(id)) return deny("A valid profile id is required (X-MovieTime-Profile header or ?profile=)");
  try {
    const db = await readDb();
    const profile = findProfile(db, id);
    if (!profile || !profile.is_active) return deny("A valid profile id is required (X-MovieTime-Profile header or ?profile=)");
  } catch {
    return NextResponse.json({ error: "Unable to validate profile" }, { status: 503, headers: NO_STORE });
  }
  return NextResponse.next();
}
