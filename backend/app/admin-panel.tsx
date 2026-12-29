"use client";

import { useEffect, useMemo, useState } from "react";
import ProfileSecretsPanel from "./profile-secrets-panel";
import RefractSyncPanel from "./refract-sync-panel";
import { defaultRatingSources, RATING_SOURCE_LABELS } from "../lib/rating-sources";

type Avatar = { kind: "preset"; id: string } | { kind: "image"; data_url: string } | null;

function ProfileAvatar({ avatar, name, large = false }: { avatar?: Avatar; name?: string; large?: boolean }) {
  const cls = "profile-avatar" + (large ? " large" : "");
  if (avatar?.kind === "image" && typeof avatar.data_url === "string" && /^data:image\/(png|jpeg|webp);base64,/.test(avatar.data_url)) {
    return <img className={cls} src={avatar.data_url} alt={name ? `${name} avatar` : "Avatar"} />;
  }
  if (avatar?.kind === "preset") {
    return <span className="badge avatar-preset" title={`Preset avatar: ${avatar.id}`}>{avatar.id}</span>;
  }
  const initial = Array.from((name || "?").trim())[0]?.toUpperCase() || "?";
  return <span className={cls + " initial"} aria-hidden="true">{initial}</span>;
}

type Profile = {
  user_profile_id: string;
  display_name: string;
  avatar?: Avatar;
  is_active: boolean;
  allow_user_plugin_edits: boolean;
  notes: string;
  last_seen_at: string | null;
};

type Settings = {
  interface_language: string;
  preferred_subtitle_languages: string[];
  only_preferred_subtitles: boolean;
  continuous_subtitle_autosync: boolean;
  default_audio_language: string;
  subtitles_size: number | null;
  subtitles_offset: number | null;
  subtitles_text_color?: string | null;
  subtitles_background_color?: string | null;
  subtitles_outline_color?: string | null;
  subtitles_bold?: boolean | null;
  subtitles_background_enabled?: boolean | null;
  subtitles_background_style?: string | null;
  subtitles_background_opacity?: number | null;
  autoplay_next: boolean;
  binge_watching: boolean;
  hardware_decoding: boolean;
  rating_sources?: string[];
  extra_settings: Record<string, unknown>;
};

type Plugin = {
  id: string;
  manifest_url: string;
  name: string;
  enabled: boolean;
  sort_order: number;
};

type HistoryItem = {
  item_id: string;
  item_type: string;
  name: string;
  poster?: string;
  video_id?: string | null;
  time_offset: number;
  duration: number;
  watched: string | boolean | null;
  watch_status?: "completed" | "in_progress" | "not_started" | null;
  completed?: boolean | null;
  times_watched?: number | null;
  flagged_watched?: boolean | null;
  in_library: boolean;
  last_watched_at?: string | null;
  updated_at: string;
  season?: number | null;
  episode?: number | null;
  subtitle_lang?: string | null;
  subtitle_label?: string | null;
  subtitle_source?: string | null;
  subtitle_delay?: number | null;
  subtitle_sync_mode?: string | null;
  audio_lang?: string | null;
  audio_track?: string | null;
  source_name?: string | null;
  source_addon?: string | null;
  source_quality?: string | null;
  source_host?: string | null;
  device_platform?: string | null;
  device_name?: string | null;
  app_version?: string | null;
  watch_count?: number | null;
  first_watched_at?: string | null;
};

type TorboxFallback = {
  has_torbox_api_key: boolean;
  torbox_key_last4?: string | null;
  torbox_addon_enabled: boolean;
  torbox_library_enabled?: boolean;
  trusted_redirect?: boolean;
  torbox_manifest_url?: string | null;
};
type Detail = { profile: Profile; settings: Settings; plugins: Plugin[]; history: HistoryItem[]; torbox_fallback?: TorboxFallback };
type Tab = "profile" | "plugins" | "settings" | "history" | "backup";

async function api(path: string, init?: RequestInit) {
  const res = await fetch(path, { ...init, credentials: "include" });
  const type = res.headers.get("content-type") || "";
  const data = type.includes("application/json") ? await res.json() : await res.text();
  return { res, data };
}

export default function AdminPanel() {
  const [authed, setAuthed] = useState<boolean | null>(null);
  const [password, setPassword] = useState("");
  const [loginError, setLoginError] = useState("");
  const [profiles, setProfiles] = useState<Profile[]>([]);
  const [selected, setSelected] = useState<string>("");
  const [detail, setDetail] = useState<Detail | null>(null);
  const [tab, setTab] = useState<Tab>("profile");
  const [query, setQuery] = useState("");
  const [notice, setNotice] = useState("");
  const [error, setError] = useState("");
  const [newId, setNewId] = useState("");
  const [newName, setNewName] = useState("");
  const [pluginUrl, setPluginUrl] = useState("");
  const [cloneFrom, setCloneFrom] = useState("");
  const [extraText, setExtraText] = useState("{}");
  const [langsText, setLangsText] = useState("ron, eng");
  const [importMode, setImportMode] = useState<"merge" | "replace">("merge");
  const [importPreview, setImportPreview] = useState("");
  const [importPayload, setImportPayload] = useState<unknown>(null);
  const [view, setView] = useState<"stats" | "profiles" | "missing">("stats");
  const [missing, setMissing] = useState<any>(null);
  const [missingProfile, setMissingProfile] = useState("");
  const [missingPlatform, setMissingPlatform] = useState("");
  const [missingReason, setMissingReason] = useState("");
  const [missingAction, setMissingAction] = useState("");
  const [missingQuery, setMissingQuery] = useState("");
  const [missingBusy, setMissingBusy] = useState(false);
  const [stats, setStats] = useState<any>(null);
  const [historyFilter, setHistoryFilter] = useState<"all" | "progress" | "completed" | "not_started" | "movies" | "series">("all");
  const [historyQuery, setHistoryQuery] = useState("");
  const [stremioOpen, setStremioOpen] = useState(false);
  const [stremioEmail, setStremioEmail] = useState("");
  const [stremioPassword, setStremioPassword] = useState("");
  const [stremioAuthKey, setStremioAuthKey] = useState("");
  const [stremioMode, setStremioMode] = useState<"merge" | "replace">("merge");
  const [stremioBusy, setStremioBusy] = useState(false);
  const [stremioError, setStremioError] = useState("");
  const [stremioSuccess, setStremioSuccess] = useState("");
  const [torboxKey, setTorboxKey] = useState("");
  const [torboxBusy, setTorboxBusy] = useState(false);
  const [torboxError, setTorboxError] = useState("");
  const [torboxSuccess, setTorboxSuccess] = useState("");


  async function loadStats() {
    const { res, data } = await api("/api/admin/stats");
    if (res.ok) setStats(data);
  }

  function dash(value: unknown) {
    if (value === null || value === undefined || value === "") return "—";
    return String(value);
  }

  function formatClock(msValue: number) {
    const total = Math.max(0, Math.round((msValue || 0) / 1000));
    const h = Math.floor(total / 3600);
    const m = Math.floor((total % 3600) / 60);
    const sec = total % 60;
    return [h, m, sec].map((n) => String(n).padStart(2, "0")).join(":");
  }

  function formatWatch(seconds: number) {
    const total = Math.max(0, Math.round(seconds || 0));
    const h = Math.floor(total / 3600);
    const m = Math.floor((total % 3600) / 60);
    return h + "h " + m + "m";
  }

  function relativeTime(iso?: string | null) {
    if (!iso) return "—";
    const t = Date.parse(iso);
    if (!Number.isFinite(t)) return iso;
    const diff = Date.now() - t;
    const min = Math.round(diff / 60000);
    if (min < 1) return "just now";
    if (min < 60) return min + "m ago";
    const hr = Math.round(min / 60);
    if (hr < 48) return hr + "h ago";
    return new Date(t).toLocaleString();
  }

  function statusOf(item: HistoryItem): "completed" | "in_progress" | "not_started" {
    if (item.watch_status === "completed" || item.watch_status === "in_progress" || item.watch_status === "not_started") return item.watch_status;
    if (completedItem(item)) return "completed";
    return item.time_offset > 0 ? "in_progress" : "not_started";
  }

  function statusBadge(status: string) {
    if (status === "completed") return <span className="badge status-completed">Completed</span>;
    if (status === "in_progress") return <span className="badge status-progress">In Progress</span>;
    return <span className="badge status-none">Not Started</span>;
  }

  function subtitleSummary(st: Settings) {
    const enabled = st.subtitles_background_enabled;
    const style = st.subtitles_background_style || (enabled === false ? "none" : null);
    const styleLabel = style ? style.replace(/[-_]/g, " ").replace(/\b\w/g, (c) => c.toUpperCase()) : "Not set";
    return { enabled, style, styleLabel };
  }

  function subtitlePreview(st: Settings) {
    const size = st.subtitles_size ?? 100;
    const bg = st.subtitles_background_enabled === false || st.subtitles_background_style === "none"
      ? "transparent"
      : (st.subtitles_background_color || (st.subtitles_background_enabled ? "rgba(0,0,0,0.6)" : "transparent"));
    const outline = st.subtitles_outline_color;
    return (
      <div className="sub-preview">
        <span
          className="sub-preview-text"
          style={{
            fontSize: Math.max(12, Math.min(40, 18 * size / 100)) + "px",
            color: st.subtitles_text_color || "#FFFFFF",
            fontWeight: st.subtitles_bold ? 800 : 500,
            background: bg,
            textShadow: outline ? `-1px -1px 0 ${outline}, 1px -1px 0 ${outline}, -1px 1px 0 ${outline}, 1px 1px 0 ${outline}` : "0 1px 2px #000",
            transform: st.subtitles_offset ? `translateY(${-Math.max(-20, Math.min(20, st.subtitles_offset))}px)` : undefined,
          }}
        >
          Aa Subtitrare exemplu
        </span>
      </div>
    );
  }

  function subtitleAppearanceCard(st: Settings, compact: boolean) {
    const sum = subtitleSummary(st);
    const unset = st.subtitles_size == null && st.subtitles_text_color == null && st.subtitles_background_color == null && st.subtitles_background_enabled == null && st.subtitles_background_style == null;
    return (
      <section className="card sub-appearance">
        <div className="row" style={{ justifyContent: "space-between" }}>
          <h2>Subtitle Appearance</h2>
          {unset ? <span className="badge status-none">Not synced yet</span> : null}
        </div>
        {subtitlePreview(st)}
        <div className="detail-grid">
          <div><span className="muted">Size</span><div>{st.subtitles_size == null ? "Not set" : st.subtitles_size + "%"}</div></div>
          <div><span className="muted">Vertical offset</span><div>{st.subtitles_offset == null ? "Not set" : String(st.subtitles_offset)}</div></div>
          <div><span className="muted">Text color</span><div className="row"><span className="swatch" style={{ background: st.subtitles_text_color || "transparent" }} />{st.subtitles_text_color || "Not set"}</div></div>
          <div><span className="muted">Bold</span><div>{st.subtitles_bold == null ? "Not set" : st.subtitles_bold ? "Yes" : "No"}</div></div>
          <div><span className="muted">Outline color</span><div className="row"><span className="swatch" style={{ background: st.subtitles_outline_color || "transparent" }} />{st.subtitles_outline_color || "Not set"}</div></div>
          <div><span className="muted">Background</span><div>{sum.enabled == null ? "Not set" : sum.enabled ? "With Background" : "Without Background"}</div></div>
          <div><span className="muted">Background Type</span><div>{sum.styleLabel}</div></div>
          <div><span className="muted">Background color</span><div className="row"><span className="swatch" style={{ background: st.subtitles_background_color || "transparent" }} />{st.subtitles_background_color || "Not set"}</div></div>
          <div><span className="muted">Background opacity</span><div>{st.subtitles_background_opacity == null ? "Not set" : st.subtitles_background_opacity + "%"}</div></div>
        </div>
        {compact ? <button className="btn" onClick={() => setTab("settings")}>Edit subtitle appearance</button> : null}
      </section>
    );
  }

  function completedItem(item: HistoryItem) {
    if (item.watch_status === "completed" || item.completed === true) return true;
    if (item.watch_status === "in_progress" || item.watch_status === "not_started") return false;
    if (item.watched === true) return true;
    if (typeof item.watched === "string" && ["true", "1", "yes", "watched"].includes(item.watched.toLowerCase())) return true;
    return item.duration > 0 && item.time_offset / item.duration >= 0.9;
  }

  function episodeLabel(item: { season?: number | null; episode?: number | null; video_id?: string | null; episode_badge?: string | null }) {
    if (item.episode_badge) return item.episode_badge;
    if (item.season != null && item.episode != null) {
      return "S" + String(item.season).padStart(2, "0") + "E" + String(item.episode).padStart(2, "0");
    }
    const match = (item.video_id || "").match(/:(\d+):(\d+)$/);
    if (!match) return "";
    return "S" + match[1].padStart(2, "0") + "E" + match[2].padStart(2, "0");
  }

  async function refreshList(prefer?: string) {
    const { res, data } = await api("/api/admin/profiles");
    if (res.status === 401) {
      setAuthed(false);
      return;
    }
    const list = (data.profiles || []) as Profile[];
    setProfiles(list);
    const next = prefer || selected || list[0]?.user_profile_id || "";
    if (next) setSelected(next);
  }

  async function loadDetail(id: string) {
    if (!id) {
      setDetail(null);
      return;
    }
    const { res, data } = await api("/api/admin/profiles/" + encodeURIComponent(id));
    if (!res.ok) {
      setError(data.error || "Could not load profile");
      return;
    }
    setDetail(data);
    setExtraText(JSON.stringify(data.settings?.extra_settings ?? {}, null, 2));
    setLangsText((data.settings?.preferred_subtitle_languages || []).join(", "));
  }

  useEffect(() => {
    api("/api/admin/login").then(({ res }) => {
      setAuthed(res.ok);
      if (res.ok) {
      refreshList();
      loadStats();
    }
    });
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  useEffect(() => {
    if (authed && selected) loadDetail(selected);
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [authed, selected]);

  const filtered = useMemo(() => {
    const q = query.trim().toLowerCase();
    if (!q) return profiles;
    return profiles.filter((p) => p.user_profile_id.toLowerCase().includes(q) || (p.display_name || "").toLowerCase().includes(q));
  }, [profiles, query]);

  async function login(e: React.FormEvent) {
    e.preventDefault();
    setLoginError("");
    const { res, data } = await api("/api/admin/login", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ password }),
    });
    if (!res.ok) {
      setLoginError(data.error || "Invalid password");
      return;
    }
    setPassword("");
    setAuthed(true);
    await refreshList();
    await loadStats();
  }

  async function logout() {
    await api("/api/admin/login", { method: "DELETE" });
    setAuthed(false);
    setDetail(null);
  }

  function flash(msg: string) {
    setNotice(msg);
    setError("");
  }

  async function createProfile() {
    const { res, data } = await api("/api/admin/profiles", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ user_profile_id: newId || undefined, display_name: newName || undefined }),
    });
    if (!res.ok) {
      setError(data.error || "Could not create profile");
      return;
    }
    setNewId("");
    setNewName("");
    flash("Profile created: " + data.profile.user_profile_id);
    await refreshList(data.profile.user_profile_id);
  }

  async function saveProfile() {
    if (!detail) return;
    const { res, data } = await api("/api/admin/profiles/" + encodeURIComponent(detail.profile.user_profile_id), {
      method: "PATCH",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify((({ avatar: _avatar, ...rest }) => rest)(detail.profile)),
    });
    if (!res.ok) {
      setError(data.error || "Save failed");
      return;
    }
    flash("Profile saved");
    await refreshList(detail.profile.user_profile_id);
    await loadDetail(detail.profile.user_profile_id);
  }

  async function clearAvatar() {
    if (!detail) return;
    const { res, data } = await api("/api/admin/profiles/" + encodeURIComponent(detail.profile.user_profile_id), {
      method: "PATCH",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ avatar: null }),
    });
    if (!res.ok) {
      setError(data.error || "Could not clear avatar");
      return;
    }
    setDetail({ ...detail, profile: { ...detail.profile, avatar: null } });
    flash("Avatar cleared");
    await refreshList(detail.profile.user_profile_id);
  }

  async function deleteProfile() {
    if (!detail) return;
    if (!confirm("Delete profile " + detail.profile.user_profile_id + "?")) return;
    const { res, data } = await api("/api/admin/profiles/" + encodeURIComponent(detail.profile.user_profile_id), { method: "DELETE" });
    if (!res.ok) {
      setError(data.error || "Delete failed");
      return;
    }
    setSelected("");
    setDetail(null);
    flash("Profile deleted");
    await refreshList();
  }

  async function savePlugins(plugins: Plugin[]) {
    if (!detail) return;
    const { res, data } = await api("/api/admin/profiles/" + encodeURIComponent(detail.profile.user_profile_id) + "/plugins", {
      method: "PUT",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ plugins }),
    });
    if (!res.ok) {
      setError(data.error || "Plugin update failed");
      return;
    }
    setDetail({ ...detail, plugins: data.plugins });
    flash("Plugins saved");
  }

  async function addPlugin(url: string, name: string) {
    if (!detail || !url) return;
    const { res, data } = await api("/api/admin/profiles/" + encodeURIComponent(detail.profile.user_profile_id) + "/plugins", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ manifest_url: url, name }),
    });
    if (!res.ok) {
      setError(data.error || "Could not add plugin");
      return;
    }
    setPluginUrl("");
    setDetail({ ...detail, plugins: data.plugins });
    flash("Plugin added");
  }

  async function clonePlugins() {
    if (!detail || !cloneFrom) return;
    const { res, data } = await api("/api/admin/profiles/" + encodeURIComponent(detail.profile.user_profile_id) + "/plugins", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ clone_from: cloneFrom }),
    });
    if (!res.ok) {
      setError(data.error || "Clone failed");
      return;
    }
    setDetail({ ...detail, plugins: data.plugins });
    flash("Plugins cloned");
  }

  function movePlugin(index: number, dir: -1 | 1) {
    if (!detail) return;
    const next = detail.plugins.slice();
    const target = index + dir;
    if (target < 0 || target >= next.length) return;
    const tmp = next[index];
    next[index] = next[target];
    next[target] = tmp;
    savePlugins(next.map((p, i) => ({ ...p, sort_order: i })));
  }

  async function saveSettings() {
    if (!detail) return;
    let extra: Record<string, unknown> = {};
    try {
      extra = JSON.parse(extraText || "{}");
    } catch {
      setError("Extra settings must be valid JSON");
      return;
    }
    const langs = langsText.split(/[\s,]+/).map((s) => s.trim()).filter(Boolean).slice(0, 3);
    const { res, data } = await api("/api/admin/profiles/" + encodeURIComponent(detail.profile.user_profile_id) + "/settings", {
      method: "PUT",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ ...detail.settings, preferred_subtitle_languages: langs, extra_settings: extra }),
    });
    if (!res.ok) {
      setError(data.error || "Settings save failed");
      return;
    }
    setDetail({ ...detail, settings: data.settings });
    flash("Settings saved");
  }


  async function importFromStremio() {
    if (!detail || stremioBusy) return;
    setStremioBusy(true);
    setStremioError("");
    setStremioSuccess("");
    try {
      const payload: Record<string, string> = { mode: stremioMode };
      if (stremioAuthKey.trim()) payload.authKey = stremioAuthKey.trim();
      else {
        payload.email = stremioEmail.trim();
        payload.password = stremioPassword;
      }
      const { res, data } = await api(
        "/api/admin/profiles/" + encodeURIComponent(detail.profile.user_profile_id) + "/import-stremio",
        {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify(payload),
        },
      );
      setStremioPassword("");
      setStremioAuthKey("");
      if (!res.ok) {
        setStremioError((data && data.error) || "Stremio import failed");
        return;
      }
      const count = Number(data.importedCount || 0);
      setStremioSuccess("Imported " + count + (count === 1 ? " addon" : " addons"));
      await loadDetail(detail.profile.user_profile_id);
    } catch {
      setStremioError("Stremio import failed");
    } finally {
      setStremioBusy(false);
    }
  }

  async function saveTorboxFallback() {
    if (!detail || torboxBusy) return;
    const key = torboxKey.trim();
    if (!key && !detail.torbox_fallback?.has_torbox_api_key) {
      setTorboxError("Paste your TorBox API key first.");
      return;
    }
    setTorboxBusy(true);
    setTorboxError("");
    setTorboxSuccess("");
    try {
      const { res, data } = await api(
        "/api/admin/profiles/" + encodeURIComponent(detail.profile.user_profile_id) + "/torbox-fallback",
        {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ torbox_api_key: key || undefined, torbox_library_enabled: detail.torbox_fallback?.torbox_library_enabled === true, trusted_redirect: detail.torbox_fallback?.trusted_redirect === true }),
        },
      );
      setTorboxKey("");
      if (!res.ok) {
        setTorboxError((data && data.error) || "Could not save TorBox fallback");
        return;
      }
      if (data.torbox_ok) {
        const n = Number(data.ready_items ?? 0);
        setTorboxSuccess("Enabled as last-resort addon. " + n + (n === 1 ? " ready item" : " ready items") + " found in your TorBox account.");
      } else {
        setTorboxSuccess("Saved and enabled, but the TorBox check failed: " + (data.torbox_error || "unknown error"));
      }
      await loadDetail(detail.profile.user_profile_id);
    } catch {
      setTorboxError("Could not save TorBox fallback");
    } finally {
      setTorboxBusy(false);
    }
  }

  async function clearTorboxFallback() {
    if (!detail || torboxBusy) return;
    if (!confirm("Disable torbox-fallback and clear the saved TorBox API key for " + detail.profile.user_profile_id + "?")) return;
    setTorboxBusy(true);
    setTorboxError("");
    setTorboxSuccess("");
    try {
      const { res, data } = await api(
        "/api/admin/profiles/" + encodeURIComponent(detail.profile.user_profile_id) + "/torbox-fallback",
        { method: "DELETE", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ clear_key: true }) },
      );
      setTorboxKey("");
      if (!res.ok) {
        setTorboxError((data && data.error) || "Could not disable TorBox fallback");
        return;
      }
      setTorboxSuccess("torbox-fallback disabled and key cleared.");
      await loadDetail(detail.profile.user_profile_id);
    } catch {
      setTorboxError("Could not disable TorBox fallback");
    } finally {
      setTorboxBusy(false);
    }
  }

  async function loadMissing(overrides?: Partial<{ profile: string; platform: string; reason: string; action: string; q: string }>) {
    const f = {
      profile: overrides?.profile ?? missingProfile,
      platform: overrides?.platform ?? missingPlatform,
      reason: overrides?.reason ?? missingReason,
      action: overrides?.action ?? missingAction,
      q: overrides?.q ?? missingQuery,
    };
    const params = new URLSearchParams();
    if (f.profile) params.set("profile", f.profile);
    if (f.platform) params.set("platform", f.platform);
    if (f.reason) params.set("reason", f.reason);
    if (f.action) params.set("action", f.action);
    if (f.q.trim()) params.set("q", f.q.trim());
    params.set("limit", "500");
    setMissingBusy(true);
    const { res, data } = await api("/api/admin/subtitle-missing?" + params.toString());
    setMissingBusy(false);
    if (!res.ok) {
      setError((data && data.error) || "Could not load missing subtitle log");
      return;
    }
    setMissing(data);
  }

  async function deleteMissingEvent(id: string) {
    const { res, data } = await api("/api/admin/subtitle-missing?id=" + encodeURIComponent(id), { method: "DELETE" });
    if (!res.ok) {
      setError((data && data.error) || "Could not delete event");
      return;
    }
    flash("Event deleted");
    await loadMissing();
    await loadStats();
  }

  async function clearMissingEvents() {
    const scope = missingProfile ? " for " + missingProfile : "";
    if (!confirm("Clear the missing subtitles debug log" + scope + "?")) return;
    const qs = missingProfile ? "?profile=" + encodeURIComponent(missingProfile) : "";
    const { res, data } = await api("/api/admin/subtitle-missing" + qs, { method: "DELETE" });
    if (!res.ok) {
      setError((data && data.error) || "Could not clear log");
      return;
    }
    flash("Cleared " + (data.deleted ?? 0) + " events");
    await loadMissing();
    await loadStats();
  }

  function openMissingLog() {
    setView("missing");
    loadMissing();
  }

  function labelize(value: unknown) {
    const text = String(value ?? "").trim();
    if (!text) return "—";
    return text.replace(/_/g, " ");
  }

  function localTime(iso?: string | null) {
    if (!iso) return "—";
    const t = Date.parse(iso);
    if (!Number.isFinite(t)) return iso;
    return new Date(t).toLocaleString();
  }

  async function clearHistory(itemId?: string) {
    if (!detail) return;
    const qs = itemId ? "?item_id=" + encodeURIComponent(itemId) : "";
    const { res, data } = await api("/api/admin/profiles/" + encodeURIComponent(detail.profile.user_profile_id) + "/history" + qs, { method: "DELETE" });
    if (!res.ok) {
      setError(data.error || "Could not update history");
      return;
    }
    setDetail({ ...detail, history: data.history });
    flash(itemId ? "History item deleted" : "History cleared");
  }

  async function download(path: string, filename: string) {
    const res = await fetch(path, { credentials: "include" });
    if (!res.ok) {
      setError("Export failed");
      return;
    }
    const blob = await res.blob();
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = filename;
    a.click();
    URL.revokeObjectURL(url);
    flash("Download started");
  }

  async function onImportFile(file: File) {
    const text = await file.text();
    try {
      const parsed = JSON.parse(text);
      const backup = parsed.backup || parsed;
      setImportPayload(parsed);
      setImportPreview(
        "Profiles: " + (backup.profiles?.length || 0) +
        " · Settings: " + (backup.settings?.length || 0) +
        " · Plugins: " + (backup.plugins?.length || 0) +
        " · History: " + (backup.history?.length || 0),
      );
      setError("");
    } catch {
      setImportPayload(null);
      setError("That file is not valid JSON");
    }
  }

  async function runImport() {
    if (!importPayload) return;
    const { res, data } = await api("/api/admin/import", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ mode: importMode, backup: importPayload }),
    });
    if (!res.ok) {
      setError(data.error || "Import failed");
      return;
    }
    flash("Import " + data.mode + " complete");
    await refreshList();
    if (selected) await loadDetail(selected);
  }

  if (authed === null) {
    return <div className="login-wrap"><p className="muted">Loading MovieTime…</p></div>;
  }

  if (!authed) {
    return (
      <div className="login-wrap">
        <form className="card login-card" onSubmit={login}>
          <div className="brand"><img className="brand-logo" src="/movietime-logo.png" alt="MovieTime" width={44} height={44} /><h1>Movie<span>Time</span></h1></div>
          <h2>Admin Panel</h2>
          <p className="muted">Enter the admin password to manage profiles, plugins, settings, and backups.</p>
          <label htmlFor="pw">Admin password</label>
          <input id="pw" type="password" value={password} onChange={(e) => setPassword(e.target.value)} autoFocus />
          {loginError ? <p className="error">{loginError}</p> : null}
          <div className="row" style={{ marginTop: 14 }}>
            <button className="btn primary" type="submit">Sign in</button>
          </div>
        </form>
      </div>
    );
  }

  return (
    <div className="shell">
      <header className="topbar">
        <div className="brand">
          <img className="brand-logo" src="/movietime-logo.png" alt="MovieTime" width={36} height={36} />
          <h1>Movie<span>Time</span></h1>
          <span className="muted">Admin</span>
        </div>
        <div className="row">
          <button className={"btn" + (view === "stats" ? " primary" : "")} onClick={() => { setView("stats"); loadStats(); }}>Stats Overview</button>
          <button className={"btn" + (view === "profiles" ? " primary" : "")} onClick={() => setView("profiles")}>Profiles</button>
          <button className={"btn" + (view === "missing" ? " primary" : "")} onClick={openMissingLog}>Missing Subtitles</button>
          <button className="btn" onClick={logout}>Log out</button>
        </div>
      </header>

      {view === "stats" ? (
        <main className="main stats-main">
          {notice ? <p className="notice">{notice}</p> : null}
          {error ? <p className="error">{error}</p> : null}
          <div className="kpi-grid">
            <div className="card kpi"><span className="muted">Active Profiles</span><strong>{stats?.totals?.activeProfiles ?? "—"}</strong><small className="muted">{stats?.totals?.activeLast24h ?? 0} seen in 24h · {stats?.totals?.activeLast7d ?? 0} in 7d</small></div>
            <div className="card kpi" title="Cumulative watched playback time across all titles, including earlier episodes of a series, plus the known duration of completed titles."><span className="muted">Total Watch Time</span><strong>{formatWatch(stats?.totals?.totalWatchTimeSeconds ?? 0)}</strong></div>
            <div className="card kpi"><span className="muted">Currently In Progress</span><strong>{stats?.totals?.totalInProgressCount ?? "—"}</strong></div>
            <div className="card kpi"><span className="muted">Completed Titles</span><strong>{stats?.totals?.totalCompletedCount ?? "—"}</strong><small className="muted">{stats?.totals?.totalNotStartedCount ?? 0} not started</small></div>
            <button type="button" className="card kpi kpi-link" onClick={openMissingLog}>
              <span className="muted">Missing Subtitles</span>
              <strong>{stats?.totals?.missing_subtitles_count ?? 0}</strong>
              <small className="muted">{stats?.totals?.missing_subtitles_last_24h ?? 0} in 24h · {stats?.totals?.missing_subtitles_last_7d ?? 0} in 7d · open debug log</small>
            </button>
          </div>

          <section className="card">
            <h2>Profiles</h2>
            <div className="leaderboard">
              {(stats?.profiles || []).map((p: any) => (
                <button key={p.user_profile_id} className="leader-row" onClick={() => { setSelected(p.user_profile_id); setTab("history"); setView("profiles"); }}>
                  <div>
                    <strong className="profile-name"><ProfileAvatar avatar={p.avatar} name={p.display_name || p.user_profile_id} />{p.display_name || p.user_profile_id}</strong>
                    <div className="muted">{p.user_profile_id} · {p.lastTitle || "No history yet"}</div>
                  </div>
                  <div className="leader-meta">
                    <span>{formatWatch(p.totalWatchTimeSeconds)}</span>
                    <span>{p.inProgressCount} in progress</span>
                    <span>{p.completedCount} completed</span>
                    <span>{p.notStartedCount ?? 0} not started</span>
                  </div>
                </button>
              ))}
            </div>
          </section>

          <section className="card">
            <h2>Live Recent Activity</h2>
            {(stats?.totals?.recentActivity || []).length === 0 ? <p className="muted">No playback activity yet.</p> : null}
            {(stats?.totals?.recentActivity || []).map((ev: any, idx: number) => (
              <div className="activity" key={ev.user_profile_id + ev.item_id + idx}>
                <div className="row" style={{ justifyContent: "space-between" }}>
                  <strong className="profile-name"><ProfileAvatar avatar={ev.avatar} name={ev.display_name} />{ev.display_name} · {ev.title}{ev.episode_badge ? " · " + ev.episode_badge : ""}</strong>
                  <span className="row">{statusBadge(ev.status)}<span className="muted">{relativeTime(ev.updated_at)}</span></span>
                </div>
                <div className={"progress" + (ev.status === "completed" ? " done" : "")}><span style={{ width: (ev.status === "completed" ? 100 : Math.max(0, Math.min(100, ev.progress_percent || 0))) + "%" }} /></div>
                <div className="muted">{ev.status === "completed" ? "Completed" : ev.status === "not_started" ? "Not started" : (ev.progress_percent || 0) + "% · " + formatClock(ev.time_offset) + " / " + formatClock(ev.duration) + " · " + formatWatch((ev.remaining_ms || 0) / 1000) + " left"} · {dash(ev.subtitle_lang)} · {dash(ev.source_addon || ev.source_name)} · {dash(ev.device_name || ev.device_platform)}</div>
              </div>
            ))}
          </section>

          <div className="breakdown-grid">
            {[
              ["Top Subtitle Languages", stats?.totals?.topSubtitleLangs],
              ["Top Sources", stats?.totals?.topSources],
              ["Top Quality", stats?.totals?.topSourceQualities],
              ["Platforms", stats?.totals?.deviceBreakdown],
            ].map(([title, rows]: any) => (
              <section className="card" key={title}>
                <h3>{title}</h3>
                {(!rows || rows.length === 0) ? <p className="muted">—</p> : rows.map((row: any) => (
                  <div className="pill-row" key={row.name}>
                    <span className="pill">{row.name}</span>
                    <span className="muted">{row.count}</span>
                  </div>
                ))}
              </section>
            ))}
          </div>
        </main>
      ) : view === "missing" ? (
        <main className="main stats-main">
          {notice ? <p className="notice">{notice}</p> : null}
          {error ? <p className="error">{error}</p> : null}
          <div className="row" style={{ justifyContent: "space-between", marginBottom: 12 }}>
            <div>
              <h2 style={{ margin: 0 }}>Missing Preferred Subtitles · Debug Log</h2>
              <p className="muted" style={{ margin: "4px 0 0" }}>Cases where a profile did not get its favorite subtitle language, reported by the apps.</p>
            </div>
            <div className="row">
              <button className="btn" onClick={() => loadMissing()} disabled={missingBusy}>{missingBusy ? "Loading…" : "Refresh"}</button>
              <button className="btn danger" onClick={clearMissingEvents}>Clear log{missingProfile ? " (" + missingProfile + ")" : ""}</button>
            </div>
          </div>

          <div className="kpi-grid kpi-grid-5">
            <div className="card kpi"><span className="muted">Total Missing Cases</span><strong>{missing?.summary?.total_events ?? 0}</strong></div>
            <div className="card kpi"><span className="muted">Unique Titles Affected</span><strong>{missing?.summary?.unique_titles ?? 0}</strong></div>
            <div className="card kpi"><span className="muted">Continued Without Sub</span><strong>{missing?.summary?.continued_count ?? 0}</strong></div>
            <div className="card kpi"><span className="muted">Cancelled</span><strong>{missing?.summary?.cancelled_count ?? 0}</strong></div>
            <div className="card kpi"><span className="muted">Top Cause</span><strong className="kpi-text">{labelize(missing?.summary?.top_reason)}</strong><small className="muted">{missing?.summary?.by_reason?.[0]?.count ?? 0} cases</small></div>
          </div>

          <section className="card">
            <h3>Top Affected Titles</h3>
            {(missing?.summary?.top_missing_titles || []).length === 0 ? <p className="muted">No missing subtitle cases logged yet.</p> : (
              <div className="table-wrap">
                <table className="debug-table">
                  <thead><tr><th>#</th><th>Title</th><th>ID</th><th>Type</th><th>Cases</th><th>Last seen</th><th>Available (sample)</th></tr></thead>
                  <tbody>
                    {(missing?.summary?.top_missing_titles || []).map((t: any, i: number) => (
                      <tr key={t.item_id || i}>
                        <td>{i + 1}</td>
                        <td><button className="link-btn" onClick={() => { setMissingQuery(t.item_id || t.title); loadMissing({ q: t.item_id || t.title }); }}>{t.title}</button></td>
                        <td className="mono">{t.item_id}</td>
                        <td>{t.item_type}</td>
                        <td><strong>{t.count}</strong></td>
                        <td>{localTime(t.last_seen)}</td>
                        <td>{(t.sample_available_languages || []).length ? (t.sample_available_languages || []).join(", ") : "none"}</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
            )}
          </section>

          <section className="card" style={{ marginTop: 14 }}>
            <div className="filter-bar">
              <div>
                <label>Profile</label>
                <select value={missingProfile} onChange={(e) => { setMissingProfile(e.target.value); loadMissing({ profile: e.target.value }); }}>
                  <option value="">All profiles</option>
                  {profiles.map((p) => <option key={p.user_profile_id} value={p.user_profile_id}>{p.user_profile_id} — {p.display_name}</option>)}
                </select>
              </div>
              <div>
                <label>Platform</label>
                <select value={missingPlatform} onChange={(e) => { setMissingPlatform(e.target.value); loadMissing({ platform: e.target.value }); }}>
                  <option value="">All</option>
                  {["android-phone", "android-tv", "tizen", "webos", "unknown"].map((p) => <option key={p} value={p}>{p}</option>)}
                </select>
              </div>
              <div>
                <label>Reason</label>
                <select value={missingReason} onChange={(e) => { setMissingReason(e.target.value); loadMissing({ reason: e.target.value }); }}>
                  <option value="">All</option>
                  {Array.from(new Set(["no_subtitles_returned", "only_non_preferred_languages", "addon_error_or_timeout", "unknown", ...((missing?.summary?.by_reason || []).map((r: any) => r.reason))])).map((r) => <option key={r} value={r}>{labelize(r)}</option>)}
                </select>
              </div>
              <div>
                <label>Action</label>
                <select value={missingAction} onChange={(e) => { setMissingAction(e.target.value); loadMissing({ action: e.target.value }); }}>
                  <option value="">All</option>
                  {["continued_without_subtitle", "cancelled", "auto_bypassed_remembered", "prompted"].map((a) => <option key={a} value={a}>{labelize(a)}</option>)}
                </select>
              </div>
              <div className="filter-search">
                <label>Search title / tt…</label>
                <div className="row">
                  <input value={missingQuery} onChange={(e) => setMissingQuery(e.target.value)} onKeyDown={(e) => { if (e.key === "Enter") loadMissing(); }} placeholder="Title, tt1234567 or tt…:1:2" />
                  <button className="btn primary" onClick={() => loadMissing()}>Search</button>
                </div>
              </div>
            </div>
          </section>

          <section className="card" style={{ marginTop: 14 }}>
            <h3>Debug Log {missing ? <span className="muted">({(missing.events || []).length} shown of {missing.matched ?? 0})</span> : null}</h3>
            {(missing?.events || []).length === 0 ? <p className="muted">No events match these filters.</p> : (
              <div className="table-wrap">
                <table className="debug-table">
                  <thead>
                    <tr>
                      <th>Time</th><th>Profile</th><th>Title</th><th>Preferred vs Available</th><th>Subtitle addons queried</th><th>Source</th><th>Reason</th><th>Action</th><th>Device</th><th></th>
                    </tr>
                  </thead>
                  <tbody>
                    {(missing?.events || []).map((e: any) => (
                      <tr key={e.id}>
                        <td className="nowrap">{localTime(e.created_at)}</td>
                        <td>{e.user_profile_id}</td>
                        <td>
                          <strong>{e.title}</strong>
                          <div className="muted mono">{e.item_id}{e.video_id && e.video_id !== e.item_id ? " · " + e.video_id : ""} · {e.item_type}</div>
                        </td>
                        <td>
                          <div className="lang-compare">
                            <div><span className="muted">Wanted</span> {(e.preferred_languages || []).length ? (e.preferred_languages || []).map((l: string) => <span key={l} className="pill lang-want">{l}</span>) : <span className="pill">—</span>}</div>
                            <div><span className="muted">Found</span> {(e.available_languages || []).length ? (e.available_languages || []).map((l: string) => <span key={l} className={"pill " + ((e.preferred_languages || []).includes(l) ? "lang-hit" : "lang-miss")}>{l}</span>) : <span className="pill lang-none">none ({e.total_subtitles_returned ?? 0})</span>}</div>
                          </div>
                        </td>
                        <td>{(e.subtitle_addons_queried || []).length ? (e.subtitle_addons_queried || []).join(", ") : "—"}</td>
                        <td>{e.source_addon || "—"}<div className="muted">{e.source_name || ""}</div></td>
                        <td><span className={"badge reason-" + (e.reason || "unknown")}>{labelize(e.reason)}</span></td>
                        <td><span className={"badge " + (e.action === "cancelled" ? "off" : "on")}>{labelize(e.action)}</span></td>
                        <td>{e.device_platform || "unknown"}<div className="muted">{e.device_name || ""}{e.app_version ? " · v" + e.app_version : ""}</div></td>
                        <td><button className="btn danger" onClick={() => deleteMissingEvent(e.id)}>Delete</button></td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
            )}
          </section>
        </main>
      ) : (
      <div className="layout">
        <aside className="sidebar">
          <input placeholder="Search profiles" value={query} onChange={(e) => setQuery(e.target.value)} />
          <div style={{ marginTop: 12 }}>
            <label>New userProfileId</label>
            <input value={newId} onChange={(e) => setNewId(e.target.value)} placeholder="Leave blank to auto-generate" />
            <label>Display name</label>
            <input value={newName} onChange={(e) => setNewName(e.target.value)} placeholder="Optional" />
            <button className="btn primary" style={{ marginTop: 10, width: "100%" }} onClick={createProfile}>Create profile</button>
          </div>
          {filtered.map((p) => (
            <button key={p.user_profile_id} className={"profile-btn" + (p.user_profile_id === selected ? " active" : "")} onClick={() => setSelected(p.user_profile_id)}>
              <div className="row" style={{ justifyContent: "space-between" }}>
                <strong>{p.user_profile_id}</strong>
                <span className={"badge " + (p.is_active ? "on" : "off")}>{p.is_active ? "Active" : "Disabled"}</span>
              </div>
              <div className="muted profile-name"><ProfileAvatar avatar={p.avatar} name={p.display_name || p.user_profile_id} />{p.display_name}</div>
            </button>
          ))}
        </aside>
        <main className="main">
          {notice ? <p className="notice">{notice}</p> : null}
          {error ? <p className="error">{error}</p> : null}
          <div className="tabs">
            {(["profile", "plugins", "settings", "history", "backup"] as Tab[]).map((t) => (
              <button key={t} className={"btn tab" + (tab === t ? " active" : "")} onClick={() => setTab(t)}>
                {t === "backup" ? "Backup & Migration" : t[0].toUpperCase() + t.slice(1)}
              </button>
            ))}
          </div>

          {tab === "backup" ? (
            <section className="card">
              <h2>Backup & Migration</h2>
              <p className="muted">Export the whole database as JSON or as a portable SQL dump, or import a JSON backup.</p>
              <div className="row">
                <button className="btn primary" onClick={() => download("/api/admin/export/json", "movietime-backup.json")}>Export JSON Backup</button>
                <button className="btn" onClick={() => download("/api/admin/export/sql", "movietime-dump.sql")}>Export SQL Dump</button>
              </div>
              <label>Import JSON Backup</label>
              <input type="file" accept="application/json,.json" onChange={(e) => e.target.files?.[0] && onImportFile(e.target.files[0])} />
              {importPreview ? <p className="muted">{importPreview}</p> : null}
              <div className="row" style={{ marginTop: 10 }}>
                <label className="toggle"><input type="radio" checked={importMode === "merge"} onChange={() => setImportMode("merge")} /> Merge</label>
                <label className="toggle"><input type="radio" checked={importMode === "replace"} onChange={() => setImportMode("replace")} /> Replace All</label>
                <button className="btn primary" disabled={!importPayload} onClick={runImport}>Import JSON Backup</button>
              </div>
            </section>
          ) : null}

          {tab !== "backup" && !detail ? <p className="muted">Select or create a profile.</p> : null}

          {tab === "profile" && detail ? (
            <section className="card">
              <div className="profile-name profile-heading">
                <ProfileAvatar avatar={detail.profile.avatar} name={detail.profile.display_name || detail.profile.user_profile_id} large />
                <div>
                  <h2>{detail.profile.display_name || detail.profile.user_profile_id}</h2>
                  <div className="muted">Profile ID: {detail.profile.user_profile_id}</div>
                </div>
                {detail.profile.avatar ? <button className="btn danger" onClick={clearAvatar}>Clear avatar</button> : null}
              </div>
              <label>Display name</label>
              <input value={detail.profile.display_name} onChange={(e) => setDetail({ ...detail, profile: { ...detail.profile, display_name: e.target.value } })} />
              <label>Notes</label>
              <textarea value={detail.profile.notes || ""} onChange={(e) => setDetail({ ...detail, profile: { ...detail.profile, notes: e.target.value } })} />
              <label className="toggle">
                <input type="checkbox" checked={detail.profile.is_active} onChange={(e) => setDetail({ ...detail, profile: { ...detail.profile, is_active: e.target.checked } })} />
                Active
              </label>
              <label className="toggle">
                <input type="checkbox" checked={detail.profile.allow_user_plugin_edits} onChange={(e) => setDetail({ ...detail, profile: { ...detail.profile, allow_user_plugin_edits: e.target.checked } })} />
                Allow user plugin edits
              </label>
              <p className="muted">Last seen: {detail.profile.last_seen_at || "never"}</p>
              <div className="row">
                <button className="btn primary" onClick={saveProfile}>Save profile</button>
                <button className="btn" onClick={() => navigator.clipboard.writeText(detail.profile.user_profile_id)}>Copy ID</button>
                <button className="btn danger" onClick={deleteProfile}>Delete profile</button>
              </div>
            </section>
          ) : null}

          {tab === "profile" && detail ? subtitleAppearanceCard(detail.settings, true) : null}

          {tab === "profile" && detail ? <ProfileSecretsPanel key={detail.profile.user_profile_id} profileId={detail.profile.user_profile_id} /> : null}

          {tab === "profile" && detail ? <RefractSyncPanel key={"refract-" + detail.profile.user_profile_id} profileId={detail.profile.user_profile_id} /> : null}

          {tab === "profile" && detail ? (
            <section className="card torbox-card">
              <div className="row" style={{ justifyContent: "space-between" }}>
                <h2 style={{ margin: 0 }}>TorBox Fallback (torbox-fallback)</h2>
                <span className={"badge " + (detail.torbox_fallback?.torbox_addon_enabled ? "on" : "off")}>
                  {detail.torbox_fallback?.torbox_addon_enabled ? "Enabled" : "Not configured"}
                </span>
              </div>
              <p className="muted">
                Read-only last-resort addon. It only looks at files already stored in this profile&apos;s own TorBox account and is placed last in the plugin list.
              </p>
              <p className="muted">
                API key: {detail.torbox_fallback?.has_torbox_api_key ? "••••" + (detail.torbox_fallback.torbox_key_last4 || "") : "not saved"}
              </p>
              {detail.torbox_fallback?.torbox_manifest_url ? (
                <p className="muted" style={{ wordBreak: "break-all" }}>Manifest: {detail.torbox_fallback.torbox_manifest_url}</p>
              ) : null}
              {detail.torbox_fallback && <label style={{display: "flex", gap: 8, alignItems: "center"}}>
                <input type="checkbox" style={{width: "auto"}} disabled={torboxBusy}
                  checked={detail.torbox_fallback.torbox_library_enabled === true}
                  onChange={e => setDetail({ ...detail, torbox_fallback: { ...detail.torbox_fallback!, torbox_library_enabled: e.target.checked, trusted_redirect: e.target.checked && detail.torbox_fallback?.trusted_redirect === true } })} />
                Allow Discover to browse personal TorBox videos
              </label>}
              <p className="privacy-note">Anyone with this profile and its addon connection can browse and play your personal files. Save to apply.</p>
              {detail.torbox_fallback?.torbox_library_enabled && <label style={{display:"flex",gap:8,alignItems:"center"}}>
                <input type="checkbox" style={{width:"auto"}} disabled={torboxBusy}
                  checked={detail.torbox_fallback.trusted_redirect === true}
                  onChange={e => setDetail({...detail,torbox_fallback:{...detail.torbox_fallback!,trusted_redirect:e.target.checked}})} />
                Allow Discover to use Fallback redirects on this private profile
              </label>}
              <p className="privacy-note">Only enable on a private profile. Anyone with this profile ID can join it. TorBox redirects may expose the permanent account key to the player on every connected device. Disabling redirects cannot revoke a key already seen.</p>
              <label htmlFor="torbox-key">TorBox API Key</label>
              <input
                id="torbox-key"
                type="password"
                autoComplete="off"
                value={torboxKey}
                onChange={(e) => setTorboxKey(e.target.value)}
                placeholder={detail.torbox_fallback?.has_torbox_api_key ? "Leave empty to keep the saved key" : "Paste TorBox API key"}
              />
              <p className="privacy-note">The dashboard hides the saved key. TorBox may include it in Fallback playback redirects.</p>
              {torboxError ? <p className="error banner">{torboxError}</p> : null}
              {torboxSuccess ? <p className="notice banner">{torboxSuccess}</p> : null}
              <div className="row">
                <button className="btn primary" type="button" disabled={torboxBusy} onClick={saveTorboxFallback}>
                  {torboxBusy ? "Working…" : "Save & Enable as Last-Resort Addon"}
                </button>
                <button className="btn danger" type="button" disabled={torboxBusy} onClick={clearTorboxFallback}>
                  Disable / Clear Key
                </button>
              </div>
            </section>
          ) : null}

          {tab === "plugins" && detail ? (
            <section className="card">
              <h2>Plugins</h2>
              <div className="stremio-import">
                <button className="btn primary stremio-toggle" type="button" onClick={() => setStremioOpen((v) => !v)}>
                  {stremioOpen ? "Hide Import from Stremio" : "Import from Stremio"}
                </button>
                {stremioOpen ? (
                  <div className="stremio-panel">
                    <label htmlFor="stremio-email">Stremio Email</label>
                    <input id="stremio-email" type="email" autoComplete="off" value={stremioEmail} onChange={(e) => setStremioEmail(e.target.value)} placeholder="you@example.com" />
                    <label htmlFor="stremio-password">Stremio Password</label>
                    <input id="stremio-password" type="password" autoComplete="off" value={stremioPassword} onChange={(e) => setStremioPassword(e.target.value)} />
                    <details className="stremio-authkey">
                      <summary>Or paste a Stremio authKey</summary>
                      <label htmlFor="stremio-authkey">Stremio authKey (optional)</label>
                      <input id="stremio-authkey" type="password" autoComplete="off" value={stremioAuthKey} onChange={(e) => setStremioAuthKey(e.target.value)} placeholder="Paste authKey" />
                    </details>
                    <div className="mode-toggle" role="radiogroup" aria-label="Import mode">
                      <button type="button" className={"btn" + (stremioMode === "merge" ? " primary" : "")} onClick={() => setStremioMode("merge")}>Merge with existing</button>
                      <button type="button" className={"btn" + (stremioMode === "replace" ? " primary" : "")} onClick={() => setStremioMode("replace")}>Replace existing</button>
                    </div>
                    <p className="privacy-note">Used once to fetch your addons from Stremio. Credentials are never saved.</p>
                    {stremioError ? <p className="error banner">{stremioError}</p> : null}
                    {stremioSuccess ? <p className="notice banner">{stremioSuccess}</p> : null}
                    <button className="btn primary import-submit" type="button" disabled={stremioBusy} onClick={importFromStremio}>
                      {stremioBusy ? <span className="spinner" aria-hidden="true" /> : null}
                      {stremioBusy ? "Importing…" : "Import Addons"}
                    </button>
                  </div>
                ) : null}
              </div>
              <div className="row">
                <button className="btn" onClick={() => addPlugin("https://v3-cinemeta.strem.io/manifest.json", "Cinemeta")}>Add Cinemeta</button>
                <button className="btn" onClick={() => addPlugin("https://opensubtitles-v3.strem.io/manifest.json", "OpenSubtitles v3")}>Add OpenSubtitles v3</button>
              </div>
              <label>Manifest URL</label>
              <div className="row">
                <input value={pluginUrl} onChange={(e) => setPluginUrl(e.target.value)} placeholder="https://…/manifest.json" />
                <button className="btn primary" onClick={() => addPlugin(pluginUrl, pluginUrl)}>Add</button>
              </div>
              <label>Clone plugins from another profile</label>
              <div className="row">
                <select value={cloneFrom} onChange={(e) => setCloneFrom(e.target.value)}>
                  <option value="">Choose profile</option>
                  {profiles.filter((p) => p.user_profile_id !== detail.profile.user_profile_id).map((p) => (
                    <option key={p.user_profile_id} value={p.user_profile_id}>{p.user_profile_id} — {p.display_name}</option>
                  ))}
                </select>
                <button className="btn" onClick={clonePlugins}>Clone</button>
              </div>
              {detail.plugins.map((plugin, index) => (
                <div className="plugin" key={plugin.id}>
                  <div>
                    <strong>{plugin.name || plugin.manifest_url}</strong>
                    <div className="muted">{plugin.manifest_url}</div>
                  </div>
                  <div className="row">
                    <button className="btn" onClick={() => movePlugin(index, -1)}>Up</button>
                    <button className="btn" onClick={() => movePlugin(index, 1)}>Down</button>
                    <button className="btn" onClick={() => savePlugins(detail.plugins.map((p) => p.id === plugin.id ? { ...p, enabled: !p.enabled } : p))}>
                      {plugin.enabled ? "Disable" : "Enable"}
                    </button>
                    <button className="btn danger" onClick={() => savePlugins(detail.plugins.filter((p) => p.id !== plugin.id))}>Remove</button>
                  </div>
                </div>
              ))}
            </section>
          ) : null}

          {tab === "settings" && detail ? (
            <section className="card">
              <h2>Settings</h2>
              <div className="grid2">
                <div>
                  <label>Interface language</label>
                  <input value={detail.settings.interface_language} onChange={(e) => setDetail({ ...detail, settings: { ...detail.settings, interface_language: e.target.value } })} />
                </div>
                <div>
                  <label>Default audio language</label>
                  <input value={detail.settings.default_audio_language} onChange={(e) => setDetail({ ...detail, settings: { ...detail.settings, default_audio_language: e.target.value } })} />
                </div>
              </div>
              <label>Preferred subtitle languages (1–3)</label>
              <input value={langsText} onChange={(e) => setLangsText(e.target.value)} />
              <label className="toggle">
                <input type="checkbox" checked={detail.settings.only_preferred_subtitles} onChange={(e) => setDetail({ ...detail, settings: { ...detail.settings, only_preferred_subtitles: e.target.checked } })} />
                Only preferred subtitles
              </label>
              <label className="toggle">
                <input type="checkbox" checked={detail.settings.continuous_subtitle_autosync} onChange={(e) => setDetail({ ...detail, settings: { ...detail.settings, continuous_subtitle_autosync: e.target.checked } })} />
                Continuous subtitle auto-sync
              </label>
              <label className="toggle">
                <input type="checkbox" checked={detail.settings.autoplay_next} onChange={(e) => setDetail({ ...detail, settings: { ...detail.settings, autoplay_next: e.target.checked } })} />
                Autoplay next
              </label>
              <label className="toggle">
                <input type="checkbox" checked={detail.settings.binge_watching} onChange={(e) => setDetail({ ...detail, settings: { ...detail.settings, binge_watching: e.target.checked } })} />
                Binge watching
              </label>
              <label className="toggle">
                <input type="checkbox" checked={detail.settings.hardware_decoding} onChange={(e) => setDetail({ ...detail, settings: { ...detail.settings, hardware_decoding: e.target.checked } })} />
                Hardware decoding
              </label>
              <fieldset style={{ marginTop: 18, border: "1px solid #444", borderRadius: 8, padding: 12 }}>
                <legend>Rating sources</legend>
                <p style={{ marginTop: 0, opacity: 0.75 }}>Selected ratings appear in this order on posters and Details.</p>
                {(() => {
                  const selected = detail.settings.rating_sources ?? defaultRatingSources();
                  const setSources = (next: string[]) => setDetail({ ...detail, settings: { ...detail.settings, rating_sources: next } });
                  const move = (index: number, dir: number) => {
                    const next = [...selected];
                    const target = index + dir;
                    if (target < 0 || target >= next.length) return;
                    [next[index], next[target]] = [next[target], next[index]];
                    setSources(next);
                  };
                  const all = [...selected, ...Object.keys(RATING_SOURCE_LABELS).filter((s) => !selected.includes(s))];
                  return all.map((source) => {
                    const index = selected.indexOf(source);
                    return (
                      <div key={source} style={{ display: "flex", alignItems: "center", gap: 8, margin: "4px 0" }}>
                        <label className="toggle" style={{ flex: 1 }}>
                          <input type="checkbox" checked={index >= 0} onChange={(e) => setSources(e.target.checked ? [...selected, source] : selected.filter((s) => s !== source))} />
                          {index >= 0 ? (index + 1) + ". " : ""}{RATING_SOURCE_LABELS[source as keyof typeof RATING_SOURCE_LABELS] ?? source}
                        </label>
                        {index >= 0 ? <>
                          <button type="button" className="btn" aria-label={"Move " + source + " up"} disabled={index === 0} onClick={() => move(index, -1)}>↑</button>
                          <button type="button" className="btn" aria-label={"Move " + source + " down"} disabled={index === selected.length - 1} onClick={() => move(index, 1)}>↓</button>
                        </> : null}
                      </div>
                    );
                  });
                })()}
              </fieldset>

              <h3 style={{ marginTop: 18 }}>Subtitle Appearance</h3>
              {subtitlePreview(detail.settings)}
              <div className="grid2">
                <div>
                  <label>Subtitle size (%)</label>
                  <input type="number" value={detail.settings.subtitles_size ?? ""} onChange={(e) => setDetail({ ...detail, settings: { ...detail.settings, subtitles_size: e.target.value === "" ? null : Number(e.target.value) } })} />
                </div>
                <div>
                  <label>Vertical offset</label>
                  <input type="number" value={detail.settings.subtitles_offset ?? ""} onChange={(e) => setDetail({ ...detail, settings: { ...detail.settings, subtitles_offset: e.target.value === "" ? null : Number(e.target.value) } })} />
                </div>
                <div>
                  <label>Text color (hex / RGBA)</label>
                  <input placeholder="#FFFFFFFF" value={detail.settings.subtitles_text_color ?? ""} onChange={(e) => setDetail({ ...detail, settings: { ...detail.settings, subtitles_text_color: e.target.value || null } })} />
                </div>
                <div>
                  <label>Outline color (hex / RGBA)</label>
                  <input placeholder="#000000FF" value={detail.settings.subtitles_outline_color ?? ""} onChange={(e) => setDetail({ ...detail, settings: { ...detail.settings, subtitles_outline_color: e.target.value || null } })} />
                </div>
              </div>
              <label className="toggle">
                <input type="checkbox" checked={detail.settings.subtitles_bold === true} onChange={(e) => setDetail({ ...detail, settings: { ...detail.settings, subtitles_bold: e.target.checked } })} />
                Bold subtitles
              </label>
              <label className="toggle">
                <input type="checkbox" checked={detail.settings.subtitles_background_enabled === true} onChange={(e) => setDetail({ ...detail, settings: { ...detail.settings, subtitles_background_enabled: e.target.checked, subtitles_background_style: e.target.checked ? (detail.settings.subtitles_background_style && detail.settings.subtitles_background_style !== "none" ? detail.settings.subtitles_background_style : "semi-transparent") : "none" } })} />
                Background enabled (cu background)
              </label>
              <div className="grid2">
                <div>
                  <label>Background type</label>
                  <select value={detail.settings.subtitles_background_style ?? ""} onChange={(e) => setDetail({ ...detail, settings: { ...detail.settings, subtitles_background_style: e.target.value || null, subtitles_background_enabled: e.target.value ? e.target.value !== "none" : detail.settings.subtitles_background_enabled } })}>
                    <option value="">Not set</option>
                    {["none", "semi-transparent", "solid", "box", "window", "shadow"].map((v) => <option key={v} value={v}>{v}</option>)}
                  </select>
                </div>
                <div>
                  <label>Background color (hex / RGBA)</label>
                  <input placeholder="#00000080" value={detail.settings.subtitles_background_color ?? ""} onChange={(e) => setDetail({ ...detail, settings: { ...detail.settings, subtitles_background_color: e.target.value || null } })} />
                </div>
                <div>
                  <label>Background opacity (0–100)</label>
                  <input type="number" min={0} max={100} value={detail.settings.subtitles_background_opacity ?? ""} onChange={(e) => setDetail({ ...detail, settings: { ...detail.settings, subtitles_background_opacity: e.target.value === "" ? null : Number(e.target.value) } })} />
                </div>
              </div>
              <label>Extra settings JSON</label>
              <textarea value={extraText} onChange={(e) => setExtraText(e.target.value)} />
              <button className="btn primary" onClick={saveSettings}>Save settings</button>
            </section>
          ) : null}
          {tab === "settings" && detail ? subtitleAppearanceCard(detail.settings, false) : null}

          {tab === "history" && detail ? (
            <section className="card">
              <div className="row" style={{ justifyContent: "space-between" }}>
                <h2>Watch History & Telemetry</h2>
                <button className="btn danger" onClick={() => clearHistory()}>Clear history</button>
              </div>
              {(() => {
                const items = detail.history || [];
                const completed = items.filter((item) => statusOf(item) === "completed").length;
                const progress = items.filter((item) => statusOf(item) === "in_progress").length;
                const notStarted = items.filter((item) => statusOf(item) === "not_started").length;
                const movies = items.filter((item) => (item.item_type || "movie") === "movie").length;
                const series = items.filter((item) => item.item_type === "series").length;
                const seconds = items.reduce((sum, item) => sum + Math.max(0, item.time_offset || 0) / 1000, 0);
                const latest = items.slice().sort((a, b) => (b.updated_at || "").localeCompare(a.updated_at || ""))[0];
                const q = historyQuery.trim().toLowerCase();
                const visible = items.filter((item) => {
                  if (historyFilter === "progress" && statusOf(item) !== "in_progress") return false;
                  if (historyFilter === "completed" && statusOf(item) !== "completed") return false;
                  if (historyFilter === "not_started" && statusOf(item) !== "not_started") return false;
                  if (historyFilter === "movies" && (item.item_type || "movie") !== "movie") return false;
                  if (historyFilter === "series" && item.item_type !== "series") return false;
                  if (q && !(item.name || "").toLowerCase().includes(q) && !item.item_id.toLowerCase().includes(q)) return false;
                  return true;
                });
                return (
                  <>
                    <div className="mini-stats">
                      <span>Watch time <strong>{formatWatch(seconds)}</strong></span>
                      <span>In progress <strong>{progress}</strong></span>
                      <span>Completed <strong>{completed}</strong></span>
                      <span>Not started <strong>{notStarted}</strong></span>
                      <span>Movies / Series <strong>{movies} / {series}</strong></span>
                      <span>Last device <strong>{dash(latest?.device_name || latest?.device_platform)}</strong></span>
                    </div>
                    <div className="row filter-row">
                      {([["all", "All", items.length], ["completed", "Completed", completed], ["progress", "In Progress", progress], ["not_started", "Not Started", notStarted], ["movies", "Movies", movies], ["series", "Series", series]] as const).map(([id, label, count]) => (
                        <button key={id} className={"btn" + (historyFilter === id ? " primary" : "")} onClick={() => setHistoryFilter(id)}>{label} ({count})</button>
                      ))}
                    </div>
                    <input placeholder="Search history" value={historyQuery} onChange={(e) => setHistoryQuery(e.target.value)} />
                    {visible.length === 0 ? <p className="muted">No matching history.</p> : null}
                    {visible.map((item) => {
                      const pct = item.duration > 0 ? Math.round((item.time_offset / item.duration) * 100) : 0;
                      const left = item.duration > 0 ? Math.max(0, item.duration - item.time_offset) : 0;
                      const done = completedItem(item);
                      const badge = episodeLabel(item);
                      const delay = item.subtitle_delay == null ? "—" : (item.subtitle_delay > 0 ? "+" : "") + item.subtitle_delay + "s";
                      return (
                        <article className="history-card" key={item.item_id}>
                          <div className="row" style={{ justifyContent: "space-between" }}>
                            <div>
                              <strong>{item.name || item.item_id}</strong>
                              {badge ? <span className="badge on">{badge}</span> : null}
                              <span className="badge">{item.item_type || "movie"}</span>
                              {statusBadge(statusOf(item))}
                            </div>
                            <button className="btn danger" onClick={() => clearHistory(item.item_id)}>Delete</button>
                          </div>
                          <div className={"progress" + (statusOf(item) === "completed" ? " done" : "")}><span style={{ width: (statusOf(item) === "completed" ? 100 : Math.max(0, Math.min(100, pct))) + "%" }} /></div>
                          <div className="muted">{statusOf(item) === "completed" ? "Completed" + (item.last_watched_at ? " · watched " + item.last_watched_at : "") : statusOf(item) === "not_started" ? "Not started" : formatClock(item.time_offset) + " / " + formatClock(item.duration) + " • " + pct + "% • " + formatWatch(left / 1000) + " left"}{(item.times_watched ?? item.watch_count) ? " • watched " + (item.times_watched ?? item.watch_count) + "×" : ""}</div>
                          <div className="detail-grid">
                            <div><span className="muted">Subtitle</span><div>{dash(item.subtitle_lang)} · {dash(item.subtitle_label)}</div><div className="muted">{dash(item.subtitle_source)} · delay {delay} · {dash(item.subtitle_sync_mode)}</div></div>
                            <div><span className="muted">Audio</span><div>{dash(item.audio_lang)} · {dash(item.audio_track)}</div></div>
                            <div><span className="muted">Source</span><div>{dash(item.source_addon)} · {dash(item.source_name)}</div><div className="muted">{dash(item.source_quality)} · {dash(item.source_host)}</div></div>
                            <div><span className="muted">Device & Timing</span><div>{dash(item.device_platform)} · {dash(item.device_name)}</div><div className="muted">v{dash(item.app_version)} · first {dash(item.first_watched_at)} · updated {dash(item.updated_at)}</div></div>
                          </div>
                        </article>
                      );
                    })}
                  </>
                );
              })()}
            </section>
          ) : null}
        </main>
      </div>
      )}
    </div>
  );
}