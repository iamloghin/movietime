import test from "node:test";
import assert from "node:assert/strict";
import { digitalFields, parseTmdbReleases, summarizeReleases } from "../lib/digital-release.ts";
import { buildInCinema } from "../lib/in-cinema.ts";
import * as listRoute from "../app/api/v1/catalog/in-cinema/route.ts";
import * as detailRoute from "../app/api/v1/catalog/in-cinema/[imdbId]/route.ts";

function table(country: string, rows: [string, string][]) {
  return `<table class="card releases"><thead><tr><th colspan="5"><h2 id="${country}" class="release"><img src="/x.png"> ${country}</h2></th></tr></thead>
  <tbody>${rows.map(([d, t]) => `<tr><td>${d}</td><td></td><td>${t}</td><td></td><td class="note"></td></tr>`).join("")}</tbody></table>`;
}

const released = table("CA", [["10/16/2026", "Theatrical"], ["11/24/2026", "Digital"]]) +
  table("RO", [["11/27/2026", "Theatrical"]]) +
  table("RU", [["01/03/2027", "Digital"]]);
const announced = table("US", [["12/01/2026", "Theatrical (limited)"], ["07/02/2027", "Digital"]]);
const unknown = table("US", [["12/01/2026", "Theatrical"], ["12/02/2026", "Physical"], ["12/03/2026", "TV"]]);

test("parses only explicit Digital releases and chooses the earliest", () => {
  assert.deepEqual(summarizeReleases(parseTmdbReleases(released)), {
    digital: "2026-11-24", theatricalRo: "2026-11-27", theatrical: "2026-10-16",
  });
  assert.equal(summarizeReleases(parseTmdbReleases(unknown)).digital, null);
  assert.deepEqual(parseTmdbReleases(table("US", [["02/31/2026", "Digital"], ["soon", "Digital"]])), []);
  assert.deepEqual(parseTmdbReleases("<html>unavailable</html>"), []);
});

test("classifies released, announced, and unknown digital dates using Romanian time", () => {
  const now = new Date("2026-12-29T10:00:00Z");
  assert.deepEqual(digitalFields("2026-11-24", now), {
    digital_release_date: "2026-11-24", digitalReleaseDate: "2026-11-24", digital_status: "released", digitalStatus: "released",
  });
  assert.equal(digitalFields("2027-07-02", now).digital_status, "announced");
  assert.equal(digitalFields("2026-12-29", now).digital_status, "released");
  assert.equal(digitalFields(null, now).digital_status, "unknown");
  assert.equal(digitalFields(null, now).digital_release_date, null);
  // 22:30 UTC is already the next day in Bucharest.
  assert.equal(digitalFields("2026-12-30", new Date("2026-12-29T22:30:00Z")).digital_status, "released");
});

test("catalog and detail endpoints return digital fields and share a cache", async (t) => {
  const today = new Date().toISOString().slice(0, 10);
  const films = [
    { name: "Released movie", imdb: "tt1000001", tmdb: 1, page: released },
    { name: "Announced movie", imdb: "tt1000002", tmdb: 2, page: announced },
    { name: "Unknown movie", imdb: "tt1000003", tmdb: 3, page: unknown },
    { name: "Unavailable movie", imdb: "tt1000004", tmdb: 4, page: "" },
  ];
  let cinemaCalls = 0;
  const original = globalThis.fetch;
  globalThis.fetch = (async (input: string | URL | Request) => {
    const url = String(input);
    if (url.includes("cinemagia.ro")) return new Response("blocked", { status: 403 });
    if (url.includes("cinemacity.ro")) {
      cinemaCalls++;
      return Response.json({ body: { films: films.map((f) => ({ name: f.name, releaseDate: today + "T00:00:00Z", releaseYear: today.slice(0, 4) })) } });
    }
    if (url.includes("v3-cinemeta.strem.io")) {
      const f = films.find((x) => decodeURIComponent(url).includes(x.name));
      if (!f) return Response.json({ metas: [] });
      return Response.json({ metas: [{ id: f.imdb, name: f.name, releaseInfo: today.slice(0, 4), moviedb_id: f.tmdb, poster: "https://example.com/p.jpg" }] });
    }
    if (url.includes("themoviedb.org")) {
      const f = films.find((x) => url.includes(`/movie/${x.tmdb}/releases`));
      return f && f.page ? new Response(f.page) : new Response("error", { status: 500 });
    }
    throw new Error("Unexpected URL " + url);
  }) as typeof fetch;
  (globalThis as any).__inCinemaCache = undefined;
  try {
    const first = await listRoute.GET();
    assert.equal(first.status, 200);
    assert.equal(first.headers.get("cache-control"), "public, s-maxage=3600, stale-while-revalidate=21600");
    const data = await first.json() as any;
    assert.equal(data.title, "În cinema");
    assert.ok(data.updatedAt);
    assert.equal(data.metas.length, 4);
    assert.deepEqual(data.metas.map((m: any) => [m.digital_release_date, m.digitalReleaseDate, m.digital_status]), [
      ["2026-11-24", "2026-11-24", "released"],
      ["2027-07-02", "2027-07-02", "announced"],
      [null, null, "unknown"],
      [null, null, "unknown"],
    ]);
    assert.equal(data.metas[0].theatrical_release_date, today);
    assert.equal(data.metas[0].name, "Released movie");

    const call = (imdbId: string) => detailRoute.GET(new Request("http://localhost/api/v1/catalog/in-cinema/" + imdbId), { params: Promise.resolve({ imdbId }) });
    const detail = await call("tt1000001");
    assert.equal(detail.status, 200);
    assert.deepEqual(await detail.json(), data.metas[0]);
    assert.equal(detail.headers.get("cache-control"), first.headers.get("cache-control"));
    assert.equal(detail.headers.get("access-control-allow-origin"), "*");
    assert.equal(detail.headers.get("x-cache"), "hit");
    assert.equal((await call("tt9999999")).status, 404);
    assert.equal((await call("invalid")).status, 404);
    assert.equal(cinemaCalls, 1);

    // Expired entries are returned immediately and refreshed in the background.
    (globalThis as any).__inCinemaCache.at = Date.now() - 6 * 60 * 60 * 1000;
    const stale = await call("tt1000002");
    assert.equal(stale.headers.get("x-cache"), "stale");
    await (globalThis as any).__inCinemaInflight;
    assert.equal(cinemaCalls, 2);

    assert.equal((await buildInCinema()).metas[0].id, "tt1000001");
  } finally {
    globalThis.fetch = original;
    (globalThis as any).__inCinemaCache = undefined;
  }
});
