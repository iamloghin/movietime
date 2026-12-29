export const SECRET_PROVIDERS = {
  mdblist: "MDBList",
  refract: "Refract",
  trakt: "Trakt",
  tmdb: "TMDB",
  tmdb_token: "TMDB read access token",
  rpdb: "RPDB",
} as const;

export type SecretProvider = keyof typeof SECRET_PROVIDERS;

export function isSecretProvider(value: string): value is SecretProvider {
  return Object.prototype.hasOwnProperty.call(SECRET_PROVIDERS, value);
}
