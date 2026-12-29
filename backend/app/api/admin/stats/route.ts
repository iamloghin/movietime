import { isAdmin } from "@/lib/auth";
import { readDb } from "@/lib/db";
import { json, options } from "@/lib/http";
import { buildStats } from "@/lib/stats";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return options();
}

export async function GET(req: Request) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const db = await readDb();
  return json(buildStats(db));
}
