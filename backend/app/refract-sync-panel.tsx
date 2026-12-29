"use client";

import { useEffect, useState } from "react";

type Status = {
  last_run_at: string | null;
  last_success_at: string | null;
  last_error_at: string | null;
  last_error_code: string | null;
  movies_logged: number;
  movies_duplicate: number;
  episodes_marked: number;
  progress_sent: number;
  unresolved: number;
  failed: number;
  last_backfill_at: string | null;
  last_backfill: { candidates: number; sent: number; already_present: number; unresolved: number; failed: number; unresolved_titles: string[] } | null;
};

type View = {
  refract_key_saved: boolean;
  refract_sync_enabled: boolean;
  refract_sync_enabled_explicit: boolean | null;
  status: Status;
  tracked_titles: number;
};

type Report = {
  dry_run: boolean;
  candidates: number;
  sent: number;
  already_present: number;
  unresolved: number;
  failed: number;
  unresolved_items: { title: string; item_id: string; reason: string }[];
  failed_items: { title: string; ref: string; error: string }[];
};

const when = (v: string | null) => (v ? new Date(v).toLocaleString() : "never");

export default function RefractSyncPanel({ profileId }: { profileId: string }) {
  const [view, setView] = useState<View | null>(null);
  const [report, setReport] = useState<Report | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState("");
  const base = "/api/admin/profiles/" + encodeURIComponent(profileId) + "/refract";

  async function load() {
    try {
      const res = await fetch(base, { credentials: "include", cache: "no-store" });
      const data = await res.json();
      if (!res.ok) throw new Error(data.error || "Unable to load Refract status");
      setView(data);
    } catch (e) {
      setError(e instanceof Error ? e.message : "Unable to load Refract status");
    }
  }

  useEffect(() => {
    void load();
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [base]);

  async function setEnabled(enabled: boolean) {
    setBusy(true);
    setError("");
    try {
      const res = await fetch("/api/admin/profiles/" + encodeURIComponent(profileId), {
        method: "PATCH",
        credentials: "include",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ refract_sync_enabled: enabled }),
      });
      const data = await res.json();
      if (!res.ok) throw new Error(data.error || "Unable to update Refract sync");
      await load();
    } catch (e) {
      setError(e instanceof Error ? e.message : "Unable to update Refract sync");
    } finally {
      setBusy(false);
    }
  }

  async function backfill(dryRun: boolean) {
    setBusy(true);
    setError("");
    setReport(null);
    try {
      const res = await fetch(base, {
        method: "POST",
        credentials: "include",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ dry_run: dryRun }),
      });
      const data = await res.json();
      if (!res.ok) throw new Error(data.error || "Backfill failed");
      setReport(data.report);
      if (data.refract) setView(data.refract);
    } catch (e) {
      setError(e instanceof Error ? e.message : "Backfill failed");
    } finally {
      setBusy(false);
    }
  }

  const s = view?.status;
  return (
    <section className="card">
      <div className="row" style={{ justifyContent: "space-between" }}>
        <h2 style={{ margin: 0 }}>Refract sync</h2>
        <span className={"badge " + (view?.refract_key_saved && view?.refract_sync_enabled ? "on" : "off")}>
          {!view ? "…" : !view.refract_key_saved ? "No Refract key" : view.refract_sync_enabled ? "Enabled" : "Disabled"}
        </span>
      </div>
      <p className="muted">Watched movies, episodes and resume positions are pushed to this profile&apos;s own Refract account.</p>
      {error ? <p className="error banner">{error}</p> : null}
      {view ? (
        <label className="toggle">
          <input type="checkbox" checked={view.refract_sync_enabled} disabled={busy} onChange={(e) => setEnabled(e.target.checked)} />
          Auto-sync to Refract
        </label>
      ) : null}
      {s ? (
        <ul className="muted">
          <li>Last success: {when(s.last_success_at)}</li>
          <li>Last error: {s.last_error_code ? s.last_error_code + " · " + when(s.last_error_at) : "none"}</li>
          <li>Movies logged: {s.movies_logged} (duplicates: {s.movies_duplicate}) · Episodes marked: {s.episodes_marked} · Progress updates: {s.progress_sent}</li>
          <li>Unresolved: {s.unresolved} · Failed: {s.failed}</li>
          <li>
            Last backfill: {when(s.last_backfill_at)}
            {s.last_backfill
              ? " · sent " + s.last_backfill.sent + ", already present " + s.last_backfill.already_present + ", unresolved " + s.last_backfill.unresolved + ", failed " + s.last_backfill.failed
              : ""}
          </li>
        </ul>
      ) : null}
      <div className="row">
        <button type="button" className="btn" disabled={busy || !view?.refract_key_saved} onClick={() => backfill(true)}>Preview backfill</button>
        <button type="button" className="btn primary" disabled={busy || !view?.refract_key_saved} onClick={() => backfill(false)}>Run backfill to Refract</button>
      </div>
      {report ? (
        <div>
          <p>
            {report.dry_run ? "Preview" : "Backfill"}: candidates {report.candidates}, sent {report.sent}, already present {report.already_present}, unresolved {report.unresolved}, failed {report.failed}
          </p>
          {report.unresolved_items.length ? (
            <ul className="muted">
              {report.unresolved_items.map((u) => <li key={u.item_id}>{u.title} — {u.reason}</li>)}
            </ul>
          ) : null}
          {report.failed_items.length ? (
            <ul className="muted">
              {report.failed_items.map((u, i) => <li key={i}>{u.title} ({u.ref}) — {u.error}</li>)}
            </ul>
          ) : null}
        </div>
      ) : null}
    </section>
  );
}
