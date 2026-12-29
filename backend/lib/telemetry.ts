const SECRET_KEY = /(api[_-]?key|token|password|secret|auth|credential|debrid)/i;

export function looksLikeUrl(value: string): boolean {
  return /^[a-z][a-z0-9+.-]*:\/\//i.test(value.trim()) || value.includes("://");
}

function hostnameOf(value: string): string | null {
  try {
    const parsed = new URL(value.trim());
    return parsed.hostname || null;
  } catch {
    const match = value.match(/^[a-z][a-z0-9+.-]*:\/\/([^/?#]+)/i);
    if (!match) return null;
    return match[1].replace(/.*@/, "").replace(/:\d+$/, "") || null;
  }
}

function hasLongPathToken(value: string): boolean {
  try {
    const parsed = new URL(value.trim());
    return parsed.pathname.split("/").some((part) => part.length >= 20);
  } catch {
    return false;
  }
}

/** If a value is a URL with query params or long path tokens, keep the hostname only. */
export function sanitizeUrlField(value: string | null | undefined): string | null {
  if (value === null || value === undefined) return null;
  const text = String(value).trim();
  if (!text) return null;
  if (!looksLikeUrl(text)) return text;
  const host = hostnameOf(text);
  if (!host) return null;
  try {
    const parsed = new URL(text);
    if (parsed.search || parsed.hash || hasLongPathToken(text)) return host;
  } catch {
    if (text.includes("?") || text.includes("#")) return host;
  }
  return host;
}

export function sanitizeHost(value: string | null | undefined): string | null {
  if (value === null || value === undefined) return null;
  const text = String(value).trim();
  if (!text) return null;
  if (looksLikeUrl(text) || text.includes("/") || text.includes("?")) {
    return hostnameOf(text.includes("://") ? text : "https://" + text) || text.split("/")[0] || null;
  }
  return text;
}

export function sanitizeExtra(value: unknown, depth = 0): Record<string, unknown> | null {
  if (!value || typeof value !== "object" || Array.isArray(value) || depth > 3) return null;
  const out: Record<string, unknown> = {};
  for (const [key, raw] of Object.entries(value as Record<string, unknown>)) {
    if (SECRET_KEY.test(key)) continue;
    if (typeof raw === "string") {
      out[key] = sanitizeUrlField(raw);
    } else if (raw && typeof raw === "object" && !Array.isArray(raw)) {
      out[key] = sanitizeExtra(raw, depth + 1);
    } else if (Array.isArray(raw)) {
      out[key] = raw.map((item) => (typeof item === "string" ? sanitizeUrlField(item) : item)).slice(0, 50);
    } else {
      out[key] = raw;
    }
  }
  return out;
}

export function parseSeasonEpisode(videoId: string | null | undefined): { season: number | null; episode: number | null } {
  if (!videoId) return { season: null, episode: null };
  const match = videoId.match(/:(\d+):(\d+)$/);
  if (!match) return { season: null, episode: null };
  return { season: Number(match[1]), episode: Number(match[2]) };
}
