/* Exercise real row hit callbacks and remote keys. Only network, drawing and playback are doubles. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "cJSON.h"
enum { K_BACK=1, K_UP, K_DOWN, K_LEFT, K_RIGHT, K_OK, DISC_SCREEN, ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };
static int SCR=DISC_SCREEN, starts, errors, nHits;
static cJSON *addons;
static const char *profile="A";
#define DISC_PROFILE() profile
#define sb_addons() addons
#define sb_addon_on(a) 1
#define i18n_lang() "ro"
#define net_json(b) cJSON_Parse((const char *)(b))
#define net_json_free cJSON_Delete
#define toast(m,t,k) (++errors)
#define DISC_BOTTOM 0
#define DISC_TOP 100
#define SB_W 1920
#define SB_H 1080
#define T(x) (x)
#define gfx_rect(...)
#define gfx_rrect(...)
#define text_draw(...)
#define text_draw_wrapped(...)
typedef struct { char name[256],filename[256],title[1024],url[4096]; } Stream;
#define player_next_art(...)
#define player_open() (starts>0)
static void player_play_at(Stream *s,const char *type,const char *id,const char *vid,double pos) {
  assert(!strcmp(s->url,"https://example.invalid/video"));
  assert(!strcmp(s->filename,"home.mp4"));
  assert(!strcmp(id,"link") && !strcmp(vid,"link") && !strcmp(type,"movie") && !pos);
  ++starts;
}
static struct { void (*tap)(int,int); int key,i; } hits[12];
static void hit_act(float x,float y,float w,float h,void (*tap)(int,int),int k,int i) {
  if (i>=0) hits[nHits++]=(typeof(hits[0])){tap,k,i};
}
static char request[256];
static void *pending;
static void (*reply)(int,const unsigned char*,size_t,void*);
static int net_post_hdr_t(const char *url,const char *body,const char *ct,const char *hdr,int ms,
    void (*cb)(int,const unsigned char*,size_t,void*),void *ud) {
  assert(strstr(url,"/api/v1/torbox/library") && strstr(hdr,"X-MovieTime-Profile: A"));
  strcpy(request,body); pending=ud; reply=cb; return 1;
}
#include "shared/discover_cloud.h"
static void answer(int code,const char *s) { reply(code,(const unsigned char *)s,strlen(s),pending); }
static void tap(int i) {
  nHits=0; cloud_draw(); assert(i<nHits);
  hits[i].tap(hits[i].key,hits[i].i);
}
int main(void) {
  addons=cJSON_Parse("[{\"transportUrl\":\"https://movietime-sync.vercel.app/api/addons/torbox-fallback/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa/manifest.json\"}]");
  const char *list="{\"total\":3,\"files\":[{\"id\":\"torrent:9:0\",\"name\":\"home.mp4\"},{\"id\":\"webdl:9:2\",\"name\":\"second.mp4\"},{\"id\":\"webdl:9:3\",\"name\":\"home.mp4\"}]}";
  const char *ok="{\"url\":\"https://example.invalid/video\"}";
  cloud_open(); answer(200,list);
  tap(0); assert(!strcmp(request,"{\"play\":\"torrent:9:0\"}"));
  answer(200,ok); assert(starts==1);
  cloud_key(K_DOWN); cloud_key(K_OK); assert(cloud.folder && !cloud.busy && cloud_count_items()==2);
  tap(1); assert(!strcmp(request,"{\"play\":\"webdl:9:3\"}"));
  answer(502,"{}"); assert(errors && cloud.message && starts==1);
  cloud_key(K_OK); answer(200,ok); assert(starts==2);
  cloud_key(K_BACK); assert(!cloud.folder && cloud.selected==1);
  tap(1); cloud_key(K_DOWN); cloud_key(K_OK); cloud_key(K_BACK); answer(200,ok); assert(starts==2);
  cloud_open(); answer(200,"{\"total\":2,\"files\":[{\"id\":\"usenet:5:0\",\"name\":\"a.mp4\"}]}");
  cloud_key(K_OK); assert(!strcmp(request,"{\"offset\":1}"));
  answer(200,"{\"total\":2,\"files\":[{\"id\":\"usenet:5:1\",\"name\":\"home.mp4\"}]}");
  assert(cloud.folder && cloud_count_items()==2);
  tap(1); profile="B"; answer(200,ok); assert(!cloud.open && starts==2);
  cJSON_Delete(addons); puts("Passed single, folder, retry, Back, pagination and profile tests");
}
