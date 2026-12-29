/* Shared by the four native Discover screens. Metadata stays in memory.
   Resolve a short-lived URL only after an explicit file selection. */
#include "core/net.h"
#include "core/json.h"
#include "screens/player.h"
#include <time.h>
#include <stdlib.h>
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
typedef struct { int index, count; char id[72], name[512], info[384]; } CloudVideo;
static struct {
  int groups, tail, parent, folder, resolve, advance, open, busy, n, total, selected, playing;
  char profile[128], token[49];
  const char *message;
  CloudVideo *rows;
  char error[256];
} cloud;
static unsigned cloudGeneration;
static void cloud_close(void) {
  ++cloudGeneration;
  free(cloud.rows);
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
static void cloud_request(int offset, int play);
static void cloud_error(const char *message) {
  cloud.busy = 0;
  cloud.message = message;
  toast(message,4500,NULL);
}
static int cloud_count_items(void) {
  return cloud.folder ? cloud.rows[cloud.folder-1].count : cloud.groups;
}
static int cloud_index(int i) {
  return cloud.folder ? cloud.folder-1+i : cloud.rows[i].index;
}
static int cloud_pending(void) {
  return cloud.n < cloud.total && (!cloud.folder || cloud.folder-1 == cloud.tail);
}
static void cloud_select(void) {
  if (cloud.busy || !cloud_current()) return;
  if (!cloud.n) { cloud_request(0,0); return; }
  int index = cloud_index(cloud.selected);
  if (!cloud.folder && index == cloud.tail && cloud_pending() && cloud.rows[index].count == 1) {
    cloud.resolve = 1;
    cloud_request(cloud.n,0);
    return;
  }
  if (!cloud.folder && cloud.rows[index].count > 1) {
    cloud.parent = cloud.selected;
    cloud.folder = index+1;
    cloud.selected = 0;
    cloud.message = NULL;
    return;
  }
  cloud_request(0,1);
}
static void cloud_reply(int status, const unsigned char *body, size_t len, void *ud) {
  if ((uintptr_t)ud != cloudGeneration || !cloud.open) return;
  if (!cloud_current() || SCR != DISC_SCREEN) { cloud_close(); return; }
  cloud.busy = 0;
  cJSON *json = status == 200 && body && len ? net_json(body) : NULL;
  if (!json) {
    snprintf(cloud.error,sizeof cloud.error,"%s (%d)",
      status==403 ? disc_label("Access denied. Check profile permissions","Acces refuzat. Verifică permisiunile profilului") :
      cloud.playing ? disc_label("Cannot get TorBox link. Select to retry","Nu pot obține linkul TorBox. Selectează pentru a reîncerca") :
      disc_label("Cannot load TorBox. Retry","Nu pot încărca TorBox. Reîncearcă"),status);
    cloud.resolve=cloud.advance=0;
    cloud_error(cloud.error);
    return;
  }
  if (cloud.playing) {
    const char *url = js_str(json,"url","");
    Stream st = {0};
    CloudVideo *v=&cloud.rows[cloud_index(cloud.selected)];
    if (!strncmp(url,"https://",8) && url[8] && strlen(url)<sizeof st.url) {
      snprintf(st.url,sizeof st.url,"%s",url);
      snprintf(st.name,sizeof st.name,"TorBox");
      snprintf(st.title,sizeof st.title,"%s",v->name);
      snprintf(st.filename,sizeof st.filename,"%.250s",v->name);
      player_next_art(st.title,"","","");
      player_play_at(&st,"movie","link","link",0);
      if (!player_open()) cloud_error(disc_label("Player did not start","Playerul nu a pornit"));
    } else cloud_error(disc_label("Invalid TorBox playback link","Link de redare TorBox invalid"));
    net_json_free(json);
    return;
  }
  /* /library emits each item's files consecutively, even across page boundaries.
     Keep an index of group starts alongside the flat array. Never retain URLs. */
  int old=cloud.n;
  int total=(int)js_num(json,"total",0);
  const cJSON *files=js_arr(json,"files"), *f;
  int added=cJSON_GetArraySize(files);
  if (added>40 || (!added && total>old) || old+added>total || old+added>16384) goto invalid;
  if (added) {
    CloudVideo *rows=realloc(cloud.rows,(size_t)(old+added)*sizeof *rows);
    if (!rows) goto invalid;
    cloud.rows=rows;
    memset(rows+old,0,(size_t)added*sizeof *rows);
  }
  cJSON_ArrayForEach(f,files) {
    const char *id=js_str(f,"id","");
    const char *sep=strrchr(id,':');
    if (!sep || !sep[1] || strlen(id)>=72 || strspn(id,"abcdefghijklmnopqrstuvwxyz0123456789:")!=strlen(id)) goto invalid;
    CloudVideo *v=&cloud.rows[cloud.n];
    snprintf(v->id,sizeof v->id,"%s",id);
    snprintf(v->name,sizeof v->name,"%s",js_str(f,"name","Video"));
    snprintf(v->info,sizeof v->info,"%s",js_str(f,"info",""));
    if (!cloud.n || strncmp(cloud.rows[cloud.tail].id,id,(size_t)(sep-id+1))) {
      cloud.tail=cloud.n;
      cloud.rows[cloud.groups++].index=cloud.tail;
    }
    cloud.rows[cloud.tail].count++;
    cloud.n++;
  }
  net_json_free(json);
  cloud.total=total;
  if (!cloud.n) cloud.message=disc_label("No videos. Select to refresh","Niciun video. Selectează pentru reîmprospătare");
  if (cloud.resolve) { cloud.resolve=0; cloud_select(); }
  else if (cloud.advance) {
    if (cloud.advance < cloud_count_items()) { cloud.selected=cloud.advance; cloud.advance=0; }
    else if (cloud_pending()) cloud_request(cloud.n,0);
    else cloud.advance=0;
  }
  return;
invalid:
  net_json_free(json);
  free(cloud.rows); cloud.rows=NULL;
  cloud.n=cloud.groups=cloud.folder=cloud.selected=cloud.total=cloud.resolve=cloud.advance=0;
  cloud_error(disc_label("Cannot load list. Retry","Nu pot încărca lista. Reîncearcă"));
}
static void cloud_request(int offset, int play) {
  if (cloud.busy || !cloud_current()) return;
  char hdr[320], body[128];
  snprintf(hdr,sizeof hdr,"Authorization: Bearer %s\nX-MovieTime-Profile: %s",cloud.token,cloud.profile);
  cloud.message = NULL;
  cloud.playing = play;
  if (play) snprintf(body,sizeof body,"{\"play\":\"%s\"}",cloud.rows[cloud_index(cloud.selected)].id);
  else {
    snprintf(body,sizeof body,"{\"offset\":%d}",offset);
  }
  cloud.busy = 1;
  if (!net_post_hdr_t(MT_LIBRARY_HOST "/api/v1/torbox/library",body,"application/json",hdr,45000,cloud_reply,(void *)(uintptr_t)++cloudGeneration)) {
    cloud.advance=cloud.resolve=0; cloud_error(disc_label("Connection failed","Conexiune eșuată"));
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
  int n=cloud_count_items();
  cloud.message=NULL;
  if (i>=n && cloud_pending()) {
    cloud.advance=n;
    cloud_request(cloud.n,0);
  } else cloud.selected=i<0?0:i>=n?n-1:i;
}
static int cloud_key(int k) {
  if (k==K_BACK) {
    if (cloud.busy || cloud.folder) {
      ++cloudGeneration;
      cloud.message=NULL;
      cloud.resolve=cloud.advance=0;
      if (!cloud.busy) { cloud.selected=cloud.parent; cloud.folder=0; }
      else if (!cloud.n) cloud_close();
      cloud.busy=0;
    } else cloud_close();
  } else if (k==K_UP || k==K_DOWN) cloud_move(k==K_UP?-1:1);
  else if (k==K_LEFT || k==K_RIGHT) cloud_move(k==K_LEFT?-cloud_count():cloud_count());
  else if (k==K_OK) cloud_select();
  return 1;
}
static void cloud_tap(int k,int i) {
  if (!cloud.open) return;
  if (i >= 0 && i < cloud_count_items() && !cloud.busy) cloud.selected = i;
  cloud_key(k);
}
static void cloud_draw(void) {
  if (!cloud_current()) { cloud_close(); return; }
  int rows = cloud_count(), first = cloud.selected / rows * rows;
  float x = SB_W * 0.06f, w = SB_W - 2*x, y = DISC_TOP;
  gfx_rect(0,0,SB_W,SB_H,RGB(14,13,22));
  text_draw(cloud.folder?"‹  TorBox":"‹  Discover",x,y,26,700,WHITE_A(220),0,w/2,ALIGN_LEFT);
  hit_act(x,y-12,w/2,62,cloud_tap,K_BACK,-1);
  text_draw("TorBox",x+w,y,30,800,ACC2,0,w/2,ALIGN_RIGHT);
  y += 66;
  const char *msg = cloud.busy ? (cloud.playing ? disc_label("Opening video…","Se deschide videoclipul…") : T("Loading")) : cloud.message;
  if (msg) {
    text_draw_wrapped(msg,x,y,w,3,24,600,WHITE_A(230),0,ALIGN_LEFT,32);
    if (!cloud.busy) hit_act(x,y,w,100,cloud_tap,K_OK,-1);
    if (!cloud.n || cloud.busy) return;
    y += 76;
  }
  int n=cloud_count_items();
  for (int i=first;i<first+rows && i<n;i++,y+=96) {
    int index=cloud_index(i);
    CloudVideo *v=&cloud.rows[index]; int on=i==cloud.selected;
    const char *name=v->name,*info=v->info;
    char desc[128];
    if (!cloud.folder && v->count>1) {
      const char *part=strstr(v->info," · ");
      if (part) {
        part+=strlen(" · ");
        const char *next=strstr(part," · ");
        name=next ? next+strlen(" · ") : part;
      }
      snprintf(desc,sizeof desc,"%s  ·  %d%s %s  ›",disc_label("Folder","Dosar"),v->count,
        index==cloud.tail && cloud_pending()?"+":"",disc_label("videos","videoclipuri"));
      info=desc;
    }
    gfx_rrect(x,y,w,86,16,on?ACC:WHITE_A(18));
    text_draw(name,x+18,y+9,25,700,on?(ACC_FG|0xff000000u):WHITE_A(255),0,w-36,ALIGN_LEFT);
    text_draw(info,x+18,y+46,20,500,on?(ACC_FG|0xff000000u):WHITE_A(170),0,w-36,ALIGN_LEFT);
    hit_act(x,y,w,86,cloud_tap,K_OK,i);
  }
  char range[80];
  snprintf(range,sizeof range,"%d – %d / %d%s",first+1,first+rows<n?first+rows:n,n,cloud_pending()?"+":"");
  text_draw(range,x+w/2,y+15,23,600,WHITE_A(210),0,w/2,ALIGN_CENTER);
  if (first) { text_draw("‹",x+36,y,42,800,ACC2,0,0,ALIGN_CENTER); hit_act(x,y,w/3,70,cloud_tap,K_LEFT,-1); }
  if (first+rows<n || cloud_pending()) { text_draw("›",x+w-36,y,42,800,ACC2,0,0,ALIGN_CENTER); hit_act(x+w*2/3,y,w/3,70,cloud_tap,K_RIGHT,-1); }
}
