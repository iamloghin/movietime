import { storageKind } from "@/lib/db";
import { json, options } from "@/lib/http";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return options();
}

export function GET() {
  return json({ ok: true, db: storageKind(), version: "1.0.0" });
}
