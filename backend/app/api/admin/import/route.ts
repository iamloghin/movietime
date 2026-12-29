import { isAdmin } from "@/lib/auth";
import { updateDb } from "@/lib/db";
import { json, options, readJson } from "@/lib/http";
import type { Database, HistoryItem, MissingSubtitleEvent, Plugin, Profile, Settings } from "@/lib/types";
import { MAX_MISSING_SUBTITLE_EVENTS } from "@/lib/missing-subtitles";
import { applyWatchStatus } from "@/lib/watch-status";
import { validateAvatar } from "@/lib/profile-avatar";
import { defaultSettings } from "@/lib/db";
import { RATING_SOURCES_ERROR, settingsRatingSources, validRatingSources } from "@/lib/rating-sources";
import { mergeSettings } from "@/lib/mutate";

export const dynamic = "force-dynamic";
export function OPTIONS() { return options(); }

function asArray<T>(value: unknown): T[] {
  return Array.isArray(value) ? (value as T[]) : [];
}

export async function POST(req: Request) {
  if (!(await isAdmin(req))) return json({ error: "Unauthorized" }, 401);
  let body: Record<string, unknown> = {};
  try {
    const parsed = await readJson(req);
    if (parsed && typeof parsed === "object" && !Array.isArray(parsed)) body = parsed as Record<string, unknown>;
  } catch {
    return json({ error: "Invalid JSON" }, 400);
  }
  const backup = (body.backup && typeof body.backup === "object" ? body.backup : body) as Record<string, unknown>;
  const mode = String(body.mode ?? "merge").toLowerCase() === "replace" ? "replace" : "merge";
  const incoming: Database = {
    version: 1,
    profiles: asArray<Profile>(backup.profiles),
    settings: asArray<Settings>(backup.settings).map((s) => {
      if (!s || typeof s !== "object") return s;
      const base = { ...defaultSettings(String(s.user_profile_id ?? "")), ...s };
      return mergeSettings(base, s as unknown as Record<string, unknown>);
    }),
    plugins: asArray<Plugin>(backup.plugins),
    history: asArray<HistoryItem>(backup.history).map((h) => (h && typeof h === "object" ? applyWatchStatus({ ...h }) : h)),
    missing_subtitle_events: [],
  };
  const incomingMissingRaw = backup.missing_subtitle_events ?? backup.missingSubtitleEvents;
  const incomingMissing = asArray<MissingSubtitleEvent>(incomingMissingRaw).filter(
    (e) => e && typeof e === "object" && typeof e.id === "string" && typeof e.user_profile_id === "string",
  );
  const hasMissing = Array.isArray(incomingMissingRaw);
  if (!incoming.profiles.length && !incoming.settings.length && !incoming.plugins.length && !incoming.history.length && !incomingMissing.length) {
    return json({ error: "Backup contains no profiles, settings, plugins, or history" }, 400);
  }

  for (const s of asArray<Settings>(backup.settings)) {
    if (!s || typeof s !== "object") continue;
    const raw = s as unknown as Record<string, unknown>;
    if (raw.rating_sources == null && raw.ratingSources == null) {
      delete raw.rating_sources;
      delete raw.ratingSources;
      continue;
    }
    if (typeof raw.rating_sources === "string") {
      try { raw.rating_sources = JSON.parse(raw.rating_sources); } catch { return json({ error: RATING_SOURCES_ERROR }, 400); }
    }
    const checked = settingsRatingSources(raw);
    if (checked.present && !validRatingSources(checked.value)) return json({ error: RATING_SOURCES_ERROR }, 400);
  }
  incoming.settings = asArray<Settings>(backup.settings).map((s) => {
    if (!s || typeof s !== "object") return s;
    return mergeSettings({ ...defaultSettings(String(s.user_profile_id ?? "")), ...s }, s);
  });

  for (const p of incoming.profiles) {
    if (!p || typeof p !== "object") return json({ error: "Invalid profile in backup" }, 400);
    let raw: unknown = p.avatar ?? null;
    if (typeof raw === "string") {
      try { raw = JSON.parse(raw); } catch { return json({ error: `Invalid avatar for profile ${p.user_profile_id}` }, 400); }
    }
    const checked = validateAvatar(raw);
    if (!checked.ok) return json({ error: `Invalid avatar for profile ${p.user_profile_id}: ${checked.error}` }, checked.status);
    if (!Object.prototype.hasOwnProperty.call(p, "avatar")) delete (p as { avatar?: unknown }).avatar;
    else p.avatar = checked.value;
  }

  const counts = await updateDb((db) => {
    // Exports never contain TorBox API keys, so keep the stored key/token when a backup omits them.
    const previous = new Map(db.profiles.map((p) => [p.user_profile_id.toUpperCase(), p]));
    incoming.profiles = incoming.profiles.map((p) => {
      const prev = previous.get(String(p.user_profile_id).toUpperCase());
      const next = { ...p };
      if (!Object.prototype.hasOwnProperty.call(p, "avatar")) next.avatar = mode === "merge" ? (prev?.avatar ?? null) : null;
      if ((next.torbox_api_key === undefined || next.torbox_api_key === null) && prev?.torbox_api_key) {
        next.torbox_api_key = prev.torbox_api_key;
      }
      if ((next.torbox_addon_token === undefined || next.torbox_addon_token === null) && prev?.torbox_addon_token) {
        next.torbox_addon_token = prev.torbox_addon_token;
      }
      return next;
    });
    if (mode === "replace") {
      db.profiles = incoming.profiles;
      db.settings = incoming.settings;
      db.plugins = incoming.plugins;
      db.history = incoming.history;
      if (hasMissing) db.missing_subtitle_events = incomingMissing;
    } else {
      for (const p of incoming.profiles) {
        const i = db.profiles.findIndex((x) => x.user_profile_id.toUpperCase() === String(p.user_profile_id).toUpperCase());
        if (i >= 0) db.profiles[i] = p;
        else db.profiles.push(p);
      }
      for (const s of incoming.settings) {
        const i = db.settings.findIndex((x) => x.user_profile_id.toUpperCase() === String(s.user_profile_id).toUpperCase());
        if (i >= 0) db.settings[i] = s;
        else db.settings.push(s);
      }
      for (const p of incoming.plugins) {
        const i = db.plugins.findIndex((x) => x.id === p.id);
        if (i >= 0) db.plugins[i] = p;
        else db.plugins.push(p);
      }
      for (const h of incoming.history) {
        const i = db.history.findIndex(
          (x) => x.user_profile_id.toUpperCase() === String(h.user_profile_id).toUpperCase() && x.item_id === h.item_id,
        );
        if (i >= 0) db.history[i] = h;
        else db.history.push(h);
      }
    }
    if (mode === "replace") {
      const retained = new Set(db.profiles.map((p) => String(p.user_profile_id).toUpperCase()));
      db.profile_secrets = (db.profile_secrets ?? []).filter((s) => retained.has(s.profile_id.toUpperCase()));
    }
    if (mode !== "replace") {
      if (!Array.isArray(db.missing_subtitle_events)) db.missing_subtitle_events = [];
      for (const e of incomingMissing) {
        const i = db.missing_subtitle_events.findIndex((x) => x.id === e.id);
        if (i >= 0) db.missing_subtitle_events[i] = e;
        else db.missing_subtitle_events.push(e);
      }
    }
    db.missing_subtitle_events = (db.missing_subtitle_events ?? [])
      .slice()
      .sort((a, b) => (b.created_at || "").localeCompare(a.created_at || ""))
      .slice(0, MAX_MISSING_SUBTITLE_EVENTS);
    return {
      missing_subtitle_events: db.missing_subtitle_events.length,
      profiles: db.profiles.length,
      settings: db.settings.length,
      plugins: db.plugins.length,
      history: db.history.length,
    };
  });

  return json({ ok: true, mode, counts });
}
