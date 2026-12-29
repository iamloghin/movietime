import { manifestResponse, metadataOptions } from "@/lib/metadata-routes";

export const dynamic = "force-dynamic";
export const runtime = "nodejs";
export const maxDuration = 60;

export function OPTIONS() { return metadataOptions(); }

export async function GET() { return manifestResponse(null); }
export const HEAD = GET;
