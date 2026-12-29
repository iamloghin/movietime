import { createHmac, timingSafeEqual } from "node:crypto";
import { cookies } from "next/headers";

export const ADMIN_COOKIE = "movietime_admin";

function adminPassword(): string | null {
  const value = process.env.MOVIETIME_ADMIN_PASSWORD;
  return value && value.length > 0 ? value : null;
}

function safeEqual(a: string, b: string): boolean {
  const left = Buffer.from(a);
  const right = Buffer.from(b);
  if (left.length !== right.length) {
    timingSafeEqual(left, left);
    return false;
  }
  return timingSafeEqual(left, right);
}

export function sessionToken(password: string): string {
  return createHmac("sha256", password).update("movietime-admin-session-v1").digest("hex");
}

export function passwordMatches(candidate: string): boolean {
  const password = adminPassword();
  if (!password) return false;
  return safeEqual(candidate.trim(), password.trim());
}

export async function isAdmin(req: Request): Promise<boolean> {
  const password = adminPassword();
  if (!password) return false;
  const header = req.headers.get("authorization") || "";
  if (header.toLowerCase().startsWith("bearer ")) {
    const token = header.slice(7).trim();
    if (safeEqual(token, password) || safeEqual(token, sessionToken(password))) return true;
  }
  const jar = await cookies();
  const cookie = jar.get(ADMIN_COOKIE)?.value;
  if (cookie && safeEqual(cookie, sessionToken(password))) return true;
  return false;
}
