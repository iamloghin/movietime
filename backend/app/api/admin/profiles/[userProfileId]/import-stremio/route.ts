import { isAdmin } from "@/lib/auth";
import { findProfile, newId, nowIso, pluginsFor, readDb, updateDb } from "@/lib/db";
import { json, options, readJson } from "@/lib/http";
import { publicPlugin } from "@/lib/serialize";
import type { Plugin } from "@/lib/types";
import { fetchAddonManifest, isUsableManifest, manifestHasResources } from "@/lib/manifest";

export const dynamic = "force-dynamic";

export function OPTIONS() {
  return options();
}

type ImportedAddon = {
  transportUrl: string;
  name: string;
  manifest: Record<string, unknown> | null;
};

function asRecord(value: unknown): Record<string, unknown> {
  return value && typeof value === "object" && !Array.isArray(value) ? (value as Record<string, unknown>) : {};
}

function stremioErrorMessage(payload: unknown, fallback: string): string {
  const root = asRecord(payload);
  const err = root.error;
  if (typeof err === "string" && err.trim()) return err.trim();
  const errObj = asRecord(err);
  if (typeof errObj.message === "string" && errObj.message.trim()) return errObj.message.trim();
  if (typeof root.message === "string" && root.message.trim()) return root.message.trim();
  return fallback;
}

async function stremioPost(path: string, body: Record<string, unknown>): Promise<{ ok: boolean; status: number; payload: unknown }> {
  const res = await fetch("https://api.strem.io" + path, {
    method: "POST",
    headers: { "Content-Type": "application/json", Accept: "application/json" },
    body: JSON.stringify(body),
    cache: "no-store",
  });
  let payload: unknown = null;
  try {
    payload = await res.json();
  } catch {
    payload = null;
  }
  return { ok: res.ok, status: res.status, payload };
}

function mapAddons(addons: unknown): { mapped: ImportedAddon[]; skipped: number } {
  if (!Array.isArray(addons)) return { mapped: [], skipped: 0 };
  const mapped: ImportedAddon[] = [];
  let skipped = 0;
  for (const item of addons) {
    const addon = asRecord(item);
    const transportUrl = typeof addon.transportUrl === "string" ? addon.transportUrl : "";
    if (!transportUrl) {
      skipped++;
      continue;
    }
    const manifest = asRecord(addon.manifest);
    const manifestName = typeof manifest.name === "string" ? manifest.name.trim() : "";
    const transportName = typeof addon.transportName === "string" ? addon.transportName.trim() : "";
    const storedManifest = addon.manifest && typeof addon.manifest === "object" && !Array.isArray(addon.manifest)
      ? (addon.manifest as Record<string, unknown>)
      : null;
    mapped.push({
      transportUrl,
      name: manifestName || transportName || "Addon",
      manifest: isUsableManifest(storedManifest) ? storedManifest : null,
    });
  }
  return { mapped, skipped };
}

export async function POST(req: Request, ctx: { params: Promise<{ userProfileId: string }> }) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  const { userProfileId } = await ctx.params;

  let body: Record<string, unknown> = {};
  try {
    const parsed = await readJson(req);
    body = asRecord(parsed);
  } catch {
    return json({ error: "Invalid JSON" }, 400);
  }

  const email = typeof body.email === "string" ? body.email.trim() : "";
  const password = typeof body.password === "string" ? body.password : "";
  let authKey = typeof body.authKey === "string" ? body.authKey.trim() : "";
  const mode = String(body.mode ?? "merge").toLowerCase() === "replace" ? "replace" : "merge";

  const existing = await readDb();
  const profile = findProfile(existing, userProfileId);
  if (!profile) return json({ error: "Profile not found" }, 404);

  if (!authKey) {
    if (!email || !password) {
      return json({ error: "Enter a Stremio email and password, or paste a Stremio authKey." }, 400);
    }
    let login;
    try {
      login = await stremioPost("/api/login", { type: "Login", email, password, facebook: false });
    } catch {
      return json({ error: "Could not reach Stremio to log in." }, 400);
    }
    const result = asRecord(asRecord(login.payload).result);
    const key = typeof result.authKey === "string" ? result.authKey.trim() : "";
    if (!login.ok || asRecord(login.payload).error || !key) {
      return json({ error: stremioErrorMessage(login.payload, "Stremio login failed. Check the email and password.") }, 400);
    }
    authKey = key;
  }

  let collection;
  try {
    collection = await stremioPost("/api/addonCollectionGet", {
      type: "AddonCollectionGet",
      authKey,
      update: true,
    });
  } catch {
    return json({ error: "Could not reach Stremio to fetch addons." }, 400);
  }
  const collectionResult = asRecord(asRecord(collection.payload).result);
  if (!collection.ok || asRecord(collection.payload).error || !Array.isArray(collectionResult.addons)) {
    return json({ error: stremioErrorMessage(collection.payload, "Could not fetch addons from Stremio.") }, 400);
  }

  const { mapped, skipped: invalidCount } = mapAddons(collectionResult.addons);
  const manifestFetches = await Promise.allSettled(
    mapped.map(async (addon) => {
      if (manifestHasResources(addon.manifest)) return addon.manifest;
      const fetched = await fetchAddonManifest(addon.transportUrl);
      return fetched ?? addon.manifest;
    }),
  );
  manifestFetches.forEach((result, index) => {
    if (result.status === "fulfilled") mapped[index].manifest = result.value ?? null;
  });
  const at = nowIso();

  const saved = await updateDb((db) => {
    const target = findProfile(db, userProfileId);
    if (!target) return null;
    const current = pluginsFor(db, target.user_profile_id);
    let importedCount = 0;
    let skippedCount = invalidCount;
    let next: Plugin[];

    if (mode === "replace") {
      next = mapped.map((addon, index) => ({
        id: newId(),
        user_profile_id: target.user_profile_id,
        manifest_url: addon.transportUrl,
        manifest: addon.manifest,
        name: addon.name,
        enabled: true,
        sort_order: index,
        created_at: at,
        updated_at: at,
      }));
      importedCount = next.length;
    } else {
      next = current.map((plugin) => ({ ...plugin }));
      const present = new Set(next.map((plugin) => plugin.manifest_url));
      for (const addon of mapped) {
        if (present.has(addon.transportUrl)) {
          const existingPlugin = next.find((plugin) => plugin.manifest_url === addon.transportUrl);
          if (existingPlugin && !isUsableManifest(existingPlugin.manifest) && addon.manifest) {
            existingPlugin.manifest = addon.manifest;
          }
          skippedCount++;
          continue;
        }
        present.add(addon.transportUrl);
        next.push({
          id: newId(),
          user_profile_id: target.user_profile_id,
          manifest_url: addon.transportUrl,
          manifest: addon.manifest,
          name: addon.name,
          enabled: true,
          sort_order: next.length,
          created_at: at,
          updated_at: at,
        });
        importedCount++;
      }
      next = next.map((plugin, index) => ({ ...plugin, sort_order: index }));
    }

    db.plugins = db.plugins.filter((plugin) => plugin.user_profile_id.toUpperCase() !== target.user_profile_id.toUpperCase());
    db.plugins.push(...next);
    target.updated_at = at;
    const plugins = pluginsFor(db, target.user_profile_id).map(publicPlugin);
    return { importedCount, skippedCount, totalPlugins: plugins.length, plugins };
  });

  if (!saved) return json({ error: "Profile not found" }, 404);
  return json({ ok: true, ...saved });
}
