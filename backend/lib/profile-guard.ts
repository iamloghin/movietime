import {
  canonicalId,
  findProfile,
  isValidProfileId,
  nowIso,
  updateDb,
} from "@/lib/db";
import { json } from "@/lib/http";
import type { Database, Profile } from "@/lib/types";

export async function withActiveProfile(
  rawId: string,
  fn: (db: Database, profile: Profile) => Promise<Response> | Response,
  opts?: { touch?: boolean },
): Promise<Response> {
  const id = canonicalId(rawId);
  if (!isValidProfileId(id)) return json({ error: "Profile not found" }, 404);

  let response: Response | null = null;
  await updateDb(async (db) => {
    const profile = findProfile(db, id);
    if (!profile) {
      response = json({ error: "Profile not found" }, 404);
      return;
    }
    if (!profile.is_active) {
      response = json({ error: "Profile is disabled" }, 403);
      return;
    }
    if (opts?.touch) {
      profile.last_seen_at = nowIso();
    }
    response = await fn(db, profile);
  });
  return response ?? json({ error: "Profile not found" }, 404);
}
