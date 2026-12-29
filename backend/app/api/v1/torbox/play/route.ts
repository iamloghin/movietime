import { readDb } from "@/lib/db";
import { relayVideo } from "@/lib/torbox-relay";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

export async function GET(req: Request) {
  return relayVideo(req, await readDb());
}
export const HEAD = GET;
