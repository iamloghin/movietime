/* Host-only fixtures for the same gate used by the four GitHub Latest callbacks. */
#include <assert.h>
#define MOVIETIME_RELEASE "v2026.12.30-1"
#include "../shared/release_check.h"

int main(void) {
  const char *files[] = {"movietime-android.apk", "movietime-androidtv.apk",
                         "movietime-tizen.tpk", "movietime-webos.ipk"};
  const char *later = "v2026.12.30-2";
  assert(mt_calendar_code(MT_RUNNING_TAG) == 2026123001);
  assert(!mt_release_newer(MT_RUNNING_TAG, MT_RUNNING_TAG));
  assert(mt_release_newer(later, MT_RUNNING_TAG));
  assert(!mt_release_newer(MT_RUNNING_TAG, later));
  assert(!mt_calendar_code("v2027.02.29-1"));
  assert(!mt_calendar_code("v2026.12.30-2-beta"));
  for (int i = 0; i < 4; ++i) {
    char url[256], page[256];
    snprintf(page, sizeof page, "https://github.com/iamloghin/movietime/releases/tag/%s", later);
    snprintf(url, sizeof url, "https://github.com/iamloghin/movietime/releases/download/%s/%s", later, files[i]);
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "tag_name", later);
    cJSON_AddStringToObject(r, "html_url", page);
    cJSON_AddFalseToObject(r, "draft");
    cJSON_AddFalseToObject(r, "prerelease");
    cJSON *assets = cJSON_AddArrayToObject(r, "assets");
    assert(!mt_release_matches(r, files[i]));
    cJSON *asset = cJSON_CreateObject();
    cJSON_AddItemToArray(assets, asset);
    cJSON_AddStringToObject(asset, "name", files[i]);
    cJSON_AddStringToObject(asset, "browser_download_url", url);
    assert(mt_release_matches(r, files[i]));
    assert(!mt_release_matches(r, files[(i + 1) % 4]));
    cJSON_ReplaceItemInObject(r, "prerelease", cJSON_CreateTrue());
    assert(!mt_release_matches(r, files[i]));
    cJSON_ReplaceItemInObject(r, "prerelease", cJSON_CreateFalse());
    cJSON_ReplaceItemInObject(r, "html_url", cJSON_CreateString("https://example.org/"));
    assert(!mt_release_matches(r, files[i]));
    cJSON_Delete(r);
  }
}
