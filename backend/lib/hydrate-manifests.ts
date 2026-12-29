import { findProfile, pluginsFor, readDb, updateDb } from "./db";
import { fetchAddonManifest, isLoopbackUrl, isUsableManifest } from "./manifest";
import { isTorboxFallbackPlugin, torboxManifest } from "./torbox-fallback";

export async function hydrateMissingManifests(rawId: string): Promise<void> {
  const db = await readDb();
  const profile = findProfile(db, rawId);
  if (!profile || !profile.is_active) return;

  const missing = pluginsFor(db, profile.user_profile_id, true).filter(
    (plugin) => !isUsableManifest(plugin.manifest) && !isLoopbackUrl(plugin.manifest_url),
  );
  // Keep the cached torbox-fallback manifest in sync with the current built-in manifest.
  const currentManifest = torboxManifest();
  const staleTorbox = pluginsFor(db, profile.user_profile_id).filter(
    (plugin) => isTorboxFallbackPlugin(plugin) && JSON.stringify(plugin.manifest ?? null) !== JSON.stringify(currentManifest),
  );
  if (staleTorbox.length) {
    const ids = new Set(staleTorbox.map((plugin) => plugin.id));
    await updateDb((next) => {
      for (const plugin of next.plugins) {
        if (ids.has(plugin.id)) plugin.manifest = currentManifest;
      }
    });
  }
  if (!missing.length) return;

  const settled = await Promise.allSettled(missing.map((plugin) => fetchAddonManifest(plugin.manifest_url)));
  const fetched = new Map<string, Record<string, unknown>>();
  settled.forEach((result, index) => {
    if (result.status === "fulfilled" && result.value) fetched.set(missing[index].id, result.value);
  });
  if (!fetched.size) return;

  await updateDb((next) => {
    for (const plugin of next.plugins) {
      const manifest = fetched.get(plugin.id);
      if (manifest && !isUsableManifest(plugin.manifest)) plugin.manifest = manifest;
    }
  });
}
