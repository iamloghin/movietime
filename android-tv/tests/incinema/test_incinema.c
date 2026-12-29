#include "core/incinema.h"
#include "core/json.h"
#include <stdio.h>
#include <string.h>

static int fails;
static void ok(int c, const char *m) { if (!c) { fprintf(stderr, "FAIL %s\n", m); fails++; } else printf("ok %s\n", m); }

const char *mtsync_sync_url(void) { return "https://movietime-sync.vercel.app"; }
const char *i18n_lang(void) { return "ro"; }
unsigned net_get(const char *u, void (*cb)(int, const unsigned char *, size_t, void *), void *ud) { (void)u; (void)cb; (void)ud; return 1; }
void sb_fill_item(Item *it, const cJSON *m, const char *type) {
  memset(it, 0, sizeof *it);
  snprintf(it->id, sizeof it->id, "%s", js_str(m, "id", ""));
  snprintf(it->type, sizeof it->type, "%s", type ? type : "movie");
  snprintf(it->name, sizeof it->name, "%s", js_str(m, "name", it->id));
}

int main(void) {
  char lab[160];
  incinema_format_label("released", "2026-11-12", "ro", lab, sizeof lab);
  ok(!strcmp(lab, "În cinematografe · disponibil digital din 12 nov. 2026"), "released label");
  incinema_format_label("announced", "2027-01-15", "ro", lab, sizeof lab);
  ok(!strcmp(lab, "În cinematografe · lansare digitală pe 15 ian. 2027"), "announced label");
  incinema_format_label("unknown", "", "ro", lab, sizeof lab);
  ok(!strcmp(lab, "În cinematografe · lansare digitală neanunțată"), "unknown label");
  incinema_format_label("", NULL, "ro", lab, sizeof lab);
  ok(!strcmp(lab, "În cinematografe · lansare digitală neanunțată"), "missing fields use the unknown label");
  ok(strstr(lab, "fără lansare digitală") == NULL, "never the no-digital-release wording");

  incinema_test_reset();
  ok(incinema_test_catalog("{\"title\":\"În cinema\",\"metas\":[{\"id\":\"tt0111161\",\"type\":\"movie\",\"name\":\"Film\",\"digital_status\":\"released\",\"digital_release_date\":\"2026-11-12\"}]}") == 1, "catalog keeps the film");
  ok(incinema_has("tt0111161"), "listed film is in cinema");
  ok(incinema_label("tt0111161", lab, sizeof lab) && !strcmp(lab, "În cinematografe · disponibil digital din 12 nov. 2026"), "catalog digital fields show at once");
  incinema_test_movie("tt0111161", 200, "{\"id\":\"tt0111161\",\"digital_status\":\"released\",\"digital_release_date\":\"2026-11-12\"}");
  ok(incinema_label("tt0111161", lab, sizeof lab) && !strcmp(lab, "În cinematografe · disponibil digital din 12 nov. 2026"), "detail fields replace the placeholder");
  ok(incinema_label("tt0111161", lab, sizeof lab) && strstr(lab, "12 nov. 2026"), "label stays after a later read");
  incinema_test_movie("tt0000001", 404, "{\"error\":\"not found\"}");
  ok(!incinema_label("tt0000001", lab, sizeof lab), "404 hides the label");
  if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
  printf("all incinema tests passed\n");
  return 0;
}
