import { createCipheriv, createDecipheriv, randomBytes } from "node:crypto";
import { findProfile, isValidProfileId, nowIso, readDb, updateDb } from "./db";
import { json } from "./http";
import { SECRET_PROVIDERS, isSecretProvider, type SecretProvider } from "./secret-providers";
import type { Database, ProfileSecret } from "./types";

function masterKey(): Buffer {
  const raw = process.env.SECRETS_ENC_KEY?.trim() ?? "";
  let key: Buffer;
  if (/^[a-fA-F0-9]{64}$/.test(raw)) key = Buffer.from(raw, "hex");
  else if (/^[A-Za-z0-9+/_-]{43}=?$/.test(raw)) key = Buffer.from(raw, "base64");
  else key = Buffer.alloc(0);
  if (key.length !== 32) throw new Error("Secret encryption is not configured");
  return key;
}

function aad(profileId: string, provider: SecretProvider): Buffer {
  return Buffer.from(JSON.stringify(["movietime-profile-secret-v1", profileId.toUpperCase(), provider]), "utf8");
}

export function encryptSecret(profileId: string, provider: SecretProvider, value: string): ProfileSecret {
  const id = profileId.toUpperCase();
  const iv = randomBytes(12);
  const cipher = createCipheriv("aes-256-gcm", masterKey(), iv, { authTagLength: 16 });
  cipher.setAAD(aad(id, provider));
  const ciphertext = Buffer.concat([cipher.update(value, "utf8"), cipher.final()]);
  return {
    profile_id: id,
    provider,
    ciphertext: ciphertext.toString("base64"),
    iv: iv.toString("base64"),
    tag: cipher.getAuthTag().toString("base64"),
    updated_at: nowIso(),
  };
}

export function decryptSecret(secret: ProfileSecret): string {
  const iv = Buffer.from(secret.iv, "base64");
  const tag = Buffer.from(secret.tag, "base64");
  if (iv.length !== 12 || tag.length !== 16) throw new Error("Invalid encrypted secret");
  const decipher = createDecipheriv("aes-256-gcm", masterKey(), iv, { authTagLength: 16 });
  decipher.setAAD(aad(secret.profile_id, secret.provider));
  decipher.setAuthTag(tag);
  return Buffer.concat([decipher.update(Buffer.from(secret.ciphertext, "base64")), decipher.final()]).toString("utf8");
}

export function maskSecret(value: string): { last4: string | null; masked: string } {
  const chars = Array.from(value);
  // Very short values would be almost fully exposed by showing four characters.
  if (chars.length <= 8) return { last4: null, masked: "••••" };
  const last4 = chars.slice(-4).join("");
  return { last4, masked: "••••" + last4 };
}

function findSecret(db: Database, profileId: string, provider: SecretProvider): ProfileSecret | undefined {
  return (db.profile_secrets ?? []).find((s) => s.profile_id.toUpperCase() === profileId.toUpperCase() && s.provider === provider);
}

function describeSecret(secret: ProfileSecret | undefined, provider: SecretProvider) {
  if (!secret) return { provider, present: false, last4: null, masked: null, updated_at: null };
  try {
    return { provider, present: true, ...maskSecret(decryptSecret(secret)), updated_at: secret.updated_at };
  } catch {
    return { provider, present: true, last4: null, masked: "••••", updated_at: secret.updated_at };
  }
}

function normalizeProfileId(raw: string): string | null {
  try {
    const id = decodeURIComponent(raw || "").trim().toUpperCase();
    return isValidProfileId(id) ? id : null;
  } catch {
    return null;
  }
}

export async function resolveProfileSecret(rawProfile: string | null, provider: SecretProvider): Promise<{ value: string; quotaId: string } | null> {
  if (!rawProfile) return null;
  const id = normalizeProfileId(rawProfile);
  if (!id) return null;
  try {
    const db = await readDb();
    const profile = findProfile(db, id);
    if (!profile || !profile.is_active) return null;
    const secret = findSecret(db, profile.user_profile_id, provider);
    if (!secret) return null;
    return {
      value: decryptSecret(secret),
      quotaId: profile.user_profile_id.toUpperCase() + ":" + provider + ":" + secret.iv,
    };
  } catch {
    // Never log decryption or storage errors with request data.
    return null;
  }
}

function profileError(db: Database, rawId: string, admin: boolean): { response: Response } | { id: string } {
  const id = normalizeProfileId(rawId);
  const p = id ? findProfile(db, id) : undefined;
  if (!p) return { response: json({ error: "Profile not found" }, 404) };
  if (!admin && !p.is_active) return { response: json({ error: "Profile is disabled" }, 403) };
  return { id: p.user_profile_id.toUpperCase() };
}

export async function listSecrets(rawId: string, admin = false): Promise<Response> {
  try {
    const db = await readDb();
    const p = profileError(db, rawId, admin);
    if ("response" in p) return p.response;
    const secrets = (Object.keys(SECRET_PROVIDERS) as SecretProvider[]).map((provider) =>
      describeSecret(findSecret(db, p.id, provider), provider));
    return json({ secrets });
  } catch {
    return json({ error: "Unable to read profile secrets" }, 503);
  }
}

export async function putSecret(req: Request, rawId: string, provider: string, admin = false): Promise<Response> {
  if (!isSecretProvider(provider)) return json({ error: "Unsupported secret provider" }, 400);
  let body: unknown;
  try {
    const text = await req.text();
    if (text.length > 16384) return json({ error: "Secret is too large" }, 413);
    body = JSON.parse(text);
  } catch {
    return json({ error: "Invalid JSON" }, 400);
  }
  if (!body || typeof body !== "object" || Array.isArray(body)) return json({ error: "Request body must be a JSON object" }, 400);
  const raw = (body as Record<string, unknown>).value;
  if (typeof raw !== "string" || !raw.trim()) return json({ error: "value must be a non-empty string" }, 400);
  const value = raw.trim();
  if (value.length > 4096 || Array.from(value).some((c) => c.charCodeAt(0) < 32 || c.charCodeAt(0) === 127)) return json({ error: "Invalid secret value" }, 400);
  if (provider === "refract" && (!value.startsWith("rfk_") || value.length <= 4)) {
    return json({ error: "Refract key must start with rfk_" }, 400);
  }
  try {
    masterKey();
  } catch {
    return json({ error: "Secret encryption is not configured" }, 503);
  }
  try {
    return await updateDb((db) => {
      const p = profileError(db, rawId, admin);
      if ("response" in p) return p.response;
      const secret = encryptSecret(p.id, provider, value);
      db.profile_secrets = (db.profile_secrets ?? []).filter((s) =>
        !(s.profile_id.toUpperCase() === p.id && s.provider === provider));
      db.profile_secrets.push(secret);
      return json({ secrets: [describeSecret(secret, provider)] });
    });
  } catch {
    return json({ error: "Unable to save profile secret" }, 503);
  }
}

export async function deleteSecret(rawId: string, provider: string, admin = false): Promise<Response> {
  if (!isSecretProvider(provider)) return json({ error: "Unsupported secret provider" }, 400);
  try {
    return await updateDb((db) => {
      const p = profileError(db, rawId, admin);
      if ("response" in p) return p.response;
      db.profile_secrets = (db.profile_secrets ?? []).filter((s) =>
        !(s.profile_id.toUpperCase() === p.id && s.provider === provider));
      return json({ secrets: [describeSecret(undefined, provider)] });
    });
  } catch {
    return json({ error: "Unable to delete profile secret" }, 503);
  }
}
