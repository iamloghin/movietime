#include "core/movietime_json.h"
#include "core/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>

int mt_profile_id_ok(const char *id) {
  if (!id || !*id) return 0;
  size_t n = strlen(id);
  if (n > 64) return 0;
  for (const unsigned char *p = (const unsigned char *)id; *p; p++)
    if (!isalnum(*p)) return 0;
  return 1;
}

int mt_base_url_ok(const char *url) {
  if (!url || !*url) return 0;
  if (strncmp(url, "https://", 8) && strncmp(url, "http://", 7)) return 0;
  if (strchr(url, ' ') || strchr(url, '\n') || strchr(url, '@')) return 0;
  return strlen(url) < 240;
}

int mt_migrate_base(const char *in, char *out, size_t cap) {
  char b[260];
  if (!in || !*in) return 0;
  mt_normalize_base(in, b, sizeof b);
  if (strcmp(b, MT_LEGACY_URL)) return 0;
  snprintf(out, cap, "%s", MT_DEFAULT_URL);
  return 1;
}

void mt_normalize_base(const char *in, char *out, size_t cap) {
  const char *s = in && *in ? in : MT_DEFAULT_URL;
  snprintf(out, cap, "%s", s);
  size_t n = strlen(out);
  while (n && out[n - 1] == '/') out[--n] = 0;
}

void mt_api_url(const char *base, const char *id, const char *path, char *out, size_t cap) {
  char b[260];
  mt_normalize_base(base, b, sizeof b);
  snprintf(out, cap, "%s/api/v1/profiles/%s%s", b, id ? id : "", path ? path : "");
}

const char *mt_status_message(int status) {
  if (status == 404) return "Invalid User Profile ID";
  if (status == 403) return "This profile is disabled";
  if (status == 0) return "No connection. Check your internet and try again.";
  return "Could not reach the sync server. Try again.";
}

static const char *pick_str(const cJSON *o, const char *a, const char *b, const char *c) {
  const char *s = js_str(o, a, NULL);
  if (s && *s) return s;
  s = js_str(o, b, NULL);
  if (s && *s) return s;
  return js_str(o, c, "");
}

int mt_parse_bootstrap(const cJSON *body, MtProfile *profile, const cJSON **settings, const cJSON **plugins, const cJSON **history) {
  if (profile) memset(profile, 0, sizeof *profile);
  if (settings) *settings = NULL;
  if (plugins) *plugins = NULL;
  if (history) *history = NULL;
  if (!cJSON_IsObject(body)) return 0;
  const cJSON *p = js_obj(body, "profile");
  if (!p) p = body;
  if (profile) {
    snprintf(profile->id, sizeof profile->id, "%s", pick_str(p, "userProfileId", "user_profile_id", "id"));
    snprintf(profile->name, sizeof profile->name, "%s", pick_str(p, "display_name", "displayName", "name"));
    const cJSON *allow = cJSON_GetObjectItemCaseSensitive(p, "allow_user_plugin_edits");
    if (!allow) allow = cJSON_GetObjectItemCaseSensitive(p, "allowUserPluginEdits");
    profile->allow_plugin_edits = cJSON_IsTrue(allow) || (cJSON_IsString(allow) && allow->valuestring && !strcmp(allow->valuestring, "true"));
    profile->disabled = js_bool(p, "disabled", 0) || (cJSON_GetObjectItemCaseSensitive(p, "enabled") && !js_bool(p, "enabled", 1));
  }
  if (settings) {
    const cJSON *s = cJSON_GetObjectItemCaseSensitive(body, "settings");
    if (cJSON_IsObject(s)) *settings = s;
  }
  if (plugins) {
    const cJSON *pl = cJSON_GetObjectItemCaseSensitive(body, "plugins");
    if (cJSON_IsArray(pl) || cJSON_IsObject(pl)) *plugins = pl;
  }
  if (history) {
    const cJSON *h = cJSON_GetObjectItemCaseSensitive(body, "history");
    if (cJSON_IsArray(h) || cJSON_IsObject(h)) *history = h;
  }
  return 1;
}

static int truthy(const cJSON *v, int def) {
  if (!v) return def;
  if (cJSON_IsBool(v)) return cJSON_IsTrue(v);
  if (cJSON_IsNumber(v)) return v->valuedouble != 0;
  if (cJSON_IsString(v) && v->valuestring) return !strcmp(v->valuestring, "true") || !strcmp(v->valuestring, "1");
  return def;
}

static const cJSON *field(const cJSON *o, const char *a, const char *b) {
  const cJSON *v = o ? cJSON_GetObjectItemCaseSensitive(o, a) : NULL;
  if (v) return v;
  return o ? cJSON_GetObjectItemCaseSensitive(o, b) : NULL;
}

static void put_pref(cJSON *prefs, const char *key, const char *val) {
  if (!prefs || !key || !val) return;
  cJSON_DeleteItemFromObjectCaseSensitive(prefs, key);
  cJSON_AddStringToObject(prefs, key, val);
}

static void langs_to_csv(const cJSON *v, char *out, size_t cap) {
  out[0] = 0;
  if (cJSON_IsString(v) && v->valuestring) { snprintf(out, cap, "%s", v->valuestring); return; }
  if (!cJSON_IsArray(v)) return;
  const cJSON *it; int n = 0;
  cJSON_ArrayForEach(it, v) {
    if (!cJSON_IsString(it) || !it->valuestring || !*it->valuestring) continue;
    if (n >= 3) break;
    size_t used = strlen(out);
    snprintf(out + used, cap - used, "%s%s", n ? "," : "", it->valuestring);
    n++;
  }
}

static const char *PREF_KEYS[] = {
  "uiLang", "subsPrefLangs", "subsOnlyPref", "subsContSync", "subsLang", "subsMode",
  "subtitleSize", "subsFont", "subsFontAr", "subsColor", "subsOutlineColor", "subsBgStyle",
  "subsBright", "subsPosPct", "subsPosition", "subsAssStyle",
  "seekStep", "bingeWatch", "enableNextVideo", "nextCard", "showChapters", "seekPreviews",
  "seekPreviewsWait", "skipIntro", "aspectMode", "trailerPlace", "bgTrailer", "bgTrailerVol",
  "defaultAudioTrack", "enableDefaultAudioTrack", NULL
};

cJSON *mt_settings_from_prefs(const cJSON *prefs) {
  cJSON *o = cJSON_CreateObject();
  const char *lang = js_str(prefs, "uiLang", "auto");
  cJSON_AddStringToObject(o, "interface_language", lang);
  cJSON_AddStringToObject(o, "uiLang", lang);
  cJSON *langs = cJSON_CreateArray();
  const char *csv = js_str(prefs, "subsPrefLangs", "");
  char buf[80]; snprintf(buf, sizeof buf, "%s", csv);
  for (char *p = buf; *p; ) {
    char *c = strchr(p, ','); if (c) *c = 0;
    if (*p) cJSON_AddItemToArray(langs, cJSON_CreateString(p));
    if (!c) break; p = c + 1;
  }
  cJSON_AddItemToObject(o, "preferred_subtitle_languages", langs);
  cJSON_AddStringToObject(o, "subsPrefLangs", csv);
  int only = !strcmp(js_str(prefs, "subsOnlyPref", "false"), "true");
  int cont = !strcmp(js_str(prefs, "subsContSync", "false"), "true");
  cJSON_AddBoolToObject(o, "only_preferred_subtitles", only);
  cJSON_AddBoolToObject(o, "continuous_subtitle_autosync", cont);
  cJSON_AddStringToObject(o, "subsOnlyPref", only ? "true" : "false");
  cJSON_AddStringToObject(o, "subsContSync", cont ? "true" : "false");
  cJSON *look = cJSON_CreateObject();
  cJSON *play = cJSON_CreateObject();
  for (int i = 0; PREF_KEYS[i]; i++) {
    const char *k = PREF_KEYS[i];
    const char *v = js_str(prefs, k, NULL);
    if (!v) continue;
    cJSON_AddStringToObject(o, k, v);
    if (!strncmp(k, "subs", 4) || !strcmp(k, "subtitleSize")) cJSON_AddStringToObject(look, k, v);
    if (!strcmp(k, "seekStep") || !strcmp(k, "bingeWatch") || !strcmp(k, "enableNextVideo") || !strcmp(k, "nextCard") ||
        !strcmp(k, "showChapters") || !strcmp(k, "seekPreviews") || !strcmp(k, "seekPreviewsWait") || !strcmp(k, "skipIntro") ||
        !strcmp(k, "aspectMode") || !strcmp(k, "trailerPlace") || !strcmp(k, "bgTrailer") || !strcmp(k, "bgTrailerVol") ||
        !strcmp(k, "defaultAudioTrack") || !strcmp(k, "enableDefaultAudioTrack"))
      cJSON_AddStringToObject(play, k, v);
  }
  cJSON_AddItemToObject(o, "subtitle_appearance", look);
  cJSON_AddItemToObject(o, "playback", play);
  return o;
}

static int apply_one(cJSON *prefs, const char *local, const cJSON *v) {
  if (!v || !local) return 0;
  char tmp[160];
  if (cJSON_IsString(v) && v->valuestring) snprintf(tmp, sizeof tmp, "%s", v->valuestring);
  else if (cJSON_IsBool(v)) snprintf(tmp, sizeof tmp, "%s", cJSON_IsTrue(v) ? "true" : "false");
  else if (cJSON_IsNumber(v)) snprintf(tmp, sizeof tmp, "%g", v->valuedouble);
  else return 0;
  const char *cur = js_str(prefs, local, NULL);
  if (cur && !strcmp(cur, tmp)) return 0;
  put_pref(prefs, local, tmp);
  return 1;
}

int mt_settings_apply(cJSON *prefs, const cJSON *settings) {
  if (!cJSON_IsObject(prefs) || !cJSON_IsObject(settings)) return 0;
  int n = 0;
  const cJSON *lang = field(settings, "interface_language", "uiLang");
  if (!lang) lang = field(settings, "interfaceLanguage", "language");
  n += apply_one(prefs, "uiLang", lang);
  const cJSON *pl = field(settings, "preferred_subtitle_languages", "subsPrefLangs");
  if (pl) { char csv[80]; langs_to_csv(pl, csv, sizeof csv); if (csv[0]) { cJSON *s = cJSON_CreateString(csv); n += apply_one(prefs, "subsPrefLangs", s); cJSON_Delete(s); } }
  const cJSON *only = field(settings, "only_preferred_subtitles", "subsOnlyPref");
  if (only) { cJSON *b = cJSON_CreateBool(truthy(only, 0)); n += apply_one(prefs, "subsOnlyPref", b); cJSON_Delete(b); }
  const cJSON *cont = field(settings, "continuous_subtitle_autosync", "subsContSync");
  if (cont) { cJSON *b = cJSON_CreateBool(truthy(cont, 0)); n += apply_one(prefs, "subsContSync", b); cJSON_Delete(b); }
  const cJSON *look = js_obj(settings, "subtitle_appearance");
  const cJSON *play = js_obj(settings, "playback");
  for (int i = 0; PREF_KEYS[i]; i++) {
    const char *k = PREF_KEYS[i];
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(settings, k);
    if (!v && look) v = cJSON_GetObjectItemCaseSensitive(look, k);
    if (!v && play) v = cJSON_GetObjectItemCaseSensitive(play, k);
    if (v) n += apply_one(prefs, k, v);
  }
  return n;
}

static int plugin_order(const cJSON *a, const cJSON *b) {
  double ao = js_numstr(a, "sort_order", js_numstr(a, "sortOrder", 1e9));
  double bo = js_numstr(b, "sort_order", js_numstr(b, "sortOrder", 1e9));
  return ao < bo ? -1 : ao > bo ? 1 : 0;
}

static const cJSON *plugin_list(const cJSON *plugins) {
  if (cJSON_IsArray(plugins)) return plugins;
  if (cJSON_IsObject(plugins)) {
    const cJSON *a = js_arr(plugins, "plugins");
    if (a) return a;
    a = js_arr(plugins, "addons");
    if (a) return a;
  }
  return NULL;
}

cJSON *mt_plugins_to_addons(const cJSON *plugins) {
  cJSON *out = cJSON_CreateArray();
  const cJSON *list = plugin_list(plugins);
  if (!list) return out;
  int n = cJSON_GetArraySize(list);
  const cJSON **ord = calloc((size_t)n, sizeof *ord);
  int m = 0; const cJSON *it;
  cJSON_ArrayForEach(it, list) if (cJSON_IsObject(it)) ord[m++] = it;
  for (int i = 1; i < m; i++) { const cJSON *k = ord[i]; int j = i; while (j > 0 && plugin_order(ord[j - 1], k) > 0) { ord[j] = ord[j - 1]; j--; } ord[j] = k; }
  for (int i = 0; i < m; i++) {
    const cJSON *src = ord[i];
    cJSON *ad = cJSON_CreateObject();
    const char *url = pick_str(src, "transportUrl", "transport_url", "url");
    if (!*url) url = js_str(src, "manifest_url", "");
    cJSON_AddStringToObject(ad, "transportUrl", url);
    cJSON_AddStringToObject(ad, "transportName", js_str(src, "transportName", ""));
    const cJSON *mf = js_obj(src, "manifest");
    if (mf) cJSON_AddItemToObject(ad, "manifest", cJSON_Duplicate(mf, 1));
    else {
      cJSON *stub = cJSON_CreateObject();
      const char *nm = pick_str(src, "name", "title", "id");
      cJSON_AddStringToObject(stub, "id", js_str(src, "id", nm));
      cJSON_AddStringToObject(stub, "name", nm[0] ? nm : url);
      cJSON_AddItemToObject(ad, "manifest", stub);
    }
    const cJSON *flags = js_obj(src, "flags");
    if (flags) cJSON_AddItemToObject(ad, "flags", cJSON_Duplicate(flags, 1));
    cJSON_AddItemToArray(out, ad);
  }
  free(ord);
  return out;
}

cJSON *mt_addons_to_plugins(const cJSON *addons) {
  cJSON *out = cJSON_CreateArray();
  if (!cJSON_IsArray(addons)) return out;
  const cJSON *ad; int i = 0;
  cJSON_ArrayForEach(ad, addons) {
    cJSON *p = cJSON_Duplicate(ad, 1);
    cJSON_DeleteItemFromObjectCaseSensitive(p, "sort_order");
    cJSON_AddNumberToObject(p, "sort_order", i++);
    cJSON_AddItemToArray(out, p);
  }
  return out;
}

int mt_plugins_locked(const MtProfile *profile) { return !profile || !profile->allow_plugin_edits; }

static double parse_iso(const char *s) {
  if (!s || !*s) return 0;
  struct tm tm; memset(&tm, 0, sizeof tm); int ms = 0;
  if (sscanf(s, "%d-%d-%dT%d:%d:%d.%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec, &ms) >= 6) {
    tm.tm_year -= 1900; tm.tm_mon -= 1; return (double)timegm(&tm) * 1000.0 + ms;
  }
  char *e; double d = strtod(s, &e); return e != s ? d : 0;
}

double mt_item_time(const cJSON *item) {
  if (!item) return 0;
  const cJSON *u = cJSON_GetObjectItemCaseSensitive(item, "updatedAt");
  if (!u) u = cJSON_GetObjectItemCaseSensitive(item, "updated_at");
  if (!u) u = cJSON_GetObjectItemCaseSensitive(item, "_mtime");
  if (cJSON_IsNumber(u)) return u->valuedouble;
  if (cJSON_IsString(u)) return parse_iso(u->valuestring);
  return 0;
}

static void stamp_item(cJSON *it) {
  if (!it) return;
  const char *u = js_str(it, "updatedAt", NULL);
  if (!u || !*u) {
    const char *m = js_str(it, "_mtime", NULL);
    if (m && *m) { cJSON_DeleteItemFromObjectCaseSensitive(it, "updatedAt"); cJSON_AddStringToObject(it, "updatedAt", m); }
  }
}

static void take_item(cJSON *lib, const char *id, const cJSON *src) {
  if (!id || !*id || !cJSON_IsObject(src)) return;
  cJSON *cur = cJSON_GetObjectItemCaseSensitive(lib, id);
  if (cur && mt_item_time(cur) > mt_item_time(src)) return;
  cJSON *copy = cJSON_Duplicate(src, 1);
  if (!js_str(copy, "_id", NULL)) cJSON_AddStringToObject(copy, "_id", id);
  stamp_item(copy);
  if (!js_str(copy, "_mtime", NULL) && js_str(copy, "updatedAt", NULL))
    cJSON_AddStringToObject(copy, "_mtime", js_str(copy, "updatedAt", ""));
  cJSON_DeleteItemFromObjectCaseSensitive(lib, id);
  cJSON_AddItemToObject(lib, id, copy);
}

static void ingest(cJSON *lib, const cJSON *src) {
  if (!src) return;
  if (cJSON_IsObject(src)) {
    const cJSON *inner = js_arr(src, "items");
    if (!inner) inner = js_arr(src, "history");
    if (inner) { ingest(lib, inner); return; }
    const cJSON *it;
    cJSON_ArrayForEach(it, src) {
      const char *id = it->string ? it->string : js_str(it, "_id", js_str(it, "id", NULL));
      take_item(lib, id, it);
    }
    return;
  }
  if (cJSON_IsArray(src)) {
    const cJSON *it;
    cJSON_ArrayForEach(it, src) {
      const char *id = js_str(it, "_id", js_str(it, "id", js_str(it, "item_id", NULL)));
      take_item(lib, id, it);
    }
  }
}

cJSON *mt_history_merge(const cJSON *local, const cJSON *incoming) {
  cJSON *lib = cJSON_CreateObject();
  ingest(lib, local);
  ingest(lib, incoming);
  return lib;
}

cJSON *mt_history_payload(const cJSON *lib) {
  cJSON *o = cJSON_CreateObject();
  cJSON *items = cJSON_CreateArray();
  if (cJSON_IsObject(lib)) {
    const cJSON *it;
    cJSON_ArrayForEach(it, lib) {
      cJSON *copy = cJSON_Duplicate(it, 1);
      if (it->string && !js_str(copy, "_id", NULL)) cJSON_AddStringToObject(copy, "_id", it->string);
      stamp_item(copy);
      if (!js_str(copy, "updatedAt", NULL)) cJSON_AddStringToObject(copy, "updatedAt", "1970-01-01T00:00:00.000Z");
      cJSON_AddItemToArray(items, copy);
    }
  }
  cJSON_AddItemToObject(o, "items", items);
  cJSON_AddItemToObject(o, "history", cJSON_Duplicate(items, 1));
  return o;
}
