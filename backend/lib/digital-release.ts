export type ReleaseRow = { country: string; date: string; type: string };
export type DigitalStatus = "released" | "announced" | "unknown";

function clean(html: string): string {
  return html.replace(/<[^>]+>/g, " ").replace(/&nbsp;/g, " ").replace(/\s+/g, " ").trim();
}

/** TMDB English release pages use MM/DD/YYYY. */
export function parseTmdbReleases(html: string): ReleaseRow[] {
  const rows: ReleaseRow[] = [];
  for (const table of html.matchAll(/<table\b[^>]*class="[^"]*\breleases\b[^"]*"[^>]*>([\s\S]*?)<\/table>/gi)) {
    const content = table[1];
    const country = /<h2\b[^>]*\bid="([A-Z]{2})"/i.exec(content)?.[1]?.toUpperCase() ?? "";
    const body = /<tbody[^>]*>([\s\S]*?)<\/tbody>/i.exec(content)?.[1] ?? "";
    for (const tr of body.matchAll(/<tr[^>]*>([\s\S]*?)<\/tr>/gi)) {
      const cells = [...tr[1].matchAll(/<td[^>]*>([\s\S]*?)<\/td>/gi)].map((c) => clean(c[1]));
      if (cells.length < 3) continue;
      const m = /^(\d{2})\/(\d{2})\/(\d{4})$/.exec(cells[0]);
      if (!m) continue;
      const date = `${m[3]}-${m[1]}-${m[2]}`;
      const parsed = new Date(date + "T00:00:00Z");
      if (!Number.isFinite(parsed.getTime()) || parsed.toISOString().slice(0, 10) !== date) continue;
      rows.push({ country, date, type: cells[2] });
    }
  }
  return rows;
}

export function todayInRomania(now = new Date()): string {
  const parts = new Intl.DateTimeFormat("en-CA", {
    timeZone: "Europe/Bucharest", year: "numeric", month: "2-digit", day: "2-digit",
  }).formatToParts(now);
  const get = (type: string) => parts.find((p) => p.type === type)?.value ?? "";
  return `${get("year")}-${get("month")}-${get("day")}`;
}

export function digitalFields(date: string | null | undefined, now = new Date()) {
  const value = date || null;
  const status: DigitalStatus = !value ? "unknown" : value <= todayInRomania(now) ? "released" : "announced";
  return {
    digital_release_date: value,
    digitalReleaseDate: value,
    digital_status: status,
    digitalStatus: status,
  };
}

export function summarizeReleases(rows: ReleaseRow[]): { digital: string | null; theatricalRo: string | null; theatrical: string | null } {
  // Only entries explicitly listed as Digital. Physical, TV and festival dates are not digital release dates.
  const digital = rows.filter((r) => r.type.toLowerCase() === "digital").map((r) => r.date).sort();
  const theatrical = rows.filter((r) => /^theatrical(?: \(limited\))?$/i.test(r.type));
  const all = theatrical.map((r) => r.date).sort();
  const ro = theatrical.filter((r) => r.country === "RO").map((r) => r.date).sort();
  return { digital: digital[0] ?? null, theatricalRo: ro[0] ?? null, theatrical: all[0] ?? null };
}

async function get(url: string): Promise<string> {
  const res = await fetch(url, {
    redirect: "follow",
    signal: AbortSignal.timeout(10000),
    cache: "no-store",
    headers: { "User-Agent": "curl/8.0", "Accept-Language": "en-US,en;q=0.9", Accept: "text/html,application/json;q=0.9" },
  });
  if (!res.ok) throw new Error(`HTTP ${res.status} for ${url}`);
  return await res.text();
}

async function tmdbFromWikidata(imdb: string): Promise<string | null> {
  try {
    const q = encodeURIComponent(`SELECT ?tmdb WHERE { ?item wdt:P345 "${imdb}" ; wdt:P4947 ?tmdb . } LIMIT 1`);
    const data = JSON.parse(await get(`https://query.wikidata.org/sparql?format=json&query=${q}`));
    const value = data?.results?.bindings?.[0]?.tmdb?.value;
    return typeof value === "string" && /^\d+$/.test(value) ? value : null;
  } catch {
    return null;
  }
}

export async function fetchMovieReleases(imdb: string, moviedbId: unknown): Promise<ReleaseRow[] | null> {
  let tmdb = (typeof moviedbId === "number" || typeof moviedbId === "string") && /^\d+$/.test(String(moviedbId))
    ? String(moviedbId)
    : null;
  if (!tmdb && /^tt\d+$/.test(imdb)) tmdb = await tmdbFromWikidata(imdb);
  if (!tmdb) return [];
  const url = `https://www.themoviedb.org/movie/${tmdb}/releases?language=en-US`;
  let lastError = "";
  for (let attempt = 0; attempt < 3; attempt++) {
    try {
      if (attempt > 0) await new Promise((resolve) => setTimeout(resolve, 400 * attempt));
      const html = await get(url);
      // Do not treat an unexpected 200 response as evidence that no digital release is listed.
      if (!/<section class="main_content content"|<table[^>]*class="card releases"/.test(html)) throw new Error("Unexpected TMDB release page");
      return parseTmdbReleases(html);
    } catch (err) {
      lastError = err instanceof Error ? err.message : String(err);
    }
  }
  console.warn("Digital release lookup failed for", imdb, lastError);
  return null;
}
