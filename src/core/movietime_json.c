#include "core/movietime_json.h"
#include "core/json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <zlib.h>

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
    const cJSON *av = cJSON_GetObjectItemCaseSensitive(p, "avatar");
    if (av) {
      profile->avatar_present = 1;
      if (cJSON_IsObject(av)) {
        snprintf(profile->avatar_kind, sizeof profile->avatar_kind, "%s", pick_str(av, "kind", "type", ""));
        snprintf(profile->avatar_id, sizeof profile->avatar_id, "%s", pick_str(av, "id", "preset", ""));
      }
    }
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
  "subsBold", "subsBright", "subsPosPct", "subsPosition", "subsAssStyle",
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
  mt_subs_appearance_write(o, prefs);
  return o;
}

static int apply_one(cJSON *prefs, const char *local, const cJSON *v);

static const int SUB_SIZE_PCT[] = { 72, 80, 100, 120, 140, 160, 180, 200, 225, 250, 300 };

static int hex_nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

/* Accept #RGB, #RRGGBB or #RRGGBBAA. rgb gets 6 hex digits; alpha is 0..255. */
static int parse_color(const char *in, char *rgb, int *alpha) {
  if (!in || !*in) return 0;
  const char *p = in[0] == '#' ? in + 1 : in;
  int n = (int)strlen(p);
  int v[8];
  if (n != 3 && n != 6 && n != 8) return 0;
  for (int i = 0; i < n; i++) { v[i] = hex_nibble(p[i]); if (v[i] < 0) return 0; }
  if (n == 3) snprintf(rgb, 8, "%c%c%c%c%c%c", "0123456789abcdef"[v[0]], "0123456789abcdef"[v[0]], "0123456789abcdef"[v[1]], "0123456789abcdef"[v[1]], "0123456789abcdef"[v[2]], "0123456789abcdef"[v[2]]);
  else snprintf(rgb, 8, "%c%c%c%c%c%c", "0123456789abcdef"[v[0]], "0123456789abcdef"[v[1]], "0123456789abcdef"[v[2]], "0123456789abcdef"[v[3]], "0123456789abcdef"[v[4]], "0123456789abcdef"[v[5]]);
  if (alpha) *alpha = n == 8 ? (v[6] << 4) | v[7] : 255;
  return 1;
}

static void rgba_text(const char *rgb6, int alpha, char *out, size_t cap) {
  snprintf(out, cap, "#%s%02X", rgb6, alpha < 0 ? 0 : alpha > 255 ? 255 : alpha);
  for (char *p = out + 1; *p; p++) *p = (char)toupper((unsigned char)*p);
}

static int size_index_of(const cJSON *prefs) {
  int i = atoi(js_str(prefs, "subtitleSize", "2"));
  return i < 0 || i >= (int)(sizeof SUB_SIZE_PCT / sizeof SUB_SIZE_PCT[0]) ? 2 : i;
}

static int size_index_from_value(double v) {
  if (v >= 0 && v <= 10 && v == (int)v) return (int)v;
  int best = 2, bestd = 100000;
  for (int i = 0; i < (int)(sizeof SUB_SIZE_PCT / sizeof SUB_SIZE_PCT[0]); i++) {
    int d = (int)(v - SUB_SIZE_PCT[i]); if (d < 0) d = -d;
    if (d < bestd) { bestd = d; best = i; }
  }
  return best;
}

static double bg_alpha_of(const char *style) {
  if (!style) return 0;
  if (!strcmp(style, "1") || !strcasecmp(style, "solid") || !strcasecmp(style, "box") || !strcasecmp(style, "window")) return 1;
  if (!strcmp(style, ".6") || !strcasecmp(style, "semi-transparent") || !strcasecmp(style, "transparent")) return 0.6;
  double a = atof(style);
  if (a > 1 && a <= 100) a /= 100.0;
  if (a < 0) a = 0;
  if (a > 1) a = 1;
  return a;
}

static const char *bg_style_name(int opacity) {
  if (opacity <= 0) return "none";
  if (opacity >= 96) return "solid";
  return "semi-transparent";
}

static const char *bg_style_local(int opacity) {
  if (opacity <= 0) return "0";
  if (opacity >= 96) return "1";
  return ".6";
}

static const cJSON *setting_field(const cJSON *settings, const char *key) {
  const cJSON *v = settings ? cJSON_GetObjectItemCaseSensitive(settings, key) : NULL;
  if (v) return v;
  const cJSON *extra = settings ? js_obj(settings, "extra_settings") : NULL;
  if (!extra && settings) extra = js_obj(settings, "extraSettings");
  if (extra) { v = cJSON_GetObjectItemCaseSensitive(extra, key); if (v) return v; }
  const cJSON *look = settings ? js_obj(settings, "subtitle_appearance") : NULL;
  if (look) { v = cJSON_GetObjectItemCaseSensitive(look, key); if (v) return v; }
  return NULL;
}

static double setting_num(const cJSON *v, double def) {
  if (cJSON_IsNumber(v)) return v->valuedouble;
  if (cJSON_IsString(v) && v->valuestring && *v->valuestring) return atof(v->valuestring);
  return def;
}

void mt_subs_appearance_write(cJSON *settings, const cJSON *prefs) {
  if (!settings) return;
  int size = SUB_SIZE_PCT[size_index_of(prefs)];
  int offset = atoi(js_str(prefs, "subsPosPct", "8"));
  if (offset < 2 || offset > 30) offset = 8;
  char textRgb[8] = "ffffff", outRgb[8] = "000000", text[12], outline[12], bg[12];
  int alpha = 255;
  parse_color(js_str(prefs, "subsColor", "#ffffff"), textRgb, &alpha);
  parse_color(js_str(prefs, "subsOutlineColor", "#000000"), outRgb, &alpha);
  rgba_text(textRgb, 255, text, sizeof text);
  rgba_text(outRgb, 255, outline, sizeof outline);
  int bold = !strcmp(js_str(prefs, "subsBold", "false"), "true");
  double ba = bg_alpha_of(js_str(prefs, "subsBgStyle", "0"));
  int opacity = (int)(ba * 100.0 + 0.5);
  if (opacity < 0) opacity = 0;
  if (opacity > 100) opacity = 100;
  int bgAlpha = (int)(ba * 255.0 + 0.5);
  rgba_text("000000", bgAlpha, bg, sizeof bg);
  const char *style = bg_style_name(opacity);
  cJSON_DeleteItemFromObjectCaseSensitive(settings, "subtitles_size");
  cJSON_AddNumberToObject(settings, "subtitles_size", size);
  cJSON_DeleteItemFromObjectCaseSensitive(settings, "subtitles_offset");
  cJSON_AddNumberToObject(settings, "subtitles_offset", offset);
  cJSON_DeleteItemFromObjectCaseSensitive(settings, "subtitles_text_color");
  cJSON_AddStringToObject(settings, "subtitles_text_color", text);
  cJSON_DeleteItemFromObjectCaseSensitive(settings, "subtitles_bold");
  cJSON_AddBoolToObject(settings, "subtitles_bold", bold);
  cJSON_DeleteItemFromObjectCaseSensitive(settings, "subtitles_outline_color");
  cJSON_AddStringToObject(settings, "subtitles_outline_color", outline);
  cJSON_DeleteItemFromObjectCaseSensitive(settings, "subtitles_background_enabled");
  cJSON_AddBoolToObject(settings, "subtitles_background_enabled", opacity > 0);
  cJSON_DeleteItemFromObjectCaseSensitive(settings, "subtitles_background_style");
  cJSON_AddStringToObject(settings, "subtitles_background_style", style);
  cJSON_DeleteItemFromObjectCaseSensitive(settings, "subtitles_background_color");
  cJSON_AddStringToObject(settings, "subtitles_background_color", bg);
  cJSON_DeleteItemFromObjectCaseSensitive(settings, "subtitles_background_opacity");
  cJSON_AddNumberToObject(settings, "subtitles_background_opacity", opacity);
  cJSON *look = cJSON_GetObjectItemCaseSensitive(settings, "subtitle_appearance");
  if (!cJSON_IsObject(look)) {
    look = cJSON_CreateObject();
    cJSON_AddItemToObject(settings, "subtitle_appearance", look);
  }
  const char *keys[] = {
    "subtitles_size", "subtitles_offset", "subtitles_text_color", "subtitles_bold", "subtitles_outline_color",
    "subtitles_background_enabled", "subtitles_background_style", "subtitles_background_color", "subtitles_background_opacity", NULL
  };
  for (int i = 0; keys[i]; i++) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(settings, keys[i]);
    if (!v) continue;
    cJSON_DeleteItemFromObjectCaseSensitive(look, keys[i]);
    cJSON_AddItemToObject(look, keys[i], cJSON_Duplicate(v, 1));
  }
  cJSON *extra = cJSON_GetObjectItemCaseSensitive(settings, "extra_settings");
  if (!cJSON_IsObject(extra)) {
    extra = cJSON_CreateObject();
    cJSON_AddItemToObject(settings, "extra_settings", extra);
  }
  for (int i = 0; keys[i]; i++) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(settings, keys[i]);
    if (!v) continue;
    cJSON_DeleteItemFromObjectCaseSensitive(extra, keys[i]);
    cJSON_AddItemToObject(extra, keys[i], cJSON_Duplicate(v, 1));
  }
}

static int apply_subs_appearance(cJSON *prefs, const cJSON *settings) {
  int n = 0;
  const cJSON *size = setting_field(settings, "subtitles_size");
  if (!size) size = setting_field(settings, "subtitlesSize");
  if (size) {
    char idx[8]; snprintf(idx, sizeof idx, "%d", size_index_from_value(setting_num(size, 100)));
    cJSON *s = cJSON_CreateString(idx); n += apply_one(prefs, "subtitleSize", s); cJSON_Delete(s);
  }
  const cJSON *off = setting_field(settings, "subtitles_offset");
  if (!off) off = setting_field(settings, "subtitlesOffset");
  if (off) {
    int v = (int)(setting_num(off, 8) + (setting_num(off, 8) >= 0 ? 0.5 : -0.5));
    char b[12]; snprintf(b, sizeof b, "%d", v);
    cJSON *s = cJSON_CreateString(b); n += apply_one(prefs, "subsPosPct", s); cJSON_Delete(s);
  }
  const cJSON *tc = setting_field(settings, "subtitles_text_color");
  if (!tc) tc = setting_field(settings, "subtitlesTextColor");
  if (cJSON_IsString(tc) && tc->valuestring) {
    char rgb[8], local[10];
    if (parse_color(tc->valuestring, rgb, NULL)) { snprintf(local, sizeof local, "#%s", rgb); cJSON *s = cJSON_CreateString(local); n += apply_one(prefs, "subsColor", s); cJSON_Delete(s); }
  }
  const cJSON *oc = setting_field(settings, "subtitles_outline_color");
  if (!oc) oc = setting_field(settings, "subtitlesOutlineColor");
  if (cJSON_IsString(oc) && oc->valuestring) {
    char rgb[8], local[10];
    if (parse_color(oc->valuestring, rgb, NULL)) { snprintf(local, sizeof local, "#%s", rgb); cJSON *s = cJSON_CreateString(local); n += apply_one(prefs, "subsOutlineColor", s); cJSON_Delete(s); }
  }
  const cJSON *bold = setting_field(settings, "subtitles_bold");
  if (!bold) bold = setting_field(settings, "subtitlesBold");
  if (bold) { cJSON *b = cJSON_CreateBool(truthy(bold, 0)); n += apply_one(prefs, "subsBold", b); cJSON_Delete(b); }
  const cJSON *en = setting_field(settings, "subtitles_background_enabled");
  const cJSON *st = setting_field(settings, "subtitles_background_style");
  const cJSON *op = setting_field(settings, "subtitles_background_opacity");
  const cJSON *bc = setting_field(settings, "subtitles_background_color");
  if (en || st || op || bc) {
    int opacity = -1;
    if (op) opacity = (int)(setting_num(op, 0) + 0.5);
    else if (cJSON_IsString(bc) && bc->valuestring) { char rgb[8]; int alpha = 255; if (parse_color(bc->valuestring, rgb, &alpha)) opacity = (alpha * 100 + 127) / 255; }
    else if (cJSON_IsString(st) && st->valuestring) opacity = (int)(bg_alpha_of(st->valuestring) * 100.0 + 0.5);
    else if (en) opacity = truthy(en, 0) ? 60 : 0;
    if (en && !truthy(en, 0)) opacity = 0;
    if (cJSON_IsString(st) && st->valuestring && (!strcasecmp(st->valuestring, "none") || !strcmp(st->valuestring, "0"))) opacity = 0;
    if (opacity < 0) opacity = 0;
    if (opacity > 100) opacity = 100;
    cJSON *s = cJSON_CreateString(bg_style_local(opacity));
    n += apply_one(prefs, "subsBgStyle", s);
    cJSON_Delete(s);
  }
  return n;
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
    if (!v) {
      const cJSON *extra = js_obj(settings, "extra_settings");
      if (!extra) extra = js_obj(settings, "extraSettings");
      if (extra) v = cJSON_GetObjectItemCaseSensitive(extra, k);
    }
    if (v) n += apply_one(prefs, k, v);
  }
  n += apply_subs_appearance(prefs, settings);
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

static char devPlat[24], devName[80], devVer[32];

void mt_history_device(const char *platform, const char *name, const char *app_version) {
  snprintf(devPlat, sizeof devPlat, "%s", platform ? platform : "");
  snprintf(devName, sizeof devName, "%s", name ? name : "");
  snprintf(devVer, sizeof devVer, "%s", app_version ? app_version : "");
}

static int host_char(unsigned char c) {
  return isalnum(c) || c == '.' || c == '-' || c == ':';
}

void mt_source_host(const char *url, char *out, size_t cap) {
  if (out && cap) out[0] = 0;
  if (!out || cap < 2 || !url || !*url) return;
  const char *p = url;
  while (*p == ' ' || *p == '\t') p++;
  const char *scheme = strstr(p, "://");
  if (scheme) {
    if (strncasecmp(p, "https://", 8) && strncasecmp(p, "http://", 7)) return;
    p = scheme + 3;
  } else if (!strchr(p, '.') && p[0] != '[') return;
  const char *cut = p;
  while (*cut && *cut != '/' && *cut != '?' && *cut != '#') cut++;
  const char *at = NULL;
  for (const char *q = p; q < cut; q++) if (*q == '@') at = q;
  if (at) p = at + 1;
  if (p >= cut) return;
  char host[128];
  size_t n = 0;
  if (*p == '[') {
    p++;
    while (p < cut && *p != ']' && n + 1 < sizeof host) host[n++] = (char)tolower((unsigned char)*p++);
  } else {
    while (p < cut && *p != ':' && n + 1 < sizeof host) {
      unsigned char c = (unsigned char)*p++;
      if (!host_char(c) || c == ':') { host[0] = 0; return; }
      host[n++] = (char)tolower(c);
    }
  }
  host[n] = 0;
  if (!host[0] || strchr(host, ' ') || strstr(host, "token") || strstr(host, "apikey")) return;
  snprintf(out, cap, "%s", host);
}

static int has_ci(const char *hay, const char *needle) {
  size_t n = strlen(needle);
  if (!n) return 0;
  for (const char *p = hay; *p; p++) {
    size_t i = 0;
    while (i < n && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) i++;
    if (i == n) return 1;
  }
  return 0;
}

void mt_source_quality(const char *text, char *out, size_t cap) {
  if (out && cap) out[0] = 0;
  if (!out || cap < 2 || !text || !*text) return;
  const char *res = NULL;
  if (has_ci(text, "2160p")) res = "2160p";
  else if (has_ci(text, "4k") || has_ci(text, "uhd")) res = "4K";
  else if (has_ci(text, "1440p")) res = "1440p";
  else if (has_ci(text, "1080p")) res = "1080p";
  else if (has_ci(text, "720p")) res = "720p";
  else if (has_ci(text, "480p") || has_ci(text, "576p")) res = "SD";
  int remux = has_ci(text, "remux");
  int hdr = has_ci(text, "hdr") || has_ci(text, "dolby vision") || has_ci(text, "dovi");
  if (res && remux && hdr) snprintf(out, cap, "%s Remux HDR", res);
  else if (res && remux) snprintf(out, cap, "%s Remux", res);
  else if (res && hdr) snprintf(out, cap, "%s HDR", res);
  else if (res) snprintf(out, cap, "%s", res);
  else if (remux) snprintf(out, cap, "Remux");
  else if (hdr) snprintf(out, cap, "HDR");
}

void mt_clean_label(const char *in, char *out, size_t cap) {
  if (out && cap) out[0] = 0;
  if (!out || cap < 2 || !in) return;
  size_t n = 0;
  int space = 1;
  for (const unsigned char *p = (const unsigned char *)in; *p && n + 1 < cap; ) {
    if (*p == 'h' || *p == 'H') {
      if (!strncasecmp((const char *)p, "https://", 8) || !strncasecmp((const char *)p, "http://", 7)) {
        while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') p++;
        continue;
      }
    }
    if (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
      if (!space && n + 1 < cap) out[n++] = ' ';
      space = 1; p++; continue;
    }
    out[n++] = (char)*p++;
    space = 0;
  }
  while (n && out[n - 1] == ' ') n--;
  out[n] = 0;
}

void mt_public_url(const char *in, char *out, size_t cap) {
  if (out && cap) out[0] = 0;
  if (!out || cap < 2 || !in || !*in) return;
  const char *scheme = strstr(in, "://");
  if (!scheme) { snprintf(out, cap, "%s", in); return; }
  const char *host = scheme + 3;
  const char *at = strchr(host, '@');
  const char *slash = strchr(host, '/');
  const char *q = strchr(host, '?');
  const char *hash = strchr(host, '#');
  const char *end = in + strlen(in);
  if (q && q < end) end = q;
  if (hash && hash < end) end = hash;
  size_t prefix = (size_t)(host - in);
  if (at && (!slash || at < slash) && at < end) {
    size_t keep = prefix;
    if (keep + 1 >= cap) return;
    memcpy(out, in, keep);
    size_t rest = (size_t)(end - (at + 1));
    if (keep + rest >= cap) rest = cap - keep - 1;
    memcpy(out + keep, at + 1, rest);
    out[keep + rest] = 0;
    return;
  }
  size_t n = (size_t)(end - in);
  if (n >= cap) n = cap - 1;
  memcpy(out, in, n);
  out[n] = 0;
}

static const cJSON *tel_of(const cJSON *it) {
  const cJSON *mt = js_obj(it, "mt");
  return mt ? mt : it;
}

static const char *tel_str(const cJSON *it, const char *snake, const char *camel) {
  const cJSON *tel = tel_of(it);
  const char *s = js_str(tel, snake, NULL);
  if (s && *s) return s;
  if (tel != it) {
    s = js_str(it, snake, NULL);
    if (s && *s) return s;
  }
  if (camel) {
    s = js_str(it, camel, NULL);
    if (s && *s) return s;
  }
  return "";
}

static void put_text(cJSON *o, const char *key, const char *val) {
  cJSON_DeleteItemFromObjectCaseSensitive(o, key);
  if (val && *val) cJSON_AddStringToObject(o, key, val);
  else cJSON_AddNullToObject(o, key);
}

static void put_num_or_null(cJSON *o, const char *key, const cJSON *src, const char *field, int have_fallback, double fallback) {
  cJSON_DeleteItemFromObjectCaseSensitive(o, key);
  const cJSON *v = src ? cJSON_GetObjectItemCaseSensitive(src, field) : NULL;
  if (cJSON_IsNumber(v)) cJSON_AddNumberToObject(o, key, v->valuedouble);
  else if (have_fallback) cJSON_AddNumberToObject(o, key, fallback);
  else cJSON_AddNullToObject(o, key);
}

static int b64_decode(const char *s, unsigned char *out, int cap) {
  static const char *A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  unsigned val = 0; int bits = -8, o = 0;
  for (; s && *s && *s != '='; s++) {
    const char *p = strchr(A, *s); if (!p) continue;
    val = ((val << 6) | (unsigned)(p - A)) & 0xffffffu; bits += 6;
    if (bits >= 0) { if (o < cap) out[o++] = (unsigned char)((val >> bits) & 255); bits -= 8; }
  }
  return o;
}

/* A series mark lives in state.watched (anchor:length:base64 zlib bitfield), not in timesWatched. */
static int series_bits_watched(const cJSON *state) {
  const char *str = state ? js_str(state, "watched", "") : "";
  if (!str || !*str) return 0;
  const char *b64 = strrchr(str, ':');
  if (!b64 || !b64[1]) return 0;
  unsigned char comp[4096], bytes[4096];
  int cn = b64_decode(b64 + 1, comp, (int)sizeof comp);
  if (cn <= 0) return 0;
  uLongf bn = sizeof bytes;
  if (uncompress(bytes, &bn, comp, (uLong)cn) != Z_OK) return 0;
  for (uLongf i = 0; i < bn; i++) if (bytes[i]) return 1;
  const cJSON *we = js_arr(state, "watchedEpisodes");
  return we && cJSON_GetArraySize(we) > 0;
}

static int item_marked_watched(const cJSON *it) {
  const cJSON *s = js_obj(it, "state");
  if (s) {
    if (js_num(s, "timesWatched", 0) > 0 || js_num(s, "flaggedWatched", 0) > 0) return 1;
    if (series_bits_watched(s)) return 1;
    const cJSON *we = js_arr(s, "watchedEpisodes");
    if (we && cJSON_GetArraySize(we) > 0) return 1;
    /* Local library state wins over a watched flag left on the item by an earlier sync. */
    if (cJSON_GetObjectItemCaseSensitive(s, "timesWatched") || cJSON_GetObjectItemCaseSensitive(s, "watched")) return 0;
  }
  const cJSON *tw = cJSON_GetObjectItemCaseSensitive(it, "times_watched");
  if (!tw) tw = cJSON_GetObjectItemCaseSensitive(it, "timesWatched");
  if (cJSON_IsNumber(tw) && tw->valuedouble > 0) return 1;
  if (js_num(it, "flagged_watched", js_num(it, "flaggedWatched", 0)) > 0) return 1;
  const cJSON *flag = cJSON_GetObjectItemCaseSensitive(it, "watched");
  if (cJSON_IsBool(flag) && cJSON_IsTrue(flag)) return 1;
  if (cJSON_IsString(flag) && flag->valuestring && (!strcasecmp(flag->valuestring, "true") || !strcmp(flag->valuestring, "1") || !strcasecmp(flag->valuestring, "watched"))) return 1;
  const char *status = js_str(it, "watch_status", js_str(it, "watchStatus", ""));
  if (!strcasecmp(status, "completed")) return 1;
  if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(it, "completed"))) return 1;
  return 0;
}

static int item_completed(const cJSON *it, double offset, double duration) {
  if (item_marked_watched(it)) return 1;
  if (duration > 0 && offset / duration >= 0.9) return 1;
  return 0;
}

static const char *item_watch_status(const cJSON *it, double offset, double duration) {
  if (item_completed(it, offset, duration)) return "completed";
  if (offset > 0) return "in_progress";
  return "not_started";
}

static int item_times_watched(const cJSON *it, int completed) {
  const cJSON *s = js_obj(it, "state");
  int tw = s ? (int)js_num(s, "timesWatched", 0) : 0;
  if (tw <= 0) tw = (int)js_num(it, "times_watched", js_num(it, "timesWatched", 0));
  if (completed && tw < 1) tw = 1;
  if (tw < 0) tw = 0;
  return tw;
}

static void enrich_item(cJSON *copy, const char *id) {
  if (!copy) return;
  const cJSON *state = js_obj(copy, "state");
  const cJSON *tel = js_obj(copy, "mt");
  const char *item_id = js_str(copy, "_id", NULL);
  if (!item_id || !*item_id) item_id = js_str(copy, "item_id", id ? id : "");
  put_text(copy, "item_id", item_id);
  put_text(copy, "item_type", js_str(copy, "type", js_str(copy, "item_type", "")));
  if (!js_str(copy, "name", NULL)) put_text(copy, "name", js_str(copy, "name", ""));
  double offset = state ? js_num(state, "timeOffset", js_num(copy, "time_offset", 0)) : js_num(copy, "time_offset", 0);
  double duration = state ? js_num(state, "duration", js_num(copy, "duration", 0)) : js_num(copy, "duration", 0);
  cJSON_DeleteItemFromObjectCaseSensitive(copy, "time_offset");
  cJSON_AddNumberToObject(copy, "time_offset", offset);
  cJSON_DeleteItemFromObjectCaseSensitive(copy, "duration");
  cJSON_AddNumberToObject(copy, "duration", duration);
  int completed = item_completed(copy, offset, duration);
  const char *status = item_watch_status(copy, offset, duration);
  int times = item_times_watched(copy, completed);
  cJSON_DeleteItemFromObjectCaseSensitive(copy, "watched");
  cJSON_AddBoolToObject(copy, "watched", completed);
  cJSON_DeleteItemFromObjectCaseSensitive(copy, "watch_status");
  cJSON_AddStringToObject(copy, "watch_status", status);
  cJSON_DeleteItemFromObjectCaseSensitive(copy, "completed");
  cJSON_AddBoolToObject(copy, "completed", completed);
  cJSON_DeleteItemFromObjectCaseSensitive(copy, "times_watched");
  cJSON_AddNumberToObject(copy, "times_watched", times);
  { double watchedMs = js_num(copy, "time_watched_delta_ms", 0);
    cJSON_DeleteItemFromObjectCaseSensitive(copy, "time_watched_delta_ms");
    cJSON_AddNumberToObject(copy, "time_watched_delta_ms", watchedMs > 0 ? watchedMs : 0); }
  int removed = js_bool(copy, "removed", 0);
  cJSON_DeleteItemFromObjectCaseSensitive(copy, "in_library");
  cJSON_AddBoolToObject(copy, "in_library", !removed);
  const char *updated = js_str(copy, "updatedAt", js_str(copy, "updated_at", js_str(copy, "_mtime", "")));
  put_text(copy, "updated_at", updated);
  char poster[512];
  mt_public_url(js_str(copy, "poster", ""), poster, sizeof poster);
  put_text(copy, "poster", poster);
  if (poster[0]) {
    cJSON_DeleteItemFromObjectCaseSensitive(copy, "poster");
    cJSON_AddStringToObject(copy, "poster", poster);
  }
  const char *vid = tel_str(copy, "video_id", NULL);
  if (!*vid && state) vid = js_str(state, "video_id", "");
  put_text(copy, "video_id", vid);
  put_text(copy, "subtitle_lang", tel_str(copy, "subtitle_lang", NULL));
  put_text(copy, "subtitle_label", tel_str(copy, "subtitle_label", NULL));
  put_text(copy, "subtitle_source", tel_str(copy, "subtitle_source", NULL));
  put_num_or_null(copy, "subtitle_delay", tel ? tel : copy, "subtitle_delay", 0, 0);
  const char *mode = tel_str(copy, "subtitle_sync_mode", NULL);
  if (strcmp(mode, "Ref sub") && strcmp(mode, "Audio") && strcmp(mode, "Manual")) mode = "";
  put_text(copy, "subtitle_sync_mode", mode);
  put_text(copy, "audio_lang", tel_str(copy, "audio_lang", NULL));
  put_text(copy, "audio_track", tel_str(copy, "audio_track", NULL));
  char label[240];
  mt_clean_label(tel_str(copy, "source_name", NULL), label, sizeof label);
  put_text(copy, "source_name", label);
  put_text(copy, "source_addon", tel_str(copy, "source_addon", NULL));
  char quality[48];
  const char *q = tel_str(copy, "source_quality", NULL);
  if (*q) snprintf(quality, sizeof quality, "%s", q);
  else mt_source_quality(label, quality, sizeof quality);
  put_text(copy, "source_quality", quality);
  char host[128];
  mt_source_host(tel_str(copy, "source_host", NULL), host, sizeof host);
  if (!host[0]) mt_source_host(tel_str(copy, "source_url", NULL), host, sizeof host);
  put_text(copy, "source_host", host);
  const char *plat = tel_str(copy, "device_platform", NULL);
  put_text(copy, "device_platform", *plat ? plat : devPlat);
  const char *dev = tel_str(copy, "device_name", NULL);
  put_text(copy, "device_name", *dev ? dev : devName);
  const char *ver = tel_str(copy, "app_version", NULL);
  put_text(copy, "app_version", *ver ? ver : devVer);
  /* The nested copy stays for the next local save, with the host already reduced. */
  if (tel) {
    cJSON *mt = cJSON_GetObjectItemCaseSensitive(copy, "mt");
    if (mt) {
      cJSON_DeleteItemFromObjectCaseSensitive(mt, "source_host");
      if (host[0]) cJSON_AddStringToObject(mt, "source_host", host);
      else cJSON_AddNullToObject(mt, "source_host");
      cJSON_DeleteItemFromObjectCaseSensitive(mt, "source_url");
      cJSON_DeleteItemFromObjectCaseSensitive(mt, "url");
    }
  }
  cJSON_DeleteItemFromObjectCaseSensitive(copy, "source_url");
  cJSON_DeleteItemFromObjectCaseSensitive(copy, "url");
}

static void hydrate_item(cJSON *it, const char *id) {
  if (!it) return;
  if (!js_str(it, "_id", NULL)) cJSON_AddStringToObject(it, "_id", id && *id ? id : js_str(it, "item_id", ""));
  if (!js_str(it, "type", NULL) && js_str(it, "item_type", NULL))
    cJSON_AddStringToObject(it, "type", js_str(it, "item_type", ""));
  if (!js_str(it, "updatedAt", NULL) && js_str(it, "updated_at", NULL))
    cJSON_AddStringToObject(it, "updatedAt", js_str(it, "updated_at", ""));
  if (!js_obj(it, "state") && (cJSON_GetObjectItemCaseSensitive(it, "time_offset") || cJSON_GetObjectItemCaseSensitive(it, "video_id"))) {
    cJSON *s = cJSON_CreateObject();
    cJSON_AddNumberToObject(s, "timeOffset", js_num(it, "time_offset", 0));
    cJSON_AddNumberToObject(s, "duration", js_num(it, "duration", 0));
    cJSON_AddStringToObject(s, "video_id", js_str(it, "video_id", ""));
    int times = (int)js_num(it, "times_watched", js_num(it, "timesWatched", 0));
    int done = times > 0 || js_bool(it, "watched", 0) || js_bool(it, "completed", 0) || !strcasecmp(js_str(it, "watch_status", ""), "completed");
    if (done && times < 1) times = 1;
    cJSON_AddNumberToObject(s, "timesWatched", times);
    cJSON_AddItemToObject(it, "state", s);
  }
  if (!js_obj(it, "mt")) {
    static const char *keys[] = {
      "video_id", "subtitle_lang", "subtitle_label", "subtitle_source", "subtitle_sync_mode",
      "audio_lang", "audio_track", "source_name", "source_addon", "source_quality", "source_host",
      "device_platform", "device_name", "app_version", NULL
    };
    int any = cJSON_GetObjectItemCaseSensitive(it, "subtitle_delay") != NULL;
    for (int i = 0; keys[i] && !any; i++) if (js_str(it, keys[i], NULL)) any = 1;
    if (any) {
      cJSON *mt = cJSON_CreateObject();
      for (int i = 0; keys[i]; i++) {
        const char *v = js_str(it, keys[i], NULL);
        if (v) cJSON_AddStringToObject(mt, keys[i], v);
      }
      const cJSON *delay = cJSON_GetObjectItemCaseSensitive(it, "subtitle_delay");
      if (cJSON_IsNumber(delay)) cJSON_AddNumberToObject(mt, "subtitle_delay", delay->valuedouble);
      char host[128];
      mt_source_host(js_str(mt, "source_host", ""), host, sizeof host);
      cJSON_DeleteItemFromObjectCaseSensitive(mt, "source_host");
      if (host[0]) cJSON_AddStringToObject(mt, "source_host", host);
      cJSON_AddItemToObject(it, "mt", mt);
    }
  }
}

static void take_item(cJSON *lib, const char *id, const cJSON *src) {
  if (!id || !*id || !cJSON_IsObject(src)) return;
  cJSON *cur = cJSON_GetObjectItemCaseSensitive(lib, id);
  if (cur && mt_item_time(cur) > mt_item_time(src)) return;
  cJSON *copy = cJSON_Duplicate(src, 1);
  if (!js_str(copy, "_id", NULL)) cJSON_AddStringToObject(copy, "_id", id);
  hydrate_item(copy, id);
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
      enrich_item(copy, it->string);
      cJSON_AddItemToArray(items, copy);
    }
  }
  cJSON_AddItemToObject(o, "items", items);
  cJSON_AddItemToObject(o, "history", cJSON_Duplicate(items, 1));
  return o;
}

const char *mt_submiss_reason(int total, int failed) {
  if (failed && total <= 0) return "addon_error_or_timeout";
  if (total <= 0) return "no_subtitles_returned";
  return "only_non_preferred_languages";
}

static void add_str_array(cJSON *o, const char *key, const char *const *vals, int n) {
  cJSON *a = cJSON_CreateArray();
  for (int i = 0; i < n; i++) if (vals && vals[i] && vals[i][0]) cJSON_AddItemToArray(a, cJSON_CreateString(vals[i]));
  cJSON_AddItemToObject(o, key, a);
}

cJSON *mt_submiss_payload(const char *item_id, const char *video_id, const char *item_type, const char *title,
                          const char *const *preferred, int npreferred,
                          const char *const *available, int navailable,
                          int total, const char *const *addons, int naddons,
                          const char *source_addon, const char *source_name,
                          const char *reason, const char *action,
                          const char *device_platform, const char *device_name, const char *app_version,
                          int season, int episode) {
  cJSON *o = cJSON_CreateObject();
  char name[256], addon[96];
  mt_clean_label(source_name, name, sizeof name);
  if (strstr(name, "://") || strstr(name, "token=") || strstr(name, "apikey=")) name[0] = 0;
  mt_clean_label(source_addon, addon, sizeof addon);
  cJSON_AddStringToObject(o, "item_id", item_id ? item_id : "");
  cJSON_AddStringToObject(o, "video_id", video_id ? video_id : "");
  cJSON_AddStringToObject(o, "item_type", item_type ? item_type : "");
  cJSON_AddStringToObject(o, "title", title ? title : "");
  add_str_array(o, "preferred_languages", preferred, npreferred);
  add_str_array(o, "available_languages", available, navailable);
  add_str_array(o, "found_languages", available, navailable);
  if (season > 0) cJSON_AddNumberToObject(o, "season", season); else cJSON_AddNullToObject(o, "season");
  if (episode > 0) cJSON_AddNumberToObject(o, "episode", episode); else cJSON_AddNullToObject(o, "episode");
  cJSON_AddNumberToObject(o, "total_subtitles_returned", total < 0 ? 0 : total);
  add_str_array(o, "subtitle_addons_queried", addons, naddons);
  cJSON_AddStringToObject(o, "source_addon", addon);
  cJSON_AddStringToObject(o, "source_name", name);
  cJSON_AddStringToObject(o, "reason", reason ? reason : "");
  cJSON_AddStringToObject(o, "action", action ? action : "");
  cJSON_AddStringToObject(o, "device_platform", device_platform ? device_platform : "");
  cJSON_AddStringToObject(o, "device_name", device_name ? device_name : "");
  cJSON_AddStringToObject(o, "app_version", app_version ? app_version : "");
  return o;
}

#define WATCH_N 32
static struct { char id[128]; double ms, flight; } watchAcc[WATCH_N];
static int watchN;
static int watch_slot(const char *id, int create) {
  if (!id || !*id) return -1;
  for (int i = 0; i < watchN; i++) if (!strcmp(watchAcc[i].id, id)) return i;
  if (!create || watchN >= WATCH_N) return -1;
  snprintf(watchAcc[watchN].id, sizeof watchAcc[watchN].id, "%s", id);
  watchAcc[watchN].ms = watchAcc[watchN].flight = 0;
  return watchN++;
}
void mt_watch_add(const char *id, double ms) {
  if (!(ms > 0) || ms > 2000) return; /* a stalled frame is not watch time */
  int i = watch_slot(id, 1);
  if (i >= 0) watchAcc[i].ms += ms;
}
double mt_watch_delta(const char *id) {
  int i = watch_slot(id, 0);
  return i >= 0 ? watchAcc[i].ms : 0;
}
void mt_watch_stamp(cJSON *payload) {
  if (!payload) return;
  const char *keys[] = { "items", "history" };
  for (int k = 0; k < 2; k++) {
    cJSON *arr = cJSON_GetObjectItemCaseSensitive(payload, keys[k]);
    if (!cJSON_IsArray(arr)) continue;
    cJSON *it;
    cJSON_ArrayForEach(it, arr) {
      const char *id = js_str(it, "item_id", js_str(it, "_id", ""));
      double ms = mt_watch_delta(id);
      cJSON_DeleteItemFromObjectCaseSensitive(it, "time_watched_delta_ms");
      cJSON_AddNumberToObject(it, "time_watched_delta_ms", ms > 0 ? ms : 0);
    }
  }
}
void mt_watch_take(void) {
  for (int i = 0; i < watchN; i++) { watchAcc[i].flight = watchAcc[i].ms; watchAcc[i].ms = 0; }
}
void mt_watch_commit(void) {
  for (int i = 0; i < watchN; i++) watchAcc[i].flight = 0;
}
void mt_watch_rollback(void) {
  for (int i = 0; i < watchN; i++) { watchAcc[i].ms += watchAcc[i].flight; watchAcc[i].flight = 0; }
}

static int has_fold(const char *hay, const char *needle) {
  if (!hay || !needle || !*needle) return 0;
  size_t n = strlen(needle);
  for (const char *p = hay; *p; p++) {
    size_t i = 0;
    while (i < n && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) i++;
    if (i == n) return 1;
  }
  return 0;
}
int mt_foryou_title(const char *title) {
  if (!title || !*title) return 0;
  return has_fold(title, "for you") || has_fold(title, "pentru dvs") || has_fold(title, "recommended for you");
}
const cJSON *mt_cinema_metas(const cJSON *body) {
  const cJSON *metas = js_arr(body, "metas");
  return metas;
}

/* Stremio Origin profile faces (src/ui/face.c): drawn live, no picture files. */
static const char *const AVATAR_PRESETS[] = {
  "cat", "dog", "bear", "bunny", "fox", "panda", "frog", "owl",
  "penguin", "mouse", "pig", "koala", "chick", "monster", "alien", "robot"
};
/* earlier MovieTime presets still stored on a profile */
static const char *const AVATAR_LEGACY[] = { "lion", "rabbit", "bird", NULL };

int mt_avatar_preset_count(void) { return (int)(sizeof AVATAR_PRESETS / sizeof AVATAR_PRESETS[0]); }
const char *mt_avatar_preset_id(int i) { return i >= 0 && i < mt_avatar_preset_count() ? AVATAR_PRESETS[i] : ""; }
int mt_avatar_preset_ok(const char *id) {
  if (!id || !*id) return 0;
  for (int i = 0; i < mt_avatar_preset_count(); i++) if (!strcmp(AVATAR_PRESETS[i], id)) return 1;
  for (int i = 0; AVATAR_LEGACY[i]; i++) if (!strcmp(AVATAR_LEGACY[i], id)) return 1;
  return 0;
}

static int u8_chars(const char *s) {
  int n = 0;
  for (const unsigned char *p = (const unsigned char *)s; *p; p++) if ((*p & 0xc0) != 0x80) n++;
  return n;
}

int mt_display_name_ok(const char *in, char *out, size_t cap) {
  if (out && cap) out[0] = 0;
  if (!in || !out || cap < 2) return 0;
  while (*in && (unsigned char)*in <= 32) in++;
  size_t n = strlen(in);
  while (n && (unsigned char)in[n - 1] <= 32) n--;
  if (!n || n >= cap) return 0;
  memcpy(out, in, n); out[n] = 0;
  for (const unsigned char *p = (const unsigned char *)out; *p; p++) if (*p < 32) return 0;
  int chars = u8_chars(out);
  return chars >= 1 && chars <= 32;
}

const cJSON *mt_profile_avatar(const cJSON *body) {
  if (!cJSON_IsObject(body)) return NULL;
  const cJSON *p = js_obj(body, "profile");
  if (!p) p = body;
  return cJSON_GetObjectItemCaseSensitive(p, "avatar");
}

void mt_patch_message(int status, const unsigned char *body, size_t n, char *out, size_t cap) {
  if (!out || !cap) return;
  out[0] = 0;
  if (body && n) {
    char *tmp = malloc(n + 1);
    if (tmp) {
      memcpy(tmp, body, n); tmp[n] = 0;
      cJSON *j = cJSON_Parse(tmp);
      free(tmp);
      if (j) {
        const char *msg = js_str(j, "error", NULL);
        if (!msg || !*msg) msg = js_str(j, "message", NULL);
        if (!msg || !*msg) msg = js_str(js_obj(j, "error"), "message", NULL);
        if (msg && *msg) snprintf(out, cap, "%s", msg);
        cJSON_Delete(j);
      }
    }
  }
  if (out[0]) return;
  if (status == 405) snprintf(out, cap, "%s", "Profile update is not available yet");
  else if (status == 404) snprintf(out, cap, "%s", "Profile not found");
  else if (status == 413) snprintf(out, cap, "%s", "Image is larger than 150 KB");
  else if (status == 400) snprintf(out, cap, "%s", "That profile change was rejected");
  else snprintf(out, cap, "%s", mt_status_message(status));
}

cJSON *mt_patch_rating_sources_body(const char *csv) {
  cJSON *o = cJSON_CreateObject();
  cJSON *arr = cJSON_CreateArray();
  if (!o || !arr) { cJSON_Delete(o); cJSON_Delete(arr); return NULL; }
  char buf[200];
  snprintf(buf, sizeof buf, "%s", csv ? csv : "");
  for (char *p = buf; *p; ) {
    char *c = strchr(p, ',');
    if (c) *c = 0;
    if (*p) cJSON_AddItemToArray(arr, cJSON_CreateString(p));
    if (!c) break;
    p = c + 1;
  }
  cJSON_AddItemToObject(o, "rating_sources", arr);
  return o;
}
int mt_rating_sources_csv(const cJSON *body, char *out, size_t cap) {
  if (out && cap) out[0] = 0;
  if (!body || !out || cap < 2) return 0;
  const cJSON *p = js_obj(body, "profile");
  if (!p) p = body;
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(p, "rating_sources");
  if (!v) v = cJSON_GetObjectItemCaseSensitive(p, "ratingSources");
  if (!v) {
    const cJSON *st = js_obj(body, "settings");
    if (st) {
      v = cJSON_GetObjectItemCaseSensitive(st, "rating_sources");
      if (!v) v = cJSON_GetObjectItemCaseSensitive(st, "ratingSources");
    }
  }
  if (!v) return 0;
  size_t u = 0;
  if (cJSON_IsString(v) && v->valuestring) {
    snprintf(out, cap, "%s", v->valuestring);
    return 1;
  }
  if (!cJSON_IsArray(v)) return 0;
  const cJSON *it;
  cJSON_ArrayForEach(it, v) {
    if (!cJSON_IsString(it) || !it->valuestring || !it->valuestring[0]) continue;
    size_t n = strlen(it->valuestring);
    if (u && u + 1 < cap) out[u++] = ',';
    if (u + n >= cap) break;
    memcpy(out + u, it->valuestring, n);
    u += n;
    out[u] = 0;
  }
  return 1;
}
cJSON *mt_patch_name_body(const char *name) {
  cJSON *o = cJSON_CreateObject();
  if (o) cJSON_AddStringToObject(o, "display_name", name ? name : "");
  return o;
}
cJSON *mt_patch_avatar_preset_body(const char *id) {
  cJSON *o = cJSON_CreateObject(), *av = cJSON_CreateObject();
  if (!o || !av) { cJSON_Delete(o); cJSON_Delete(av); return NULL; }
  cJSON_AddStringToObject(av, "kind", "preset");
  cJSON_AddStringToObject(av, "id", id ? id : "");
  cJSON_AddItemToObject(o, "avatar", av);
  return o;
}
cJSON *mt_patch_avatar_image_body(const char *data_url) {
  cJSON *o = cJSON_CreateObject(), *av = cJSON_CreateObject();
  if (!o || !av) { cJSON_Delete(o); cJSON_Delete(av); return NULL; }
  cJSON_AddStringToObject(av, "kind", "image");
  cJSON_AddStringToObject(av, "data_url", data_url ? data_url : "");
  cJSON_AddItemToObject(o, "avatar", av);
  return o;
}
cJSON *mt_patch_avatar_clear_body(void) {
  cJSON *o = cJSON_CreateObject();
  if (o) cJSON_AddNullToObject(o, "avatar");
  return o;
}
const char *mt_avatar_data_url_of(const cJSON *body) {
  const cJSON *av = mt_profile_avatar(body);
  if (!cJSON_IsObject(av)) return "";
  return pick_str(av, "data_url", "dataUrl", "dataURL");
}

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

size_t mt_b64_encode(const unsigned char *in, size_t n, char *out, size_t cap) {
  size_t need = ((n + 2) / 3) * 4;
  if (!out || cap <= need) return 0;
  size_t o = 0;
  for (size_t i = 0; i < n; i += 3) {
    unsigned v = (unsigned)in[i] << 16;
    if (i + 1 < n) v |= (unsigned)in[i + 1] << 8;
    if (i + 2 < n) v |= in[i + 2];
    out[o++] = B64[(v >> 18) & 63];
    out[o++] = B64[(v >> 12) & 63];
    out[o++] = i + 1 < n ? B64[(v >> 6) & 63] : '=';
    out[o++] = i + 2 < n ? B64[v & 63] : '=';
  }
  out[o] = 0;
  return o;
}

static int b64_val(unsigned char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

size_t mt_b64_decode(const char *in, unsigned char *out, size_t cap) {
  if (!in || !out) return 0;
  size_t o = 0;
  int val = 0, bits = 0;
  for (const unsigned char *p = (const unsigned char *)in; *p; p++) {
    if (*p == '=' || *p == '\n' || *p == '\r') continue;
    int v = b64_val(*p);
    if (v < 0) return 0;
    val = (val << 6) | v; bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (o >= cap) return 0;
      out[o++] = (unsigned char)((val >> bits) & 255);
    }
  }
  return o;
}

int mt_avatar_data_url(const unsigned char *jpeg, size_t n, char *out, size_t cap) {
  if (!jpeg || n < 4 || n > MT_AVATAR_MAX || jpeg[0] != 0xff || jpeg[1] != 0xd8) return 0;
  const char *pre = "data:image/jpeg;base64,";
  size_t plen = strlen(pre);
  if (!out || cap <= plen) return 0;
  memcpy(out, pre, plen);
  size_t wrote = mt_b64_encode(jpeg, n, out + plen, cap - plen);
  return wrote ? 1 : 0;
}
