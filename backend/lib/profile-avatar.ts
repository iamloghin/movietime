import type { ProfileAvatar } from "./types";

export const MAX_AVATAR_BYTES = 150 * 1024;
type Result<T> = { ok: true; value: T } | { ok: false; status: number; error: string };

export function validateDisplayName(value: unknown): Result<string> {
  if (typeof value !== "string") return { ok: false, status: 400, error: "display_name must be a string between 1 and 32 characters" };
  if (/[\p{Cc}\u2028\u2029]/u.test(value)) return { ok: false, status: 400, error: "display_name must not contain control characters" };
  const name = value.trim();
  const length = Array.from(name).length;
  if (length < 1 || length > 32) return { ok: false, status: 400, error: "display_name must be between 1 and 32 characters" };
  return { ok: true, value: name };
}

export function validateAvatar(value: unknown): Result<ProfileAvatar | null> {
  if (value === null) return { ok: true, value: null };
  const bad = { ok: false as const, status: 400, error: "avatar must be null, a preset, or a PNG, JPEG, or WebP base64 data URL" };
  if (!value || typeof value !== "object" || Array.isArray(value)) return bad;
  const a = value as Record<string, unknown>;
  if (a.kind === "preset") {
    if (typeof a.id !== "string" || !/^[a-z0-9_-]{1,32}$/.test(a.id)) {
      return { ok: false, status: 400, error: "avatar preset id must match ^[a-z0-9_-]{1,32}$" };
    }
    return { ok: true, value: { kind: "preset", id: a.id } };
  }
  if (a.kind !== "image") return bad;
  const url = a.data_url !== undefined ? a.data_url : a.dataUrl;
  if (typeof url !== "string") return bad;
  const m = /^data:image\/(png|jpeg|webp);base64,([A-Za-z0-9+/]*={0,2})$/.exec(url);
  if (!m || !m[2]) return bad;
  const b64 = m[2];
  if (b64.length % 4 !== 0) return bad;
  const decoded = Buffer.from(b64, "base64");
  if (decoded.toString("base64") !== b64) return bad;
  if (decoded.length > MAX_AVATAR_BYTES) {
    return { ok: false, status: 413, error: "avatar image must be at most 150 KB" };
  }
  return { ok: true, value: { kind: "image", data_url: url } };
}

export function publicAvatar(avatar: ProfileAvatar | null | undefined) {
  if (!avatar) return null;
  if (avatar.kind === "image") return { kind: "image" as const, data_url: avatar.data_url, dataUrl: avatar.data_url };
  return { kind: "preset" as const, id: avatar.id };
}

/** Accepts the object stored in JSON backups or the JSON text stored in SQL. */
export function storedAvatar(value: unknown): ProfileAvatar | null {
  if (typeof value === "string") {
    try { value = JSON.parse(value); } catch { return null; }
  }
  const parsed = validateAvatar(value ?? null);
  return parsed.ok ? parsed.value : null;
}
