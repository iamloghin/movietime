#include "core/incinema.h"
#include "core/json.h"
#include "core/net.h"
#include "core/mtsync.h"
#include "core/i18n.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAXC 80
#define MAXL 80

static Item films[MAXC];
static int nfilms, ready, inflight;
static unsigned gen;
static time_t fetchedAt;
static struct { char id[24], status[16], date[16]; int show; } lab[MAXL];
static int nlab;

static const char *js2s(const cJSON *o, const char *a, const char *b) {
  const char *s = js_str(o, a, NULL);
  if (s && *s) return s;
  return js_str(o, b, "");
}

static void remember(const char *id, int show, const char *status, const char *date) {
  if (!id || !*id) return;
  int i; for (i = 0; i < nlab; i++) if (!strcmp(lab[i].id, id)) break;
  if (i == nlab) { if (nlab >= MAXL) return; nlab++; }
  snprintf(lab[i].id, sizeof lab[i].id, "%s", id);
  lab[i].show = show;
  snprintf(lab[i].status, sizeof lab[i].status, "%s", status ? status : "");
  snprintf(lab[i].date, sizeof lab[i].date, "%s", date ? date : "");
}

static int find_lab(const char *id) {
  for (int i = 0; i < nlab; i++) if (!strcmp(lab[i].id, id)) return i;
  return -1;
}

void incinema_format_label(const char *status, const char *isoDate, const char *lang, char *out, size_t cap) {
  static const char *RO[] = { "ian.", "feb.", "mar.", "apr.", "mai", "iun.", "iul.", "aug.", "sep.", "oct.", "nov.", "dec." };
  static const char *EN[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
  int ro = lang && !strcmp(lang, "ro");
  int y = 0, m = 0, d = 0;
  int have = isoDate && sscanf(isoDate, "%d-%d-%d", &y, &m, &d) == 3 && m >= 1 && m <= 12 && d >= 1 && d <= 31;
  const char *mon = have ? (ro ? RO[m - 1] : EN[m - 1]) : "";
  if (status && !strcmp(status, "released") && have) {
    if (ro) snprintf(out, cap, "În cinematografe · disponibil digital din %d %s %d", d, mon, y);
    else snprintf(out, cap, "In cinemas · digital from %d %s %d", d, mon, y);
  } else if (status && !strcmp(status, "announced") && have) {
    if (ro) snprintf(out, cap, "În cinematografe · lansare digitală pe %d %s %d", d, mon, y);
    else snprintf(out, cap, "In cinemas · digital release on %d %s %d", d, mon, y);
  } else {
    if (ro) snprintf(out, cap, "În cinematografe · lansare digitală neanunțată");
    else snprintf(out, cap, "In cinemas · digital release not announced");
  }
}

static void take_movie(const char *id, int http, const cJSON *j) {
  if (http == 404 || !j) { remember(id, 0, "", ""); return; }
  if (http != 200) return; /* keep the previous label */
  const char *st = js2s(j, "digital_status", "digitalStatus");
  const char *dt = js2s(j, "digital_release_date", "digitalReleaseDate");
  if (!st || !*st) st = "unknown";
  remember(id, 1, st, dt);
  fprintf(stderr, "[cinema] %s %s %s\n", id, st, dt && dt[0] ? dt : "-");
}

int incinema_test_catalog(const char *json) {
  cJSON *j = cJSON_Parse(json ? json : "");
  nfilms = 0; ready = 1;
  const cJSON *metas = j ? js_arr(j, "metas") : NULL;
  const cJSON *m;
  if (metas) cJSON_ArrayForEach(m, metas) {
    if (nfilms >= MAXC) break;
    sb_fill_item(&films[nfilms], m, "movie");
    if (films[nfilms].id[0]) {
      const char *st = js2s(m, "digital_status", "digitalStatus");
      const char *dt = js2s(m, "digital_release_date", "digitalReleaseDate");
      if (st && *st) remember(films[nfilms].id, 1, st, dt);
      nfilms++;
    }
  }
  cJSON_Delete(j);
  gen++;
  return nfilms;
}

int incinema_test_movie(const char *imdb, int http, const char *json) {
  cJSON *j = json && *json ? cJSON_Parse(json) : NULL;
  take_movie(imdb, http, j);
  cJSON_Delete(j);
  return find_lab(imdb) >= 0;
}

void incinema_test_reset(void) { nfilms = 0; ready = 0; inflight = 0; nlab = 0; gen = 0; fetchedAt = 0; }
unsigned incinema_gen(void) { return gen; }

static void on_catalog(int st, const unsigned char *b, size_t n, void *ud) {
  (void)n; (void)ud; inflight = 0; ready = 1;
  if (st != 200 || !b) { fprintf(stderr, "[cinema] catalog HTTP %d\n", st); return; } /* keep the films already shown */
  incinema_test_catalog((const char *)b);
  fetchedAt = time(NULL);
  fprintf(stderr, "[cinema] %d films\n", nfilms);
}

void incinema_refresh(void) {
  if (inflight) return;
  if (ready && fetchedAt && time(NULL) - fetchedAt < 600) return;
  inflight = 1;
  char url[320];
  snprintf(url, sizeof url, "%s/api/v1/catalog/in-cinema", mtsync_sync_url());
  net_get(url, on_catalog, NULL);
}

int incinema_ready(void) { return ready; }
int incinema_count(void) { return nfilms; }
int incinema_has(const char *imdb) {
  if (!imdb) return 0;
  for (int i = 0; i < nfilms; i++) if (!strcmp(films[i].id, imdb)) return 1;
  return 0;
}
int incinema_copy(ItemList *out) {
  memset(out, 0, sizeof *out);
  if (nfilms <= 0) return 0;
  out->items = malloc(sizeof(Item) * (size_t)nfilms);
  if (!out->items) return 0;
  memcpy(out->items, films, sizeof(Item) * (size_t)nfilms);
  out->n = out->total = nfilms;
  return nfilms;
}

static void on_movie(int st, const unsigned char *b, size_t n, void *ud) {
  (void)n;
  char *id = ud;
  cJSON *j = (st == 200 && b) ? cJSON_Parse((const char *)b) : NULL;
  take_movie(id, st, j);
  cJSON_Delete(j);
  free(id);
}

void incinema_lookup(const char *imdb) {
  if (!imdb || strncmp(imdb, "tt", 2)) return;
  char url[360];
  snprintf(url, sizeof url, "%s/api/v1/catalog/in-cinema/%s", mtsync_sync_url(), imdb);
  net_get(url, on_movie, strdup(imdb));
}

int incinema_label(const char *imdb, char *out, size_t cap) {
  if (out && cap) out[0] = 0;
  if (!imdb || !out || cap < 8) return 0;
  int i = find_lab(imdb);
  if (i >= 0) {
    if (!lab[i].show) return 0;
    incinema_format_label(lab[i].status, lab[i].date, i18n_lang(), out, cap);
    return 1;
  }
  if (incinema_has(imdb)) { /* listed, detail answer not in yet: the unknown line, never a blank that later vanishes */
    incinema_format_label("unknown", "", i18n_lang(), out, cap);
    return 1;
  }
  return 0;
}
