import { NextResponse } from "next/server";
import { ADMIN_COOKIE, isAdmin, passwordMatches, sessionToken } from "@/lib/auth";
import { json, options, readJson } from "@/lib/http";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return options();
}

export async function GET(req: Request) {
  const ok = await isAdmin(req);
  return json({ authenticated: ok }, ok ? 200 : 401);
}

export async function POST(req: Request) {
  let body: unknown = {};
  try {
    body = await readJson(req);
  } catch {
    return json({ error: "Invalid JSON" }, 400);
  }
  const password = body && typeof body === "object" ? String((body as Record<string, unknown>).password ?? "") : "";
  if (!passwordMatches(password)) return json({ error: "Invalid password" }, 401);
  const res = NextResponse.json({ ok: true });
  res.cookies.set(ADMIN_COOKIE, sessionToken(password), {
    httpOnly: true,
    sameSite: "lax",
    secure: process.env.NODE_ENV === "production",
    path: "/",
    maxAge: 60 * 60 * 24 * 30,
  });
  return res;
}

export async function DELETE() {
  const res = NextResponse.json({ ok: true });
  res.cookies.set(ADMIN_COOKIE, "", { httpOnly: true, path: "/", maxAge: 0 });
  return res;
}
