import test, { after, before } from "node:test";
import assert from "node:assert/strict";
import { mkdtemp, rm, writeFile } from "node:fs/promises";
import os from "node:os";
import path from "node:path";

const dir = await mkdtemp(path.join(os.tmpdir(), "movietime-profile-test-"));
process.env.MOVIETIME_DB_FILE = path.join(dir, "db.json");
delete process.env.BLOB_READ_WRITE_TOKEN;

const png = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNkYPhfDwAChwGA60e6kgAAAABJRU5ErkJggg==";
const at = "2026-01-01T00:00:00.000Z";

const { PATCH } = await import("../app/api/v1/profiles/[userProfileId]/route.ts");
const { readDb, updateDb } = await import("../lib/db.ts");
const { dumpSql } = await import("../lib/mutate.ts");

before(async () => {
  const base = { is_active: true, allow_user_plugin_edits: false, notes: "", created_at: at, updated_at: at, last_seen_at: null };
  await writeFile(process.env.MOVIETIME_DB_FILE!, JSON.stringify({
    version: 1,
    profiles: [
      { ...base, user_profile_id: "TEST01", display_name: "Original" },
      { ...base, user_profile_id: "DISABLED", display_name: "Off", is_active: false },
    ],
    settings: [], plugins: [{ id: "p1", user_profile_id: "TEST01", manifest_url: "https://example.com/manifest.json", name: "Example", enabled: true, sort_order: 0, created_at: at, updated_at: at }],
    history: [], missing_subtitle_events: [],
  }));
});
after(async () => { await rm(dir, { recursive: true, force: true }); });

async function patch(body: unknown, id = "TEST01") {
  const res = await PATCH(new Request(`http://localhost/api/v1/profiles/${id}`, {
    method: "PATCH",
    headers: { "Content-Type": "application/json" },
    body: typeof body === "string" ? body : JSON.stringify(body),
  }), { params: Promise.resolve({ userProfileId: id }) });
  return { status: res.status, data: await res.json() as any };
}
async function stored() {
  return (await readDb()).profiles.find((p) => p.user_profile_id === "TEST01")!;
}

test("updates display name from snake_case and camelCase", async () => {
  let r = await patch({ display_name: "  Alex Film  " });
  assert.equal(r.status, 200);
  assert.equal(r.data.user_profile_id, "TEST01");
  assert.equal(r.data.display_name, "Alex Film");
  assert.equal(r.data.displayName, "Alex Film");
  assert.equal(r.data.avatar, null);
  assert.ok(r.data.updated_at);
  r = await patch({ displayName: "Ștefan" });
  assert.equal(r.status, 200);
  assert.equal((await stored()).display_name, "Ștefan");
});

test("rejects too long, empty, non-string, and control-character names", async () => {
  const before = await stored();
  for (const name of ["a".repeat(33), "", "   ", 12, null, "bad\nname", "bad\u0000name", "trailing\t"]) {
    const r = await patch({ display_name: name });
    assert.equal(r.status, 400, JSON.stringify(name));
    assert.match(r.data.error, /display_name/);
  }
  assert.deepEqual(await stored(), before);
  assert.equal((await patch({ display_name: "a".repeat(32) })).status, 200);
});

test("stores preset and image avatars", async () => {
  let r = await patch({ avatar: { kind: "preset", id: "fox_01" } });
  assert.equal(r.status, 200);
  assert.deepEqual(r.data.avatar, { kind: "preset", id: "fox_01" });
  r = await patch({ avatar: { kind: "image", data_url: png } });
  assert.equal(r.status, 200);
  assert.equal(r.data.avatar.data_url, png);
  assert.equal(r.data.avatar.dataUrl, png);
  assert.deepEqual((await stored()).avatar, { kind: "image", data_url: png });
  const sql = dumpSql(await readDb());
  assert.match(sql, /INSERT INTO profiles \(user_profile_id, display_name, avatar,/);
  assert.ok(sql.includes(png));
  r = await patch({ avatar: { kind: "image", dataUrl: png } });
  assert.equal(r.status, 200);
});

test("rejects bad avatars without changing the name", async () => {
  const before = await stored();
  for (const avatar of [
    "fox", [], {}, { kind: "preset", id: "Upper" }, { kind: "preset", id: "" },
    { kind: "preset", id: "a".repeat(33) },
    { kind: "image", data_url: "data:image/svg+xml;base64,PHN2Zz48L3N2Zz4=" },
    { kind: "image", data_url: "data:image/gif;base64,R0lGODlh" },
    { kind: "image", data_url: "https://example.com/a.png" },
    { kind: "image", data_url: "data:image/png;base64,***" },
  ]) {
    const r = await patch({ display_name: "Should not save", avatar });
    assert.equal(r.status, 400, JSON.stringify(avatar));
  }
  assert.deepEqual(await stored(), before);
});

test("rejects images larger than 150 KB with 413", async () => {
  const image = (size: number) => ({ kind: "image", data_url: "data:image/webp;base64," + Buffer.alloc(size, 1).toString("base64") });
  const before = await stored();
  const r = await patch({ avatar: image(150 * 1024 + 1) });
  assert.equal(r.status, 413);
  assert.deepEqual(await stored(), before);
  assert.equal((await patch({ avatar: image(150 * 1024) })).status, 200);
});

test("clears avatar with null", async () => {
  await patch({ avatar: { kind: "preset", id: "cat" } });
  const r = await patch({ avatar: null });
  assert.equal(r.status, 200);
  assert.equal(r.data.avatar, null);
  assert.equal((await stored()).avatar, null);
});

test("profile ID, active status, plugins, and permissions cannot change", async () => {
  const beforeDb = await readDb();
  for (const body of [
    { user_profile_id: "HACKED", display_name: "New" },
    { userProfileId: "HACKED" },
    { user_profile_id: "HACKED" },
  ]) {
    const r = await patch(body);
    assert.equal(r.status, 400);
    assert.match(r.data.error, /read-only/);
  }
  const r = await patch({
    displayName: "Allowed",
    is_active: false, isActive: false,
    allow_user_plugin_edits: true, allowUserPluginEdits: true,
    plugins: [], permissions: ["admin"], notes: "changed",
  });
  assert.equal(r.status, 200);
  assert.equal(r.data.user_profile_id, "TEST01");
  const p = await stored();
  assert.equal(p.display_name, "Allowed");
  assert.equal(p.is_active, true);
  assert.equal(p.allow_user_plugin_edits, false);
  assert.equal(p.notes, "");
  const afterDb = await readDb();
  assert.deepEqual(afterDb.plugins, beforeDb.plugins);
  assert.deepEqual(afterDb.profiles.map((x) => x.user_profile_id), ["TEST01", "DISABLED"]);
  assert.equal((await patch({ is_active: false })).status, 400);
  assert.equal((await stored()).is_active, true);
});

test("returns 404 for missing and 403 for disabled profiles", async () => {
  assert.equal((await patch({ display_name: "X" }, "MISSING")).status, 404);
  assert.equal((await patch({ display_name: "X" }, "DISABLED")).status, 403);
  assert.equal((await patch("{bad")).status, 400);
  assert.equal((await patch([])).status, 400);
  await updateDb((db) => { db.profiles.find((p) => p.user_profile_id === "TEST01")!.is_active = false; });
  assert.equal((await patch({ avatar: null })).status, 403);
});
