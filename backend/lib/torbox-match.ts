// Title / year / episode matching for the read-only torbox-fallback addon.
// Pure functions only (no I/O), so they can be unit tested directly.

export const VIDEO_EXTENSIONS = ["mkv", "mp4", "avi", "mov", "m4v", "webm", "ts"];

const ROMAN: Record<string, string> = {
  ii: "2",
  iii: "3",
  iv: "4",
  vi: "6",
  vii: "7",
  viii: "8",
  ix: "9",
  xi: "11",
  xii: "12",
};

const JUNK_TOKENS = new Set([
  "sample",
  "trailer",
  "trailers",
  "extra",
  "extras",
  "featurette",
  "featurettes",
  "deleted",
  "interview",
  "bonus",
]);

const ROMANIAN_MAP: Record<string, string> = {
  "ă": "a", "â": "a", "Ă": "a", "Â": "a",
  "î": "i", "Î": "i",
  "ș": "s", "ş": "s", "Ș": "s", "Ş": "s",
  "ț": "t", "ţ": "t", "Ț": "t", "Ţ": "t",
  // Cinemeta sometimes serves mis-encoded Romanian titles with tilde vowels.
  "ã": "a", "Ã": "a", "ĩ": "i", "ũ": "u",
};

export function normalizeText(input: string): string {
  return (input || "")
    .replace(/[ăâĂÂîÎșşȘŞțţȚŢãÃĩũ]/g, (c) => ROMANIAN_MAP[c] ?? c)
    .normalize("NFD")
    .replace(/[\u0300-\u036f]/g, "")
    .replace(/ß/g, "ss")
    .replace(/[øØ]/g, "o")
    .replace(/[æÆ]/g, "ae")
    .replace(/[łŁ]/g, "l")
    .replace(/đ/g, "d")
    .toLowerCase()
    .replace(/&/g, " and ")
    .replace(/['’`]/g, "")
    .replace(/[^a-z0-9]+/g, " ")
    .trim()
    .replace(/\s+/g, " ");
}

export function tokenize(input: string): string[] {
  const norm = normalizeText(input);
  if (!norm) return [];
  return norm.split(" ").map((t) => ROMAN[t] ?? t);
}

export function extensionOf(name: string): string {
  const base = (name || "").split(/[?#]/)[0];
  const idx = base.lastIndexOf(".");
  if (idx < 0) return "";
  return base.slice(idx + 1).toLowerCase();
}

export function isVideoFile(name: string): boolean {
  return VIDEO_EXTENSIONS.includes(extensionOf(name));
}

export function isJunkFile(pathOrName: string): boolean {
  const parts = (pathOrName || "").split(/[\\/]/);
  for (const part of parts) {
    const tokens = normalizeText(part.replace(/\.[a-z0-9]{2,4}$/i, "")).split(" ");
    if (tokens.some((t) => JUNK_TOKENS.has(t))) return true;
    if (/behind[ ._-]*the[ ._-]*scenes/i.test(part)) return true;
  }
  return false;
}

export type EpisodeRef = { season: number; episodes: number[] };

function expandRange(start: number, end: number | null): number[] {
  if (end === null || end < start || end - start > 60) return [start];
  const out: number[] = [];
  for (let i = start; i <= end; i++) out.push(i);
  return out;
}

/** Extract season/episode references from a release name. */
export function parseEpisodeRefs(input: string): EpisodeRef[] {
  const text = (input || "").replace(/[._]/g, " ");
  const refs: EpisodeRef[] = [];

  // S01E02, S01E02E03, S01E02-E03, S01E02-03, S01 E02
  const se = /\bs(\d{1,2})\s*e(\d{1,3})((?:\s*(?:-\s*e?|e|\+\s*e?)\s*\d{1,3})*)/gi;
  let m: RegExpExecArray | null;
  while ((m = se.exec(text))) {
    const season = Number(m[1]);
    const first = Number(m[2]);
    const tail = m[3] || "";
    const episodes = [first];
    const extra = [...tail.matchAll(/(-\s*e?|e|\+\s*e?)\s*(\d{1,3})/gi)];
    let prev = first;
    for (const ex of extra) {
      const n = Number(ex[2]);
      if (ex[1].startsWith("-") && !/e/i.test(ex[1])) {
        for (const v of expandRange(prev, n)) if (!episodes.includes(v)) episodes.push(v);
      } else if (!episodes.includes(n)) {
        episodes.push(n);
      }
      prev = n;
    }
    refs.push({ season, episodes });
  }

  // 1x02, 01x02, 1x02-03
  const xx = /(?:^|[^a-z0-9])(\d{1,2})x(\d{1,3})(?:\s*-\s*(\d{1,3}))?(?![0-9])/gi;
  while ((m = xx.exec(text))) {
    refs.push({ season: Number(m[1]), episodes: expandRange(Number(m[2]), m[3] ? Number(m[3]) : null) });
  }

  // Season 1 Episode 2 / Season 1 Ep 2
  const words = /\bseason\s*(\d{1,2})\s*(?:episode|ep)\s*(\d{1,3})(?:\s*(?:-|and|&)\s*(?:episode\s*|ep\s*)?(\d{1,3}))?/gi;
  while ((m = words.exec(text))) {
    refs.push({ season: Number(m[1]), episodes: expandRange(Number(m[2]), m[3] ? Number(m[3]) : null) });
  }

  return refs;
}

export function seasonOfPack(input: string): number | null {
  const text = normalizeText(input);
  if (!text) return null;
  if (parseEpisodeRefs(input).length) return null;
  // S02, Season 2, Sezonul 2, Sezon 2
  const m = /(?:^| )(?:s|season|sezonul|sezon) ?(\d{1,2})(?! ?e\d)(?: |$)/i.exec(text);
  if (m) return Number(m[1]);
  return null;
}

/**
 * Episode numbers from a filename that has no season marker, e.g.
 * "E02", "Ep02", "Ep.02", "Episodul 2", "Episode 2", "02 - Title", "Show - 02", "02.mkv".
 */
export function parseEpisodeOnly(input: string): number[] {
  const raw = (input || "").split(/[\\/]/).pop() || "";
  const base = raw.replace(/\.[a-z0-9]{2,4}$/i, "");
  const out: number[] = [];
  const add = (n: number) => {
    if (Number.isFinite(n) && n > 0 && n < 1000 && !out.includes(n)) out.push(n);
  };
  const text = base.replace(/[._]/g, " ");
  // E02, Ep02, Ep 02, Episode 2, Episodul 2, Episod 2 (not preceded by season marker)
  for (const m of text.matchAll(/(?:^|[^a-z0-9])(?:e|ep|episode|episodul|episod)\s*(\d{1,3})(?![0-9p])/gi)) {
    const before = text.slice(Math.max(0, (m.index ?? 0) - 4), m.index ?? 0);
    if (/s\d{1,2}\s*$/i.test(before)) continue;
    add(Number(m[1]));
  }
  if (out.length) return out;
  // Leading episode number: "02 - Title", "02 Title"
  const lead = /^\s*(\d{1,3})\s*(?:-|$|\s)/.exec(text);
  if (lead && !/^(19|20)\d{2}$/.test(lead[1])) add(Number(lead[1]));
  // Trailing episode number: "Show Name - 02", "Show Name 02"
  const trail = /(?:^|\s|-)(\d{1,3})\s*$/.exec(text);
  if (trail && !/^(19|20)\d{2}$/.test(trail[1]) && !/\d{3,4}p\s*$/i.test(text)) add(Number(trail[1]));
  return out;
}

export function yearsIn(input: string): number[] {
  const text = (input || "").replace(/[._()\[\]-]/g, " ");
  const out: number[] = [];
  for (const m of text.matchAll(/(?:^|[^0-9])((?:19|20)\d{2})(?![0-9])/g)) {
    const y = Number(m[1]);
    if (y >= 1900 && y <= 2099 && !out.includes(y)) out.push(y);
  }
  return out;
}

export function resolutionRank(name: string): number {
  const n = (name || "").toLowerCase();
  if (/(2160p|4k|uhd)/.test(n)) return 4;
  if (/1080[pi]/.test(n)) return 3;
  if (/720[pi]/.test(n)) return 2;
  if (/480[pi]/.test(n)) return 1;
  return 0;
}

export function resolutionLabel(name: string): string {
  const rank = resolutionRank(name);
  if (rank === 4) return "4K";
  if (rank === 3) return "1080p";
  if (rank === 2) return "720p";
  if (rank === 1) return "480p";
  const m = /(\d{3,4})p/i.exec(name || "");
  return m ? m[1] + "p" : "SD";
}

export function humanSize(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes <= 0) return "";
  const units = ["B", "KB", "MB", "GB", "TB"];
  let value = bytes;
  let unit = 0;
  while (value >= 1024 && unit < units.length - 1) {
    value /= 1024;
    unit++;
  }
  return (unit >= 3 ? value.toFixed(2) : value.toFixed(unit === 0 ? 0 : 1)) + " " + units[unit];
}

function containsSequence(haystack: string[], needle: string[]): boolean {
  if (!needle.length || needle.length > haystack.length) return false;
  for (let i = 0; i + needle.length <= haystack.length; i++) {
    let ok = true;
    for (let j = 0; j < needle.length; j++) {
      if (haystack[i + j] !== needle[j]) {
        ok = false;
        break;
      }
    }
    if (ok) return true;
  }
  return false;
}

const RELEASE_TAGS = new Set([
  "the", "a", "an", "and", "of", "1080p", "1080i", "720p", "480p", "2160p", "4k", "uhd", "hdr", "hdr10", "dv", "sdr",
  "bluray", "blu", "ray", "brrip", "bdrip", "bdremux", "remux", "web", "webdl", "webrip", "dl", "rip", "hdtv", "dvdrip", "dvd",
  "hdrip", "x264", "x265", "h264", "h265", "hevc", "avc", "xvid", "divx", "aac", "ac3", "eac3", "dts", "ddp", "dd", "atmos",
  "truehd", "flac", "mp3", "multi", "dual", "audio", "sub", "subs", "subbed", "dubbed", "proper", "repack", "extended", "remastered",
  "uncut", "unrated", "directors", "cut", "imax", "limited", "internal", "complete", "nf", "amzn", "dsnp", "hmax", "atvp",
  "season", "episode", "ep", "eng", "english", "ro", "ron", "romana", "romanian", "ita", "fre", "french", "ger", "german", "spa", "spanish", "hun",
  "10bit", "8bit", "5", "1", "7", "hc", "hd", "sd", "cam", "ts", "tc", "scr", "r5", "3d", "hsbs", "ou", "hybrid", "criterion",
]);

function isYearToken(t: string): boolean {
  return /^(19|20)\d{2}$/.test(t);
}

function isBoundaryToken(t: string): boolean {
  return isYearToken(t) || RELEASE_TAGS.has(t) || /^\d{3,4}p$/.test(t) || /^s\d{1,2}(e\d{1,3})*$/.test(t) || /^\d{1,2}x\d{1,3}$/.test(t);
}

/**
 * Like containsSequence, but the title must not be immediately followed by another
 * title word (e.g. "The Matrix" must not match "The Matrix Reloaded").
 * When loose=true (used for folder/item names that carry episode markers), the
 * following-token check is skipped.
 */
function containsTitle(haystack: string[], needle: string[], loose = false): boolean {
  if (!needle.length || needle.length > haystack.length) return false;
  for (let i = 0; i + needle.length <= haystack.length; i++) {
    let ok = true;
    for (let j = 0; j < needle.length; j++) {
      if (haystack[i + j] !== needle[j]) {
        ok = false;
        break;
      }
    }
    if (!ok) continue;
    if (loose) return true;
    const next = haystack[i + needle.length];
    if (next === undefined || isBoundaryToken(next)) return true;
    // Allow when a year appears later and everything between is tags/years.
    const rest = haystack.slice(i + needle.length);
    const yearIdx = rest.findIndex((t) => isYearToken(t));
    if (yearIdx > 0 && rest.slice(0, yearIdx).every((t) => isBoundaryToken(t))) return true;
  }
  return false;
}

function titleVariants(title: string): string[][] {
  const base = tokenize(title);
  const variants: string[][] = [];
  if (base.length) variants.push(base);
  // Drop a leading article ("The Matrix" vs "Matrix")
  if (base.length > 1 && ["the", "a", "an"].includes(base[0])) variants.push(base.slice(1));
  // "Title: Subtitle" -> main title only, when the main title is distinctive enough
  const main = title.split(/[:\-–—]/)[0];
  if (main && main !== title) {
    const mt = tokenize(main);
    if (mt.length >= 2 || (mt.length === 1 && mt[0].length >= 5)) variants.push(mt);
  }
  return variants;
}

export type MovieMatch = { matched: boolean; confidence: number };

export function matchMovie(candidateText: string, title: string, year: number | null): MovieMatch {
  const tokens = tokenize(candidateText.replace(/\.[a-z0-9]{2,4}$/i, ""));
  const variants = titleVariants(title);
  if (!variants.length) return { matched: false, confidence: 0 };

  let best = -1;
  variants.forEach((variant, index) => {
    if (containsTitle(tokens, variant) && best < 0) best = index;
  });
  if (best < 0) return { matched: false, confidence: 0 };

  const years = yearsIn(candidateText);
  let confidence = best === 0 ? 100 : 80;
  if (year) {
    if (years.includes(year)) confidence += 30;
    else if (years.some((y) => Math.abs(y - year) === 1)) confidence += 10;
    else if (years.length) {
      // A different year in the name usually means a different film (remake/sequel).
      const titleYears = yearsIn(title);
      if (!years.some((y) => titleYears.includes(y))) return { matched: false, confidence: 0 };
    }
  }
  // Prefer tighter names: penalize lots of unrelated leading tokens slightly.
  return { matched: true, confidence };
}

export type SeriesMatch = { matched: boolean; confidence: number };

export function matchSeries(
  fileText: string,
  itemName: string,
  seriesTitle: string | string[],
  season: number,
  episode: number,
): SeriesMatch {
  const titles = (Array.isArray(seriesTitle) ? seriesTitle : [seriesTitle]).filter(Boolean);
  const variants: string[][] = [];
  for (const t of titles) {
    for (const v of titleVariants(t)) {
      if (!variants.some((x) => x.join(" ") === v.join(" "))) variants.push(v);
    }
  }
  if (!variants.length) return { matched: false, confidence: 0 };
  const fileTokens = tokenize(fileText);
  const itemTokens = tokenize(itemName);
  let titleScore = -1;
  variants.forEach((variant, index) => {
    if (titleScore >= 0) return;
    if (containsTitle(fileTokens, variant) || containsTitle(itemTokens, variant, true)) titleScore = index === 0 ? 100 : 80;
  });
  if (titleScore < 0) return { matched: false, confidence: 0 };

  const fileRefs = parseEpisodeRefs(fileText);
  if (fileRefs.some((r) => r.season === season && r.episodes.includes(episode))) {
    const multi = fileRefs.some((r) => r.episodes.length > 1);
    return { matched: true, confidence: titleScore + (multi ? 10 : 20) };
  }
  if (fileRefs.length) return { matched: false, confidence: 0 };

  // Season pack: the item/folder name gives the season (S02, Season 2, Sezonul 2) and the
  // file only carries the episode number (E02, Ep.02, Episodul 2, "02 - ...", "02.mkv").
  const packSeason = seasonOfPack(itemName) ?? seasonOfFolder(fileText);
  if (packSeason !== null && packSeason === season) {
    const eps = parseEpisodeOnly(fileText.split(" ").pop() || fileText);
    const eps2 = parseEpisodeOnly(fileText);
    if (eps.includes(episode) || eps2.includes(episode)) {
      return { matched: true, confidence: titleScore + 15 };
    }
  }

  // File itself has no episode marker: fall back to the item (folder/torrent) name.
  const itemRefs = parseEpisodeRefs(itemName);
  if (itemRefs.some((r) => r.season === season && r.episodes.includes(episode))) {
    return { matched: true, confidence: titleScore + 5 };
  }
  return { matched: false, confidence: 0 };
}

/** Season declared by a folder component of a file path (e.g. "Show/Season 2/02.mkv"). */
export function seasonOfFolder(pathText: string): number | null {
  const parts = (pathText || "").split(/[\\/]/);
  for (const part of parts.slice(0, -1)) {
    const season = seasonOfPack(part);
    if (season !== null) return season;
  }
  // Also check the item-like prefix before the last slash in a combined text.
  const m = /(?:^|[\\/ ])(?:season|sezonul|sezon|s)[ ._-]*(\d{1,2})(?![ ._-]*e\d)/i.exec(pathText || "");
  return m && parts.length > 1 ? Number(m[1]) : null;
}
