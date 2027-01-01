#ifndef MOVIETIME_RELEASE_CHECK_H
#define MOVIETIME_RELEASE_CHECK_H
#include <stdio.h>
#include <string.h>
#include "cJSON.h"

/* The package inspector checks this same string the updater reads. */
static const char *volatile mt_release_record = "MT_RELEASE:" MOVIETIME_RELEASE;
#define MT_RUNNING_TAG (mt_release_record + sizeof("MT_RELEASE:") - 1)

static int mt_calendar_code(const char *tag) {
  int y, m, d, n;
  char canonical[32];
  if (!tag || sscanf(tag, "v%4d.%2d.%2d-%2d", &y, &m, &d, &n) != 4 ||
      y < 2000 || y > 2099 || m < 1 || m > 12 || d < 1 || n < 1) return 0;
  const int days[] = {0,31,28 + (y % 4 == 0),31,30,31,30,31,31,30,31,30,31};
  snprintf(canonical, sizeof canonical, "v%04d.%02d.%02d-%d", y, m, d, n);
  if (d > days[m] || strcmp(tag, canonical)) return 0;
  return y * 1000000 + m * 10000 + d * 100 + n;
}

static inline int mt_release_newer(const char *tag, const char *running) {
  int current = mt_calendar_code(running);
  return current && mt_calendar_code(tag) > current;
}

/* Only accept the official page and the asset for this device. */
static inline int mt_release_matches(const cJSON *r, const char *file) {
  if (!cJSON_IsObject(r) || !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(r, "draft")) ||
      !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(r, "prerelease"))) return 0;
  const cJSON *tag = cJSON_GetObjectItemCaseSensitive(r, "tag_name");
  const cJSON *page = cJSON_GetObjectItemCaseSensitive(r, "html_url");
  if (!cJSON_IsString(tag) || !mt_calendar_code(tag->valuestring) || !cJSON_IsString(page)) return 0;
  char expected[192];
  snprintf(expected, sizeof expected, "https://github.com/iamloghin/movietime/releases/tag/%s", tag->valuestring);
  if (strcmp(page->valuestring, expected)) return 0;
  snprintf(expected, sizeof expected, "https://github.com/iamloghin/movietime/releases/download/%s/%s", tag->valuestring, file);
  const cJSON *assets = cJSON_GetObjectItemCaseSensitive(r, "assets"), *a;
  if (!cJSON_IsArray(assets)) return 0;
  int found = 0;
  cJSON_ArrayForEach(a, assets) {
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(a, "name");
    if (!cJSON_IsString(name) || strcmp(name->valuestring, file)) continue;
    const cJSON *url = cJSON_GetObjectItemCaseSensitive(a, "browser_download_url");
    if (found || !cJSON_IsString(url) || strcmp(url->valuestring, expected)) return 0;
    found = 1;
  }
  return found;
}
#endif
