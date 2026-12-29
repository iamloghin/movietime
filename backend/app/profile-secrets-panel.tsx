"use client";

import { useEffect, useState } from "react";
import { SECRET_PROVIDERS } from "../lib/secret-providers";

type SecretStatus = { provider: keyof typeof SECRET_PROVIDERS; present: boolean; masked: string | null; updated_at: string | null };

export default function ProfileSecretsPanel({ profileId }: { profileId: string }) {
  const [secrets, setSecrets] = useState<SecretStatus[]>([]);
  const [values, setValues] = useState<Record<string, string>>({});
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState("");
  const base = "/api/admin/profiles/" + encodeURIComponent(profileId) + "/secrets";

  useEffect(() => {
    let active = true;
    (async () => {
      try {
        const res = await fetch(base, { credentials: "include", cache: "no-store" });
        const data = await res.json();
        if (!res.ok) throw new Error(data.error || "Unable to load API keys");
        if (active) setSecrets(data.secrets ?? []);
      } catch (e) {
        if (active) setError(e instanceof Error ? e.message : "Unable to load API keys");
      }
    })();
    return () => { active = false; };
  }, [base]);

  async function change(provider: SecretStatus["provider"], remove = false) {
    const value = (values[provider] ?? "").trim();
    if (!remove && !value) return;
    setBusy(true);
    setError("");
    try {
      const res = await fetch(base + "/" + encodeURIComponent(provider), {
        method: remove ? "DELETE" : "PUT",
        credentials: "include",
        headers: remove ? undefined : { "Content-Type": "application/json" },
        body: remove ? undefined : JSON.stringify({ value }),
      });
      const data = await res.json();
      if (!res.ok) throw new Error(data.error || "Unable to update API key");
      const updated = (data.secrets ?? [])[0] as SecretStatus;
      if (updated) setSecrets((current) => current.map((s) => s.provider === provider ? updated : s));
      setValues((current) => ({ ...current, [provider]: "" }));
    } catch (e) {
      setError(e instanceof Error ? e.message : "Unable to update API key");
    } finally {
      setBusy(false);
    }
  }

  return (
    <section className="card">
      <h2>API keys</h2>
      <p className="muted">Keys for this profile are encrypted on the server and are never shown again after saving.</p>
      {error ? <p className="error banner">{error}</p> : null}
      {secrets.map((s) => (
        <div key={s.provider} style={{ margin: "12px 0" }}>
          <label htmlFor={"secret-" + s.provider}>
            {SECRET_PROVIDERS[s.provider]} — {s.present ? s.masked : "not saved"}
            {s.updated_at ? <span className="muted"> · updated {new Date(s.updated_at).toLocaleString()}</span> : null}
          </label>
          <div className="row">
            <input
              id={"secret-" + s.provider}
              type="password"
              autoComplete="new-password"
              spellCheck={false}
              value={values[s.provider] ?? ""}
              onChange={(e) => setValues((current) => ({ ...current, [s.provider]: e.target.value }))}
              placeholder={s.present ? "Enter a new key to replace it" : s.provider === "refract" ? "rfk_…" : "Paste API key"}
            />
            <button type="button" className="btn primary" disabled={busy || !(values[s.provider] ?? "").trim()} onClick={() => change(s.provider)}>
              {s.present ? "Rotate" : "Save"}
            </button>
            {s.present ? <button type="button" className="btn danger" disabled={busy} onClick={() => change(s.provider, true)}>Remove</button> : null}
          </div>
        </div>
      ))}
    </section>
  );
}
