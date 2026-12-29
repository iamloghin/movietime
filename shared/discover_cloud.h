/* Shared by the four native Discover screens. Metadata stays in memory.
   Resolve a short-lived URL only after an explicit file selection. */
#include "core/net.h"
#include "core/json.h"
#include "screens/player.h"
#include <time.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#define MT_LIBRARY_HOST "https://movietime-sync.vercel.app"
static const char *disc_label(const char *en, const char *ro) {
  return !strncmp(i18n_lang(), "ro", 2) ? ro : en;
}
static int disc_latest(void) {
  time_t now = time(NULL);
  struct tm *tm = localtime(&now);
  return tm && tm->tm_year >= 120 && tm->tm_year <= 190 ? 1900 + tm->tm_year : 2026;
}
typedef struct { char id[72], name[512], info[384]; } CloudVideo;
static struct {
  int last, open, busy, n, offset, total, selected, playing;
  char profile[128], token[49];
  const char *message;
  CloudVideo rows[40];
} cloud;
static unsigned cloudGeneration;
static void cloud_close(void) {
  ++cloudGeneration;
  memset(&cloud, 0, sizeof cloud);
}
static const char *cloud_token(void) {
  const char prefix[] = MT_LIBRARY_HOST "/api/addons/torbox-fallback/";
  const cJSON *a;
  cJSON_ArrayForEach(a, sb_addons()) {
    const char *url = js_str(a, "transportUrl", "");
    if (strncmp(url, prefix, sizeof prefix - 1) || !sb_addon_on(a)) continue;
    const char *s = url + sizeof prefix - 1;
    if (strspn(s, "abcdef0123456789") == 48 && !strcmp(s + 48, "/manifest.json")) return s;
  }
  return NULL;
}
static int cloud_current(void) {
  const char *p = DISC_PROFILE(), *t = cloud_token();
  return cloud.open && p && t && !strcmp(p, cloud.profile) && !strncmp(t, cloud.token, 48);
}
static void cloud_reply(int status, const unsigned char *body, size_t len, void *ud) {
  if ((uintptr_t)ud != cloudGeneration || !cloud.open) return;
  if (!cloud_current() || SCR != DISC_SCREEN) { cloud_close(); return; }
  cloud.busy = 0;
  cJSON *json = status == 200 && body && len ? net_json(body) : NULL;
  if (!json) {
    cloud.message = status == 403 ? disc_label("Enable personal videos in the admin dashboard","Activează fișierele personale în panoul de administrare") :
      disc_label("TorBox unavailable. Select to retry","TorBox indisponibil. Selectează pentru a reîncerca");
    return;
  }
  if (cloud.playing) {
    const char *url = js_str(json,"url","");
    Stream st = {0};
    if (!strncmp(url,"https://",8) && strlen(url) < sizeof st.url) {
      snprintf(st.url,sizeof st.url,"%s",url);
      snprintf(st.name,sizeof st.name,"TorBox");
      snprintf(st.title,sizeof st.title,"%s",cloud.rows[cloud.selected].name);
      player_next_art(st.title,"","","");
      player_play_at(&st,"movie","link","link",0);
    } else cloud.message = disc_label("Playback unavailable","Redare indisponibilă");
  } else {
    const cJSON *f;
    cloud.total = (int)js_num(json,"total",0);
    cJSON_ArrayForEach(f, js_arr(json,"files")) {
      if (cloud.n >= 40) break;
      const char *id = js_str(f,"id","");
      if (!*id || strlen(id) >= sizeof cloud.rows[0].id || strspn(id,"abcdefghijklmnopqrstuvwxyz0123456789:") != strlen(id)) continue;
      CloudVideo *v = &cloud.rows[cloud.n++];
      snprintf(v->id,sizeof v->id,"%s",id);
      snprintf(v->name,sizeof v->name,"%s",js_str(f,"name","Video"));
      snprintf(v->info,sizeof v->info,"%s",js_str(f,"info",""));
    }
    if (cloud.last && cloud.n) cloud.selected = cloud.n - 1;
    if (!cloud.n) cloud.message = disc_label("No ready videos. Select to refresh","Niciun video disponibil. Selectează pentru reîmprospătare");
  }
  net_json_free(json);
}
static void cloud_request(int offset, int play) {
  if (cloud.busy || !cloud_current()) return;
  char hdr[320], body[128];
  snprintf(hdr,sizeof hdr,"Authorization: Bearer %s\nX-MovieTime-Profile: %s",cloud.token,cloud.profile);
  cloud.message = NULL;
  cloud.playing = play;
  if (play) snprintf(body,sizeof body,"{\"play\":\"%s\"}",cloud.rows[cloud.selected].id);
  else {
    cloud.last = offset < cloud.offset;
    cloud.n = cloud.selected = 0; cloud.offset = offset;
    snprintf(body,sizeof body,"{\"offset\":%d}",offset);
  }
  cloud.busy = 1;
  if (!net_post_hdr_t(MT_LIBRARY_HOST "/api/v1/torbox/library",body,"application/json",hdr,45000,cloud_reply,(void *)(uintptr_t)++cloudGeneration)) {
    cloud.busy = 0; cloud.message = disc_label("Connection failed","Conexiune eșuată");
  }
}
static void cloud_open(void) {
  cloud_close();
  const char *p = DISC_PROFILE(), *token = cloud_token();
  if (!p || !*p || !token || strpbrk(p,"\r\n") || strlen(p) >= sizeof cloud.profile) {
    toast(disc_label("Connect TorBox in your dashboard","Conectează TorBox în panoul de administrare"),3000,NULL);
    return;
  }
  cloud.open = 1;
  snprintf(cloud.profile,sizeof cloud.profile,"%s",p);
  snprintf(cloud.token,sizeof cloud.token,"%.48s",token);
  cloud_request(0,0);
}
static int cloud_count(void) {
  int n = (int)((SB_H - DISC_BOTTOM - 300) / 100);
  return n >= 8 ? 8 : n >= 5 ? 5 : n >= 4 ? 4 : n >= 2 ? 2 : 1;
}
static void cloud_move(int dir) {
  if (cloud.busy || !cloud.n) return;
  int i = cloud.selected + dir;
  if (i < 0 && cloud.offset) cloud_request(cloud.offset - 40,0);
  else if (i >= cloud.n && cloud.offset + cloud.n < cloud.total) cloud_request(cloud.offset + 40,0);
  else if (i >= 0 && i < cloud.n) cloud.selected = i;
}
static int cloud_key(int k) {
  if (k == K_BACK) cloud_close();
  else if (k == K_UP || k == K_DOWN) cloud_move(k == K_UP ? -1 : 1);
  else if (k == K_LEFT || k == K_RIGHT) cloud_move(k == K_LEFT ? -cloud_count() : cloud_count());
  else if (k == K_OK && !cloud.busy) cloud_request(cloud.offset,cloud.n > 0);
  return 1;
}
static void cloud_tap(int k,int i) {
  if (!cloud.open) return;
  if (i >= 0 && i < cloud.n && !cloud.busy) cloud.selected = i;
  cloud_key(k);
}
static void cloud_draw(void) {
  if (!cloud_current()) { cloud_close(); return; }
  int rows = cloud_count(), first = cloud.selected / rows * rows;
  float x = SB_W * 0.06f, w = SB_W - 2*x, y = DISC_TOP;
  gfx_rect(0,0,SB_W,SB_H,RGB(14,13,22));
  text_draw("‹  Discover",x,y,26,700,WHITE_A(220),0,w/2,ALIGN_LEFT);
  hit_act(x,y-12,w/2,62,cloud_tap,K_BACK,-1);
  text_draw("TorBox",x+w,y,30,800,ACC2,0,w/2,ALIGN_RIGHT);
  y += 66;
  const char *msg = cloud.busy ? T("Loading") : cloud.message;
  if (msg) {
    text_draw_wrapped(msg,x,y,w,3,24,600,WHITE_A(230),0,ALIGN_LEFT,32);
    if (!cloud.busy) hit_act(x,y,w,100,cloud_tap,K_OK,-1);
    if (!cloud.n || cloud.busy) return;
    y += 76;
  }
  for (int i=first;i<first+rows && i<cloud.n;i++,y+=96) {
    CloudVideo *v=&cloud.rows[i]; int on=i==cloud.selected;
    gfx_rrect(x,y,w,86,16,on?ACC:WHITE_A(18));
    text_draw(v->name,x+18,y+9,25,700,on?(ACC_FG|0xff000000u):WHITE_A(255),0,w-36,ALIGN_LEFT);
    text_draw(v->info,x+18,y+46,20,500,on?(ACC_FG|0xff000000u):WHITE_A(170),0,w-36,ALIGN_LEFT);
    hit_act(x,y,w,86,cloud_tap,K_OK,i);
  }
  char range[80];
  snprintf(range,sizeof range,"%d – %d / %d",cloud.offset+first+1,cloud.offset+(first+rows<cloud.n?first+rows:cloud.n),cloud.total);
  text_draw(range,x+w/2,y+15,23,600,WHITE_A(210),0,w/2,ALIGN_CENTER);
  if (first || cloud.offset) { text_draw("‹",x+36,y,42,800,ACC2,0,0,ALIGN_CENTER); hit_act(x,y,w/3,70,cloud_tap,K_LEFT,-1); }
  if (cloud.offset+first+rows<cloud.total) { text_draw("›",x+w-36,y,42,800,ACC2,0,0,ALIGN_CENTER); hit_act(x+w*2/3,y,w/3,70,cloud_tap,K_RIGHT,-1); }
}
