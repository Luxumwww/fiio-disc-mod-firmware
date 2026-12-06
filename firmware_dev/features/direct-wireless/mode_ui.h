/* Reuse native network transport controls, with the existing BT geometry.
 * No BT stack/remote-volume handler is invoked by this page. */
extern int posix_spawn(int *,const char *,const void *,const void *,char *const[],char *const[]),waitpid(int,int *,int),kill(int,int);
#ifndef DISC_DIRECT_RELEASE
#define DISC_DIRECT_RELEASE "1.3.256"
#endif
extern char **environ;
static LvObj *direct_panel,*direct_labels[5],*direct_native_title;
static unsigned direct_native_title_hidden;
static char direct_controls_text[256];
static char direct_rendered[5][512];
static void direct_ui_prepare(LvObj *panel);
#include "metadata_ui.h"
#include "direct_keys.h"
#include "../bluetooth-cover/background.h"
#include "cover_background.h"
static LvObj *direct_origin;
static DiscToolbarStatus direct_origin_toolbar;
static void direct_origin_deleted(void *e){if(lv_event_target(e)==direct_origin)direct_origin=0;}
static void direct_label_text(unsigned i,const char *s){if(strcmp(direct_rendered[i],s)){snprintf(direct_rendered[i],sizeof direct_rendered[i],"%s",s);lv_text(direct_labels[i],s);}}
static struct {LvObj *object;int box[4];unsigned hidden;} direct_saved[12];
static unsigned direct_saved_count;
#include "transport_touch.h"
static DiscTransportTouch direct_button_touch;
static void xy_touch(void *);
static void direct_button_event(void *e,unsigned action){
 unsigned code=lv_event_code(e);int pt[2];void *input=FN(0x4e42e8,void *(*)(void))();if(!input)return;
 FN(0x4e45bc,void (*)(void *,int *))(input,pt);
 int tapped=direct_tap(&direct_button_touch,(unsigned)lv_event_target(e),code,pt[0],pt[1],now());
 if(code==1||code==2||code==3||code==8)xy_touch(e);
 if(tapped)direct_transport(action);
}
static void direct_play_click(void *e){if(!direct_mode()){FN(0x4769d8,void (*)(void *))(e);return;}direct_button_event(e,1);}
static void direct_prev_click(void *e){if(!direct_mode()){if(lv_event_code(e)==7)FN(0x47678c,void (*)(void *))(e);return;}direct_button_event(e,2);}
static void direct_next_click(void *e){if(!direct_mode()){if(lv_event_code(e)==7)FN(0x476604,void (*)(void *))(e);return;}direct_button_event(e,3);}
static void direct_bind_transport(void){
 const unsigned objects[]={0x8de284,0x8de280,0x8de27c},stock[]={0x4769d8,0x47678c,0x476604};
 void (*callbacks[])(void *)={direct_play_click,direct_prev_click,direct_next_click};
 for(unsigned i=0;i<3;i++){
  LvObj *o=LV_GLOBAL(objects[i]);if(!o||!lv_valid(o))continue;
  char *spec=*(char **)((char *)o+8);if(!spec)continue;
  unsigned count=(*(unsigned *)(spec+32)>>16)&63,*events=*(unsigned **)(spec+12);
  if(!events||count>20)continue;
  for(unsigned j=0;j<count;j++)if(events[j*3]==stock[i]){events[j*3]=(unsigned)callbacks[i];events[j*3+2]&=~255u;}
 }
}
static unsigned direct_waiting,direct_start_failed,direct_wait_started,direct_wait_poll,direct_wait_sent,direct_wait_tries;
static const unsigned direct_native_objects[]={0x8de28c,0x8de268,0x8de26c,0x8de288,0x8de284,0x8de280,0x8de27c,0x8de278,0x8de270,0x8de274};
static void direct_selected_save(int on){
 const char *tmp="/usr/data/disc-runtime/module-data/disc-bt-meter/direct-mode-selected.new",*path="/usr/data/disc-runtime/module-data/disc-bt-meter/direct-mode-selected";
 int f=open(tmp,1|0x100|0x200,0600);if(f>=0){char c=on?'1':'0';int ok=write(f,&c,1)==1;close(f);if(ok)rename(tmp,path);}
}
static int direct_request(unsigned operation){
 char text[64];int n=snprintf(text,sizeof text,"%d %u %u %u\n",getpid(),direct_token,operation,++direct_command);int f=open("/tmp/disc-runtime/direct-mode.request.new",1|0x100|0x200,0600);if(f<0)return 0;int ok=write(f,text,n)==n;close(f);return ok&&!rename("/tmp/disc-runtime/direct-mode.request.new","/tmp/disc-runtime/direct-mode.request");
}
static void direct_launch(void){
 if(!direct_request(1)){snprintf(direct_peer_state,sizeof direct_peer_state,"连接启动失败");return;}
 char pid[20],token[20];snprintf(pid,sizeof pid,"%d",getpid());snprintf(token,sizeof token,"%u",direct_token);
 char *args[]={"/bin/sh","/usr/data/disc-runtime/components/disc-bt-meter/releases/" DISC_DIRECT_RELEASE "/direct-worker.sh",pid,token,0};int child=0;
 if(posix_spawn(&child,"/bin/sh",0,0,args,environ))snprintf(direct_peer_state,sizeof direct_peer_state,"连接启动失败");else direct_worker_pid=(unsigned)child;
}
static void direct_wifi_cancel(void){
 char b[80];unsigned pid,token;
 if(textread("/usr/data/disc-settings.wifi-enable",b,sizeof b)&&sscanf(b,"%u %u",&pid,&token)==2&&pid==(unsigned)getpid()&&token==direct_token)unlink("/usr/data/disc-settings.wifi-enable");
}
static void direct_begin_connection(unsigned t){
 direct_waiting=1;direct_start_failed=0;direct_wait_started=t;direct_wait_poll=0;direct_wait_sent=t-2000;direct_wait_tries=0;
 direct_connected=0;snprintf(direct_peer_state,sizeof direct_peer_state,"正在开启直连");
 char b[64];int n=snprintf(b,sizeof b,"%d %u\n",getpid(),direct_token);
 int f=open("/usr/data/disc-settings.wifi-enable",1|0x100|0x200,0600);if(f>=0){write(f,b,n);close(f);}
}
static void direct_wait_connection(unsigned t){
 t=now(); /* Entry may have sampled a newer clock than this tick's t. */
 if(!direct_waiting||t-direct_wait_poll<500)return;direct_wait_poll=t;
 char b[1024],version[32];unsigned pid=0,ready=0,mode=0,stamp=0;int mode_ok=0;
 int n=textread("/tmp/disc-runtime/player-usb.state",b,sizeof b);
 if(n&&sscanf(b,"version=%31s\npid=%u\nready=%u\nwork_mode=%u",version,&pid,&ready,&mode)==4){
  for(int i=0;i+8<n;i++)if((!i||b[i-1]=='\n')&&!memcmp(b+i,"updated=",8)){sscanf(b+i+8,"%u",&stamp);break;}
  mode_ok=ready&&mode==5&&pid&&kill((int)pid,0)==0&&now()/1000-stamp<=3;
 }
 if(!mode_ok){
  if(direct_wait_tries<3&&t-direct_wait_sent>=2000){
   FN(0x48b28c,void (*)(const char *,unsigned,const char *))((const char *)0x695540,12,0);
   direct_wait_sent=t;direct_wait_tries++;
  }
 }else if(access("/usr/data/disc-settings.wifi-enable",0)){
  int status=0;unsigned wifi_pid=0,wifi_stamp=0;
  if(textread("/tmp/disc-runtime/wifi-enable.state",b,sizeof b)&&sscanf(b,"pid=%u\nstatus=%d\nupdated=%u",&wifi_pid,&status,&wifi_stamp)==3&&wifi_pid==(unsigned)getpid()){
   if(status==1){direct_waiting=0;direct_launch();return;}
   if(status<0){direct_waiting=0;direct_start_failed=1;snprintf(direct_peer_state,sizeof direct_peer_state,"Wi-Fi开启失败，请重试");return;}
  }
 }
 if(t-direct_wait_started>=20000){direct_waiting=0;direct_start_failed=1;direct_wifi_cancel();snprintf(direct_peer_state,sizeof direct_peer_state,"直连启动失败，请重试");}
}
static void direct_enter_native(void){
 unsigned output=*(unsigned char *)0x8e1732?4u:6u;
 if(*(unsigned char *)0x8e1728!=output)FN(0x48b28c,void (*)(const char *,unsigned,const char *))((const char *)0x69dcf0,output,0);
 *(unsigned char *)0x8e1728=output;
 *(unsigned char *)0x8e1729=12;*(unsigned *)0x8e16d4=5;
 direct_selected=1;direct_token=now()^(unsigned)getpid();if(!direct_token)direct_token=1;direct_connected=0;direct_state_at=0;
 snprintf(direct_peer_state,sizeof direct_peer_state,"等待手机直连");direct_selected_save(1);
 FN(0x4777e0,void (*)(void))();*(unsigned *)0x8de250=1;direct_begin_connection(now());
 direct_ui_prepare(LV_GLOBAL(0x8de290));
}
static void direct_enter_click(void *e){
 if(lv_event_code(e)!=7)return;
 LvObj *origin=lv_active_screen(lv_disp_default());
 if(origin&&origin!=direct_origin)lv_add_cb(origin,direct_origin_deleted,33,0);
 direct_origin=origin;
 direct_origin_toolbar=disc_toolbar_capture();
 direct_enter_pending=1;
}
static void direct_stop(int remember){if(!direct_selected)return;direct_waiting=0;direct_wifi_cancel();direct_request(0);direct_selected=0;direct_connected=0;if(!remember)direct_selected_save(0);}
static void direct_cancel(void){direct_stop(0);}
static int direct_exit(LvObj *network){
 int restore_origin=direct_origin&&direct_origin!=network&&lv_valid(direct_origin);
 LvObj *target=restore_origin?direct_origin:FN(0x430974,LvObj *(*)(void))();
 if(!target||target==network||!lv_valid(target))return 0;

 direct_cancel();
 /* Keep the stock playback shutdown, with Direct's own return screen. */
 unsigned output=*(unsigned char *)0x8e1732?4u:6u;
 FN(0x48b28c,void (*)(const char *,unsigned,const char *))((const char *)0x69dcf0,output,0);
 *(unsigned char *)0x8e1728=output;
 FN(0x48b28c,void (*)(const char *,unsigned,const char *))((const char *)0x695540,8,0);
 *(unsigned char *)0x8e1729=8;
 *(unsigned *)0x8e16d4=0;
 FN(0x4e2734,void (*)(LvObj *))(target);
 FN(0x477830,void (*)(void))();
 if(restore_origin){
  DiscToolbarStatus toolbar=direct_origin_toolbar;
  toolbar.mode=0;
  disc_toolbar_restore(&toolbar);
 }else FN(0x4790b0,void (*)(void))();
 return 1;
}
typedef void (*DirectExitAnswer)(unsigned confirmed,unsigned dialog_kind);
enum {DIRECT_EXIT_DIALOG_KIND=6};
static void direct_exit_answer(unsigned confirmed,unsigned dialog_kind){
 LvObj *network=LV_GLOBAL(0x8de290);
 LvObj *dialog=LV_GLOBAL(0x8def44);
 if(!direct_mode()||dialog_kind!=DIRECT_EXIT_DIALOG_KIND||!network||!dialog||
    lv_active_screen(lv_disp_default())!=dialog)return;
 if(!confirmed||!direct_exit(network))FN(0x4775a8,void (*)(unsigned))(0);
}
static void direct_back_touch(void *e){
 LvObj *network=LV_GLOBAL(0x8de290);
 int released=lv_event_code(e)==8&&network&&lv_active_screen(lv_disp_default())==network;
 FN(0x4763e0,void (*)(void *))(e);
 if(!released)return;

 /* The stock gesture has already rendered the swipe and opened its dialog.
  * Change the callback only for the dialog just opened from Direct. */
 LvObj *dialog=LV_GLOBAL(0x8def44);
 DirectExitAnswer *answer=(DirectExitAnswer *)0x8def48;
 if(dialog&&lv_active_screen(lv_disp_default())==dialog&&
    *(unsigned *)0x8def40==DIRECT_EXIT_DIALOG_KIND&&*answer==FN(0x4775a8,DirectExitAnswer))
  *answer=direct_exit_answer;
}
static void direct_mode_tick(unsigned t){
 direct_meta_poll(t);
 direct_keys_poll();
 if(!active)return;
 /* The stock UI restores its work mode after the first render. Wait for the
  * runtime startup snapshot before restoring Direct, so stock cannot undo it. */
 if(!direct_checked&&(direct_selected||direct_enter_pending||!access("/tmp/disc-runtime/state",0))){
  char selected[8];direct_checked=1;
  if(!direct_selected&&!direct_enter_pending&&
     textread("/usr/data/disc-runtime/module-data/disc-bt-meter/direct-mode-selected",selected,sizeof selected)&&selected[0]=='1'){
   if(native_network_page()){
    direct_selected=1;direct_token=t^(unsigned)getpid();if(!direct_token)direct_token=1;direct_begin_connection(t);
   }else direct_enter_pending=1;
  }
 }
 if(direct_enter_pending){direct_enter_pending=0;
  unlink("/tmp/disc-online-music/active");
  if(*(unsigned char *)0x8e171c){FN(0x46b7a0,void (*)(void))();FN(0x459f20,void (*)(unsigned))(1);FN(0x459f14,void (*)(void (*)(void)))(direct_enter_native);FN(0x45a940,void (*)(void))();FN(0x459f20,void (*)(unsigned))(0);}else direct_enter_native();
 }
 if(direct_selected&&(!direct_mode()||online_music_session()))direct_cancel();
 if(direct_mode())direct_wait_connection(t);
 if(direct_worker_pid){int status;int p=waitpid((int)direct_worker_pid,&status,1);if(p>0||(p<0&&kill((int)direct_worker_pid,0)))direct_worker_pid=0;}
 if(!direct_mode()||t-direct_state_at<500)return;direct_state_at=t;
 if(direct_waiting||direct_start_failed)return;
 char b[256],state[24];unsigned pid,token,stamp;int connected;
 if(textread("/tmp/disc-runtime/direct-mode.state",b,sizeof b)&&sscanf(b,"pid=%u\ntoken=%u\nupdated=%u\nconnected=%d\nstate=%23s",&pid,&token,&stamp,&connected,state)==5&&pid==(unsigned)getpid()&&token==direct_token&&stamp<=t/1000&&t/1000-stamp<=5){
  direct_connected=connected;snprintf(direct_peer_state,sizeof direct_peer_state,"%s",connected?"已连接":!strcmp(state,"connecting")?"正在连接":!strcmp(state,"failed")?"连接失败，请重试":"等待手机直连");
 }else {direct_connected=0;snprintf(direct_peer_state,sizeof direct_peer_state,"等待手机直连");}
}
static void direct_ui_deleted(void *e){if(lv_event_target(e)!=direct_panel)return;direct_panel=0;direct_saved_count=0;direct_native_title=0;direct_cover_obj=0;for(unsigned i=0;i<5;i++){direct_labels[i]=0;direct_rendered[i][0]=0;}}
static void direct_ui_restore(void){
 direct_bg_hide();
 show(direct_cover_obj,0);
 if(direct_panel&&lv_valid(direct_panel)){
  for(unsigned i=0;i<direct_saved_count;i++){LvObj *o=direct_saved[i].object;if(!o||!lv_valid(o))continue;LvObj *p=parent(o);int *pb=p?(int *)((char *)p+20):0;int *b=direct_saved[i].box;lv_size(o,b[2]-b[0]+1,b[3]-b[1]+1);lv_align(o,1,b[0]-(pb?pb[0]:0),b[1]-(pb?pb[1]:0));show(o,!direct_saved[i].hidden);}
  LvObj *controls=LV_GLOBAL(0x8de288);
  if(controls&&lv_valid(controls)&&parent(controls)==direct_panel&&*(unsigned *)controls==0x7ffd00)lv_text(controls,direct_controls_text);
  if(direct_native_title&&lv_valid(direct_native_title))show(direct_native_title,!direct_native_title_hidden);
  for(unsigned i=0;i<5;i++)show(direct_labels[i],0);
 }
 direct_saved_count=0;
}
static void direct_ui_prepare(LvObj *panel){
 if(!direct_mode()){if(direct_saved_count)direct_ui_restore();return;}
 if(!panel||!lv_valid(panel))return;ensurefonts();
 direct_bind_transport();
 if(direct_panel!=panel){direct_panel=panel;direct_saved_count=0;direct_native_title=0;direct_cover_obj=0;for(unsigned i=0;i<5;i++){direct_labels[i]=0;direct_rendered[i][0]=0;}lv_add_cb(panel,direct_ui_deleted,33,0);}
 LvObj *controls=LV_GLOBAL(0x8de288);
 if(!controls||!lv_valid(controls)||parent(controls)!=panel||*(unsigned *)controls!=0x7ffd00)controls=0;
 int initial=!direct_saved_count;
 if(initial){
  for(unsigned i=0;i<sizeof direct_native_objects/sizeof *direct_native_objects;i++){LvObj *o=LV_GLOBAL(direct_native_objects[i]);if(!o||!lv_valid(o))continue;direct_saved[direct_saved_count].object=o;memcpy(direct_saved[direct_saved_count].box,(char *)o+20,16);direct_saved[direct_saved_count++].hidden=*(unsigned *)((char *)o+0x24)&1;}
  const char *s=controls?*(const char **)((char *)controls+44):0;
  snprintf(direct_controls_text,sizeof direct_controls_text,"%s",s?s:"");
 }
 const int widths[5]={280,244,228,260,260},heights[5]={32,40,30,32,28},ys[5]={26,91,131,271,306};
 for(unsigned i=0;i<5;i++){if(!direct_labels[i]){direct_labels[i]=lv_label(panel);stylezero(direct_labels[i]);smallfont(direct_labels[i],i<2?font22:i==3?font18:font16);statictext(direct_labels[i]);textalign(direct_labels[i],2,0);lv_color(direct_labels[i],i==4?0xff93adb8:0xffe6eef0,0);lv_size(direct_labels[i],widths[i],heights[i]);lv_align(direct_labels[i],2,0,ys[i]);}show(direct_labels[i],1);}
 unsigned n=FN(0x4f889c,unsigned (*)(LvObj *))(panel);for(unsigned i=0;i<n&&i<32;i++){LvObj *o=FN(0x4f8850,LvObj *(*)(LvObj *,int))(panel,(int)i);if(o&&o!=controls&&*(unsigned *)o==0x7ffd00){const char *s=*(const char **)((char *)o+44);if(s&&(!strcmp(s,"DLNA")||!strcmp(s,"在线音乐"))){if(direct_native_title!=o){direct_native_title=o;direct_native_title_hidden=*(unsigned *)((char *)o+0x24)&1;}show(o,0);}}}
 show(LV_GLOBAL(0x8de28c),0);show(LV_GLOBAL(0x8de268),0);show(LV_GLOBAL(0x8de26c),0);
 /* The stock label also owns all three transport buttons. */
 if(controls){
  const char *s=*(const char **)((char *)controls+44);
  if(s&&*s)lv_text(controls,"");
  show(controls,1);
 }
 if(initial){place(0x8de284,76,76,2,0,188);place(0x8de280,52,52,1,54,204);place(0x8de27c,52,52,1,254,204);
 const unsigned icons[]={0x8de278,0x8de270,0x8de274};for(unsigned i=0;i<3;i++){LvObj *o=LV_GLOBAL(icons[i]);if(o&&lv_valid(o)){FN(0x52dcac,void (*)(LvObj *,unsigned))(o,i?205:210);lv_align(o,9,0,0);}}}
 direct_label_text(0,"2.4g Direct");
 int has_meta=direct_connected&&direct_meta_at;int has_pcm=direct_connected&&direct_rate_local&&direct_pcm_rate;int pcm_playing=direct_pcm_active&&!direct_pcm_paused;unsigned ui_now=now();int meta_fresh=has_meta&&ui_now-direct_meta_at<1000;
 LvObj *play_icon=LV_GLOBAL(0x8de278);unsigned play_state=meta_fresh?direct_play_state==3:(has_pcm&&pcm_playing);
 if((has_meta||has_pcm)&&play_icon&&lv_valid(play_icon)){
  /* Stock PNG names describe the artwork, not the action: play.png = two bars
   * (playing), pause.png = triangle (paused/stopped). Same convention as
   * bluetooth-meter/bt_button_status.h (verified in 1.3.26). */
  const char *wanted=play_state?"D:/usr/project/config/img/common/play.png":"D:/usr/project/config/img/common/pause.png";
  /* The stock network page can replace this image independently. Compare
   * its current source instead of caching only our last requested state. */
  if(*(const void **)((char *)play_icon+44)!=wanted)src(play_icon,wanted);
 }
 direct_label_text(1,has_meta&&direct_title[0]?direct_title:has_pcm?"手机直连音频":direct_connected?"等待手机播放":"等待手机直连");
 char tags[512];if(has_meta&&(direct_artist[0]||direct_album[0]))snprintf(tags,sizeof tags,"%s%s%s",direct_artist,direct_artist[0]&&direct_album[0]?"\n":"",direct_album);else if(has_pcm)snprintf(tags,sizeof tags,"PCM 直连音频");else snprintf(tags,sizeof tags,"%s",direct_peer_state);direct_label_text(2,tags);
 show(direct_cover_obj,0);for(unsigned i=1;i<=2;i++){lv_size(direct_labels[i],i==1?280:300,i==1?40:52);lv_align(direct_labels[i],2,0,i==1?90:132);}
 if((has_pcm||has_meta)&&direct_pcm_kbps){snprintf(tags,sizeof tags,"%u.%03u Mbps",direct_pcm_kbps/1000,direct_pcm_kbps%1000);direct_label_text(3,tags);}else if(has_pcm)direct_label_text(3,pcm_playing?"PCM 已接入":"已暂停");else direct_label_text(3,meta_fresh&&direct_play_state==2?"已暂停":"等待音频");
 unsigned shown_rate=has_pcm?direct_pcm_rate:has_meta?direct_meta_rate:0,shown_bits=has_pcm?direct_pcm_bits:direct_meta_bits;
 char b[64];if(!shown_rate)snprintf(b,sizeof b,"-- kHz / PCM --bit");else if(shown_rate%1000)snprintf(b,sizeof b,"%u.%u kHz / PCM %ubit",shown_rate/1000,(shown_rate%1000)/100,shown_bits);else snprintf(b,sizeof b,"%u kHz / PCM %ubit",shown_rate/1000,shown_bits);direct_label_text(4,b);
}


