export const RATING_SOURCES = ["imdb", "tomatoes", "tomatoesAudience", "metacritic", "metacriticUser", "letterboxd", "tmdb", "trakt", "rogerebert", "myanimelist"] as const;
export type RatingSource = (typeof RATING_SOURCES)[number];

export function defaultRatingSources(): RatingSource[] {
  return ["imdb", "tomatoes", "metacritic", "letterboxd"];
}

export function isRatingSource(value: unknown): value is RatingSource {
  return typeof value === "string" && (RATING_SOURCES as readonly string[]).includes(value);
}

export function validRatingSources(value: unknown): value is RatingSource[] {
  return Array.isArray(value) && value.length <= 10 && value.every(isRatingSource) && new Set(value).size === value.length;
}

export const RATING_SOURCES_ERROR = "rating_sources must be an array of up to 10 unique sources: " + RATING_SOURCES.join(", ");

export function publicRatingSources(value: unknown): RatingSource[] {
  return validRatingSources(value) ? [...value] : defaultRatingSources();
}

export function settingsRatingSources(body: unknown): { present: boolean; value: unknown } {
  const root = body && typeof body === "object" && !Array.isArray(body) ? body as Record<string, unknown> : {};
  const nested = root.settings && typeof root.settings === "object" && !Array.isArray(root.settings) ? root.settings as Record<string, unknown> : {};
  // Match mergeSettings precedence: nested settings override top-level settings.
  for (const src of [nested, root]) {
    for (const key of ["rating_sources", "ratingSources"]) {
      if (Object.prototype.hasOwnProperty.call(src, key) && src[key] !== undefined) return { present: true, value: src[key] };
    }
  }
  return { present: false, value: undefined };
}

export const RATING_SOURCE_LABELS = {
  imdb: "IMDb",
  tomatoes: "Rotten Tomatoes (critics)",
  tomatoesAudience: "Rotten Tomatoes (audience)",
  metacritic: "Metacritic",
  metacriticUser: "Metacritic (users)",
  letterboxd: "Letterboxd",
  tmdb: "TMDB",
  trakt: "Trakt",
  rogerebert: "Roger Ebert",
  myanimelist: "MyAnimeList",
} as const;
