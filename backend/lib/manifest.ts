import type { Plugin } from "./types";

const FETCH_TIMEOUT_MS = 9000;

export function isLoopbackUrl(url: string): boolean {
  try {
    const parsed = new URL(url);
    const host = parsed.hostname.toLowerCase().replace(/^\[|\]$/g, "");
    return host === "localhost" || host === "127.0.0.1" || host === "::1" || host === "0.0.0.0";
  } catch {
    const lower = url.toLowerCase();
    return lower.includes("localhost") || lower.includes("127.0.0.1") || lower.includes("[::1]");
  }
}

export function isUsableManifest(value: unknown): value is Record<string, unknown> {
  if (!value || typeof value !== "object" || Array.isArray(value)) return false;
  const obj = value as Record<string, unknown>;
  const hasId = typeof obj.id === "string" && obj.id.trim().length > 0;
  const hasName = typeof obj.name === "string" && obj.name.trim().length > 0;
  return hasId || hasName;
}

export function manifestHasResources(value: unknown): boolean {
  if (!isUsableManifest(value)) return false;
  return Array.isArray((value as Record<string, unknown>).resources);
}

export async function fetchAddonManifest(manifestUrl: string): Promise<Record<string, unknown> | null> {
  if (!manifestUrl || isLoopbackUrl(manifestUrl)) return null;
  let parsed: URL;
  try {
    parsed = new URL(manifestUrl);
  } catch {
    return null;
  }
  if (parsed.protocol !== "http:" && parsed.protocol !== "https:") return null;

  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), FETCH_TIMEOUT_MS);
  try {
    const res = await fetch(manifestUrl, {
      method: "GET",
      headers: {
        "User-Agent": "Mozilla/5.0",
        Accept: "application/json",
      },
      signal: controller.signal,
      cache: "no-store",
      redirect: "follow",
    });
    if (!res.ok) return null;
    const data: unknown = await res.json();
    return isUsableManifest(data) ? data : null;
  } catch {
    return null;
  } finally {
    clearTimeout(timer);
  }
}

export async function attachManifests(plugins: Plugin[], previous: Plugin[] = []): Promise<Plugin[]> {
  const previousByUrl = new Map<string, Record<string, unknown>>();
  for (const plugin of previous) {
    if (isUsableManifest(plugin.manifest)) previousByUrl.set(plugin.manifest_url, plugin.manifest);
  }

  const settled = await Promise.allSettled(
    plugins.map(async (plugin) => {
      if (isUsableManifest(plugin.manifest)) return plugin;
      const kept = previousByUrl.get(plugin.manifest_url);
      if (kept) return { ...plugin, manifest: kept };
      const fetched = await fetchAddonManifest(plugin.manifest_url);
      return { ...plugin, manifest: fetched };
    }),
  );

  return settled.map((result, index) => (result.status === "fulfilled" ? result.value : plugins[index]));
}
