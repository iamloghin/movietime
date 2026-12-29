import { isAdmin } from "@/lib/auth";
import { readDb } from "@/lib/db";
import { corsHeaders, json, options } from "@/lib/http";
import { dumpSql } from "@/lib/mutate";
import { readFile } from "node:fs/promises";
import path from "node:path";

export const dynamic = "force-dynamic";
export function OPTIONS() { return options(); }

export async function GET(req: Request) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const db = await readDb();
  let schema = "";
  try {
    schema = await readFile(path.join(process.cwd(), "schema.sql"), "utf8");
  } catch {
    schema = "-- schema.sql unavailable\n";
  }
  const day = new Date().toISOString().slice(0, 10);
  const body = schema.trim() + "\n\n" + dumpSql(db);
  return new Response(body, {
    status: 200,
    headers: {
      ...corsHeaders,
      "Content-Type": "application/sql; charset=utf-8",
      "Content-Disposition": `attachment; filename="movietime-dump-${day}.sql"`,
      "Cache-Control": "no-store",
    },
  });
}
