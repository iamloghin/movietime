/* Link stubs for the round33 parser test. No network and no profile id. */
#include <stddef.h>
#include <stdint.h>

const char *store_get(const char *k, const char *def) { (void)k; return def ? def : ""; }
void store_set(const char *k, const char *v) { (void)k; (void)v; }
void store_flush(void) {}
unsigned char *cache_read(const char *key, long maxAgeSec, size_t *len) { (void)key; (void)maxAgeSec; if (len) *len = 0; return NULL; }
void cache_write(const char *key, const unsigned char *data, size_t len) { (void)key; (void)data; (void)len; }
int mtsync_signed_in(void) { return 0; }
const char *mtsync_profile_id(void) { return ""; }
const char *mtsync_sync_url(void) { return "https://movietime-sync.vercel.app"; }
void mtsync_set_rating_sources(const char *csv, void *cb, void *ud) { (void)csv; (void)cb; (void)ud; }
double app_now(void) { return 0; }
unsigned net_get_hdr(const char *url, const char *extraHeader, void *cb, void *ud) { (void)url; (void)extraHeader; (void)cb; (void)ud; return 0; }
int sb_is_imdb(const char *id) { return id && id[0] == 't' && id[1] == 't' && id[2] >= '0' && id[2] <= '9'; }
void gfx_rrect(float x, float y, float w, float h, float radius, uint32_t color) { (void)x; (void)y; (void)w; (void)h; (void)radius; (void)color; }
float text_draw(const char *utf8, float x, float y, int px, int weight, uint32_t color, float tracking, float maxW, int align) {
  (void)utf8; (void)x; (void)y; (void)px; (void)weight; (void)color; (void)tracking; (void)maxW; (void)align; return 0;
}
void gfx_rect(float x, float y, float w, float h, uint32_t color) { (void)x; (void)y; (void)w; (void)h; (void)color; }
void gfx_rrect_v(float x, float y, float w, float h, float radius, uint32_t top, uint32_t bottom) { (void)x; (void)y; (void)w; (void)h; (void)radius; (void)top; (void)bottom; }
void gfx_circle(float x, float y, float r, uint32_t color) { (void)x; (void)y; (void)r; (void)color; }
int text_line_height(int px) { return px; }
float text_width(const char *utf8, int px, int weight, float tracking) { (void)utf8; (void)px; (void)weight; (void)tracking; return 0; }

uint32_t ACC = 0xff70a0ffu, ACC2 = 0xffa0c0ffu;
