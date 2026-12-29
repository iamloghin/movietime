import { digitalFields, fetchMovieReleases, summarizeReleases } from "./digital-release";
import { KNOWN_RO_TITLES } from "./in-cinema-titles";
// "În cinema": recent movies currently playing in Romanian cinemas, with known digital release dates.

export const CINEMAGIA_UA =
  "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";
const PROGRAM_URL = "https://www.cinemagia.ro/program-cinema/bucuresti/";
const FRESH_MS = 5 * 60 * 60 * 1000; // in-memory TTL: 5 hours
const STALE_MS = 24 * 60 * 60 * 1000; // serve stale up to 24h while refreshing
const THEATRICAL_WINDOW_DAYS = 75;
const MAX_ITEMS = 25;

export type InCinemaMeta = {
  id: string;
  type: "movie";
  name: string;
  poster: string;
  background: string;
  releaseInfo: string;
  description: string;
  imdbRating: string;
  digital_release_date?: string | null;
  digitalReleaseDate?: string | null;
  digital_status?: "released" | "announced" | "unknown";
  digitalStatus?: "released" | "announced" | "unknown";
  theatrical_release_date?: string | null;
  theatricalReleaseDate?: string | null;
};

export type InCinemaPayload = { title: string; updatedAt: string; metas: InCinemaMeta[] };

type Candidate = {
  url: string;
  title: string;
  year: string;
  romanianTitle: string;
  showtimes: number;
  releaseAt?: number | null;
};

async function fetchText(url: string, timeoutMs = 12000): Promise<string> {
  const ctrl = new AbortController();
  const timer = setTimeout(() => ctrl.abort(), timeoutMs);
  try {
    const res = await fetch(url, {
      redirect: "follow",
      signal: ctrl.signal,
      headers: {
        "User-Agent": CINEMAGIA_UA,
        "Accept-Language": "ro-RO,ro;q=0.9,en-US;q=0.8",
        Accept: url.includes("cinemeta")
          ? "application/json,*/*;q=0.8"
          : "text/html,application/xhtml+xml,application/xml;q=0.9,image/avif,image/webp,*/*;q=0.8",
        ...(url.includes("cinemagia.ro")
          ? {
              "Upgrade-Insecure-Requests": "1",
              "Sec-Fetch-Dest": "document",
              "Sec-Fetch-Mode": "navigate",
              "Sec-Fetch-Site": "none",
              "Sec-Fetch-User": "?1",
              "sec-ch-ua": '"Google Chrome";v="131", "Chromium";v="131", "Not_A Brand";v="24"',
              "sec-ch-ua-mobile": "?0",
              "sec-ch-ua-platform": '"Windows"',
            }
          : {}),
      },
      cache: "no-store",
    });
    if (!res.ok) throw new Error(`HTTP ${res.status} for ${url}`);
    return await res.text();
  } finally {
    clearTimeout(timer);
  }
}

function decode(text: string): string {
  return text
    .replace(/&amp;/g, "&")
    .replace(/&quot;/g, '"')
    .replace(/&#0?39;|&apos;/g, "'")
    .replace(/&nbsp;/g, " ")
    .replace(/&#(\d+);/g, (_, n) => String.fromCodePoint(Number(n)))
    .trim();
}

function stripTags(html: string): string {
  return decode(html.replace(/<[^>]+>/g, " ").replace(/\s+/g, " "));
}

/** Movies with real showtimes today (skips presale / upcoming cards). */
export function parseProgram(html: string): Candidate[] {
  const out: Candidate[] = [];
  const seen = new Set<string>();
  for (const block of html.split('<div class="program_cinema_show').slice(1)) {
    const head = /<h2>\s*<a href="(https:\/\/www\.cinemagia\.ro\/filme\/[^"]+)"[^>]*>(.*?)<\/a>\s*(?:<span>\((\d{4})\)<\/span>)?/s.exec(block);
    if (!head) continue;
    const showtimes = (block.match(/\b\d{1,2}:\d{2}\b/g) || []).length;
    if (showtimes === 0) continue;
    if (seen.has(head[1])) continue;
    seen.add(head[1]);
    const ro = /<div class="title_ro">(.*?)<\/div>/s.exec(block);
    out.push({
      url: head[1],
      title: stripTags(head[2]),
      year: head[3] || "",
      romanianTitle: ro ? stripTags(ro[1]) : "",
      showtimes,
    });
  }
  return out;
}

function parseRoDate(text: string): Date | null {
  const m = /^(\d{2})\.(\d{2})\.(\d{4})$/.exec(text.trim());
  if (!m) return null;
  return new Date(Date.UTC(Number(m[3]), Number(m[2]) - 1, Number(m[1])));
}

export function parseMoviePage(html: string): { imdb: string | null; premiereRo: Date | null; premiereIntl: Date | null } {
  const imdb = /imdb\.com(?:\\)?\/title(?:\\)?\/(tt\d+)/.exec(html);
  const text = stripTags(html);
  const ro = /Premiera în România\s*(\d{2}\.\d{2}\.\d{4})/.exec(text);
  const intl = /Premiera internațională\s*(\d{2}\.\d{2}\.\d{4})/.exec(text);
  return {
    imdb: imdb ? imdb[1] : null,
    premiereRo: ro ? parseRoDate(ro[1]) : null,
    premiereIntl: intl ? parseRoDate(intl[1]) : null,
  };
}

function normalizeTitle(value: string): string {
  return value
    .normalize("NFD")
    .replace(/[\u0300-\u036f]/g, "")
    .toLowerCase()
    .replace(/&/g, " and ")
    .replace(/[^a-z0-9]+/g, " ")
    .trim();
}

type CinemetaMeta = Record<string, unknown>;

async function cinemetaById(id: string): Promise<CinemetaMeta | null> {
  try {
    const data = JSON.parse(await fetchText(`https://v3-cinemeta.strem.io/meta/movie/${id}.json`));
    return data && typeof data.meta === "object" ? (data.meta as CinemetaMeta) : null;
  } catch {
    return null;
  }
}

async function cinemetaSearch(title: string, year: string): Promise<CinemetaMeta | null> {
  try {
    const data = JSON.parse(
      await fetchText(`https://v3-cinemeta.strem.io/catalog/movie/top/search=${encodeURIComponent(title)}.json`),
    );
    const metas: CinemetaMeta[] = Array.isArray(data?.metas) ? data.metas : [];
    const want = normalizeTitle(title);
    const match = metas.find((m) => {
      const name = normalizeTitle(String(m.name || ""));
      const y = String(m.releaseInfo || m.year || "").slice(0, 4);
      return name === want && (!year || !y || Math.abs(Number(y) - Number(year)) <= 1);
    });
    return match ?? null;
  } catch {
    return null;
  }
}

function str(value: unknown): string {
  return typeof value === "string" ? value : typeof value === "number" ? String(value) : "";
}

async function mapLimit<T, R>(items: T[], limit: number, fn: (item: T) => Promise<R>): Promise<R[]> {
  const results: R[] = new Array(items.length);
  let next = 0;
  await Promise.all(
    Array.from({ length: Math.min(limit, items.length) }, async () => {
      while (next < items.length) {
        const i = next++;
        results[i] = await fn(items[i]);
      }
    }),
  );
  return results;
}

type CinemaCityFilm = { id?: string; name?: string; releaseDate?: string; releaseYear?: string | null };

const CINEMA_CITY_URL = "https://www.cinemacity.ro/ro/data-api-service/v1/quickbook/10107/films/until/";

function cleanCinemaCityName(name: string): string {
  return name
    .replace(/\s+(hu dub|ua dub|dub|d)$/i, "")
    .replace(/\s+Inf V$/i, "")
    .replace(/\s+/g, " ")
    .trim();
}

/** Fallback when Cinemagia blocks the server: Cinema City Romania theatrical list (release dates included). */
async function cinemaCityCandidates(now: Date): Promise<Candidate[]> {
  const until = new Date(now.getTime() + 7 * 86400000).toISOString().slice(0, 10);
  const data = JSON.parse(await fetchText(`${CINEMA_CITY_URL}${until}?attr=&lang=ro_RO`));
  const films: CinemaCityFilm[] = Array.isArray(data?.body?.films) ? data.body.films : [];
  const out: Candidate[] = [];
  const seen = new Set<string>();
  for (const f of films) {
    const raw = String(f.name || "");
    if (!raw || /^(proiectie|proiecție)/i.test(raw) || /live viewing|encore/i.test(raw)) continue;
    const name = cleanCinemaCityName(raw);
    const key = normalizeTitle(name);
    if (!key || seen.has(key)) continue;
    const release = f.releaseDate ? new Date(f.releaseDate) : null;
    if (release && Number.isFinite(release.getTime())) {
      const ageDays = (now.getTime() - release.getTime()) / 86400000;
      if (ageDays < -1 || ageDays > THEATRICAL_WINDOW_DAYS) continue;
    }
    const year = String(f.releaseYear || "");
    if (year && Number(year) < now.getUTCFullYear() - 1) continue;
    seen.add(key);
    out.push({ url: "", title: name, year, romanianTitle: name, showtimes: 1, releaseAt: release ? release.getTime() : null } as Candidate);
  }
  return out;
}

function knownImdb(cand: Candidate): string | null {
  return KNOWN_RO_TITLES[normalizeTitle(cand.title)] ?? KNOWN_RO_TITLES[normalizeTitle(cand.romanianTitle)] ?? null;
}

export async function buildInCinema(now = new Date()): Promise<InCinemaPayload> {
  let program: Candidate[] = [];
  try {
    program = parseProgram(await fetchText(PROGRAM_URL));
  } catch {
    program = [];
  }
  if (program.length === 0) program = await cinemaCityCandidates(now);
  const resolved = await mapLimit(program, 6, async (cand) => {
    let page = { imdb: null as string | null, premiereRo: null as Date | null, premiereIntl: null as Date | null };
    if (cand.url) {
      try {
        page = parseMoviePage(await fetchText(cand.url));
      } catch {
        // keep going; fall back to Cinemeta search
      }
    } else if (cand.releaseAt) {
      page.premiereRo = new Date(cand.releaseAt);
    }
    if (!page.imdb) page.imdb = knownImdb(cand);
    const yearNum = Number(cand.year);
    if (yearNum && yearNum < now.getUTCFullYear() - 1) return null; // classics / re-releases

    const premiere = page.premiereRo ?? page.premiereIntl;
    if (premiere) {
      const ageDays = (now.getTime() - premiere.getTime()) / 86400000;
      if (ageDays < -1) return null; // premiere still in the future (sneak previews only)
      if (ageDays > THEATRICAL_WINDOW_DAYS) return null; // past typical theatrical window
    } else if (yearNum && yearNum < now.getUTCFullYear()) {
      return null;
    }

    let meta: CinemetaMeta | null = page.imdb ? await cinemetaById(page.imdb) : null;
    if (!meta || !/^tt\d+$/.test(str(meta.id))) {
      meta = (await cinemetaSearch(cand.title, cand.year)) ?? (cand.romanianTitle ? await cinemetaSearch(cand.romanianTitle, cand.year) : null);
    }
    const id = meta ? str(meta.id) : page.imdb || "";
    if (!/^tt\d+$/.test(id)) return null;
    const releaseInfo = meta ? str(meta.releaseInfo) || str(meta.year) : cand.year;
    const metaYear = Number(releaseInfo.slice(0, 4));
    if (metaYear && metaYear < now.getUTCFullYear() - 1) return null;

    const item: InCinemaMeta = {
      id,
      type: "movie",
      name: (meta && str(meta.name)) || cand.title,
      poster: (meta && str(meta.poster)) || `https://images.metahub.space/poster/small/${id}/img`,
      background: (meta && str(meta.background)) || `https://images.metahub.space/background/medium/${id}/img`,
      releaseInfo: releaseInfo || cand.year,
      description: meta ? str(meta.description) : "",
      imdbRating: meta ? str(meta.imdbRating) : "",
    };
    return {
      item,
      premiere: premiere ? premiere.getTime() : 0,
      localPremiere: Boolean(page.premiereRo),
      moviedbId: meta?.moviedb_id,
      showtimes: cand.showtimes,
    };
  });

  const seen = new Set<string>();
  const selected: NonNullable<(typeof resolved)[number]>[] = [];
  for (const r of resolved) {
    if (!r || seen.has(r.item.id)) continue;
    seen.add(r.item.id);
    selected.push(r);
    if (selected.length >= MAX_ITEMS) break;
  }
  let incomplete = false;
  const metas = await mapLimit(selected, 3, async (r) => {
    const fetched = await fetchMovieReleases(r.item.id, r.moviedbId);
    const releases = summarizeReleases(fetched ?? []);
    if (fetched === null) {
      incomplete = true;
      const previous = g.__inCinemaCache?.payload.metas.find((m) => m.id === r.item.id);
      if (previous?.digital_release_date) releases.digital = previous.digital_release_date;
    }
    const sourceDate = r.premiere ? new Date(r.premiere).toISOString().slice(0, 10) : null;
    const theatrical = (r.localPremiere ? sourceDate : null) ?? releases.theatricalRo ?? sourceDate ?? releases.theatrical;
    const item: InCinemaMeta = { ...r.item, ...digitalFields(releases.digital, now) };
    if (theatrical) {
      item.theatrical_release_date = theatrical;
      item.theatricalReleaseDate = theatrical;
    }
    return item;
  });
  const payload: InCinemaPayload = { title: "În cinema", updatedAt: new Date().toISOString(), metas };
  if (incomplete) incompletePayloads.add(payload);
  return payload;
}

type CacheState = { payload: InCinemaPayload; at: number };
const g = globalThis as unknown as { __inCinemaCache?: CacheState; __inCinemaInflight?: Promise<InCinemaPayload> };

const incompletePayloads = new WeakSet<InCinemaPayload>();

function refresh(): Promise<InCinemaPayload> {
  if (!g.__inCinemaInflight) {
    g.__inCinemaInflight = buildInCinema()
      .then((payload) => {
        if (payload.metas.length > 0) {
          // Normal TTL, but try again after 5 minutes if some TMDB lookups failed.
          const at = incompletePayloads.has(payload) ? Date.now() - FRESH_MS + 5 * 60 * 1000 : Date.now();
          g.__inCinemaCache = { payload, at };
        }
        return payload;
      })
      .finally(() => {
        g.__inCinemaInflight = undefined;
      });
  }
  return g.__inCinemaInflight;
}

type CinemaResult = { payload: InCinemaPayload; cache: "hit" | "stale" | "miss" };

export async function getInCinema(): Promise<CinemaResult> {
  const result = await getCachedInCinema();
  // A cached future date may have arrived since the catalog was refreshed.
  const now = new Date();
  return {
    cache: result.cache,
    payload: {
      ...result.payload,
      metas: result.payload.metas.map((m) => ({ ...m, ...digitalFields(m.digital_release_date, now) })),
    },
  };
}

async function getCachedInCinema(): Promise<CinemaResult> {
  const cached = g.__inCinemaCache;
  const age = cached ? Date.now() - cached.at : Infinity;
  if (cached && age < FRESH_MS) return { payload: cached.payload, cache: "hit" };
  if (cached && age < STALE_MS) {
    refresh().catch(() => undefined);
    return { payload: cached.payload, cache: "stale" };
  }
  try {
    const payload = await refresh();
    if (payload.metas.length === 0 && cached) return { payload: cached.payload, cache: "stale" };
    return { payload, cache: "miss" };
  } catch (err) {
    if (cached) return { payload: cached.payload, cache: "stale" };
    throw err;
  }
}
