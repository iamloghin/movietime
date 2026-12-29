import { isAdmin } from "@/lib/auth";
import { readDb } from "@/lib/db";
import { corsHeaders, json, options } from "@/lib/http";

export const dynamic = "force-dynamic";
export function OPTIONS() { return options(); }

export async function GET(req: Request) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const db = await readDb();
  const day = new Date().toISOString().slice(0, 10);
  const payload = {
    format: "movietime-backup",
    version: 1,
    exportedAt: new Date().toISOString(),
    // TorBox API keys are intentionally omitted from exports.
    profiles: db.profiles.map(({ torbox_api_key: _omit, ...rest }) => ({ ...rest, avatar: rest.avatar ?? null })),
    settings: db.settings,
    plugins: db.plugins,
    history: db.history,
    missing_subtitle_events: db.missing_subtitle_events ?? [],
  };
  return new Response(JSON.stringify(payload, null, 2), {
    status: 200,
    headers: {
      ...corsHeaders,
      "Content-Type": "application/json",
      "Content-Disposition": `attachment; filename="movietime-backup-${day}.json"`,
      "Cache-Control": "no-store",
    },
  });
}
