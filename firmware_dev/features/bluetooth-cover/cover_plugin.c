/* Standard AVRCP 1.6 / BIP cover-art client for the stock BlueZ 5.54 build.
 * The compatibility shim adds attribute 8 to the existing metadata table.
 * Bluetooth audio, pairing and transport ownership remain with BlueZ.
 * GPL-2.0-or-later, following BlueZ's plugin and BIP client interfaces. */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <poll.h>
#include <bluetooth/bluetooth.h>
#include <bluetooth/sdp.h>
#include <bluetooth/sdp_lib.h>
#include <bluetooth/l2cap.h>
#include "stock_guard.h"
#include "obex_io.h"
#include "image_check.h"
#define RUN "/tmp/disc-runtime/"
extern unsigned g_timeout_add(unsigned,int (*)(void *),void *),g_source_remove(unsigned);
typedef struct Node {void *data;struct Node *next;} Node;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed=PTHREAD_COND_INITIALIZER;
static pthread_t worker;
static unsigned epoch,job,refresh,ready_id,timer;
static unsigned retry_at,retries,query_at,queries_left,image_bytes;
static int stopping,worker_started,link_fd=-1;
static void *session,*server;
static char peer[18],handle[8],title[256];
static unsigned char *meta_tramp;
static void (*real_get)(void *);
static void (*real_meta)(void *,void *,const char *,const void *,unsigned);
static const char *keys[8]={(char *)0x4aab7c,(char *)0x4aab94,(char *)0x4aaba8,(char *)0x4aac54,(char *)0x4ac404,(char *)0x4aabbc,(char *)0x4aac04,"ImgHandle"};
static void report(const char *stage,int ready,int error){
 FILE *f=fopen(RUN "bt-cover.state.new","w");if(!f)return;
 fprintf(f,"pid=%d\ngeneration=%u\nid=%u\nready=%d\nmac=%s\nstage=%s\nerror=%d\nattempt=%u\nimage_bytes=%u\nhandle=%s\n",getpid(),epoch,ready_id,ready,peer,stage,error,retries+1,image_bytes,handle);
 fclose(f);rename(RUN "bt-cover.state.new",RUN "bt-cover.state");
}
static int mac_from_path(const char *p,char mac[18]){
 const char *prefix="/org/bluez/hci0/dev_";if(!p||strncmp(p,prefix,strlen(prefix)))return 0;p+=strlen(prefix);
 for(unsigned i=0;i<17;i++){char c=p[i];if(i==2||i==5||i==8||i==11||i==14){if(c!='_')return 0;c=':';}else if(!((c>='0'&&c<='9')||(c>='A'&&c<='F')||(c>='a'&&c<='f')))return 0;mac[i]=c;}mac[17]=0;return 1;
}
static int live_session(void){
 if(!session||!server)return 0;Node *all=*(Node **)0x4e2668;int found=0;
 for(unsigned count=0;all&&count<8;all=all->next,count++)if(all->data==server){found=1;break;}
 if(!found)return 0;Node *n=*(Node **)((char *)server+16);
 for(unsigned count=0;n&&count<16;n=n->next,count++)if(n->data==session)return 1;
 return 0;
}
static void capture_session(void *s){
 void *ctl=*((void **)s+4),*p=ctl?*(void **)ctl:0,*mp=p?*(void **)((char *)p+0x3c):0;char mac[18];
 if(mp&&mac_from_path(*(char **)mp,mac)){
  pthread_mutex_lock(&lock);
  if(s!=session||strcmp(mac,peer)){
   session=s;server=*(void **)s;snprintf(peer,sizeof peer,"%s",mac);epoch++;handle[0]=title[0]=0;refresh=retry_at=retries=queries_left=0;job++;
   report("connecting",0,0);pthread_cond_signal(&changed);
  }
  pthread_mutex_unlock(&lock);
 }
}
static void cover_meta(void *mp,void *item,const char *key,const void *value,unsigned n){
 /* Metadata can arrive through either AVRCP control or browsing. Locate its
  * live controller session in the native lists, so both paths are covered. */
 Node *servers=*(Node **)0x4e2668;void *owner=0;
 for(unsigned i=0;servers&&i<8&&!owner;servers=servers->next,i++){
  Node *sessions=*(Node **)((char *)servers->data+16);
  for(unsigned j=0;sessions&&j<16;sessions=sessions->next,j++){
   void *s=sessions->data,*ctl=*((void **)s+4),*p=ctl?*(void **)ctl:0;
   if(p&&*(void **)((char *)p+0x3c)==mp){owner=s;break;}
  }
 }
 if(owner)capture_session(owner);
 char mac[18];if(key&&value&&mac_from_path(*(char **)mp,mac)){
  pthread_mutex_lock(&lock);
  if(!strcmp(peer,mac)){
   if(!strcmp(key,"Title")){
    unsigned bytes=n<sizeof title-1?n:sizeof title-1;
    if(strlen(title)!=bytes||memcmp(title,value,bytes)){memcpy(title,value,bytes);title[bytes]=0;handle[0]=0;retry_at=retries=0;job++;report("waiting_handle",0,0);}
   }else if(!strcmp(key,"ImgHandle")&&n==7){
    int valid=1;for(unsigned i=0;i<7;i++)if(((const char *)value)[i]<'0'||((const char *)value)[i]>'9')valid=0;
    if(valid&&(memcmp(handle,value,7)||!ready_id)){memcpy(handle,value,7);handle[7]=0;queries_left=query_at=0;job++;pthread_cond_signal(&changed);}
   }
  }
  pthread_mutex_unlock(&lock);
 }
 real_meta(mp,item,key,value,n);
}
static void flush(void *p,unsigned n){syscall(4147,p,n,3);}
static void jump(unsigned *out,const void *p){unsigned a=(unsigned)(uintptr_t)p;out[0]=0x3c190000u|(a>>16);out[1]=0x37390000u|(a&65535);out[2]=0x03200008;out[3]=0;}
static void hook(unsigned address,void *fn,unsigned char *tramp){
 memcpy(tramp,(void *)(uintptr_t)address,16);jump((unsigned *)(tramp+16),(void *)(uintptr_t)(address+16));
 mprotect((void *)((uintptr_t)tramp&~4095u),4096,7);flush(tramp,32);
 jump((unsigned *)(uintptr_t)address,fn);flush((void *)(uintptr_t)address,16);
}
static int main_tick(void *unused){
 (void)unused;pthread_mutex_lock(&lock);
 if(session&&!live_session()){session=server=0;peer[0]=handle[0]=title[0]=0;epoch++;refresh=retry_at=queries_left=0;job++;report("disconnected",0,0);pthread_cond_signal(&changed);}
 unsigned t=cover_io_ms();
 if(retry_at&&(int)(t-retry_at)>=0){retry_at=0;job++;pthread_cond_signal(&changed);}
 if(queries_left&&!handle[0]&&(int)(t-query_at)>=0){queries_left--;query_at=t+1000;refresh=1;}
 void *s=refresh&&live_session()?session:0;refresh=0;
 pthread_mutex_unlock(&lock);if(s)real_get(s);return !stopping;
}
static int proto_psm(sdp_data_t *root){
 if(!root||!SDP_IS_SEQ(root->dtd))return 0;
 for(sdp_data_t *stack=root->val.dataseq;stack;stack=stack->next){
  if(!SDP_IS_SEQ(stack->dtd))continue;
  int psm=0,obex=0;
  for(sdp_data_t *proto=stack->val.dataseq;proto;proto=proto->next){
   if(!SDP_IS_SEQ(proto->dtd))continue;sdp_data_t *d=proto->val.dataseq;
   if(!d||d->dtd!=SDP_UUID16)continue;
   if(d->val.uuid.value.uuid16==L2CAP_UUID&&d->next&&d->next->dtd==SDP_UINT16)psm=d->next->val.uint16;
   if(d->val.uuid.value.uuid16==OBEX_UUID)obex=1;
  }if(psm&&obex)return psm;
 }return 0;
}
static int discover(const char *mac){
 bdaddr_t dest;str2ba(mac,&dest);sdp_session_t *s=sdp_connect(BDADDR_ANY,&dest,SDP_RETRY_IF_BUSY);if(!s)return 0;
 uuid_t uuid;sdp_uuid16_create(&uuid,AV_REMOTE_TARGET_SVCLASS_ID);uint32_t range=0x0000ffff;
 sdp_list_t *search=sdp_list_append(0,&uuid),*attrs=sdp_list_append(0,&range),*records=0;int psm=0;
 if(!sdp_service_search_attr_req(s,search,SDP_ATTR_REQ_RANGE,attrs,&records)){
  for(sdp_list_t *n=records;n;n=n->next){int found=proto_psm(sdp_data_get(n->data,SDP_ATTR_ADD_PROTO_DESC_LIST));if(found)psm=found;}
 }
 sdp_list_free(search,0);sdp_list_free(attrs,0);sdp_list_free(records,(sdp_free_func_t)sdp_record_free);sdp_close(s);return psm;
}
static unsigned be16(const unsigned char *p){return (unsigned)p[0]*256+p[1];}
static void put16(unsigned char *p,unsigned n){p[0]=(unsigned char)(n>>8);p[1]=(unsigned char)n;}
static int packet(int fd,const unsigned char *out,unsigned bytes,unsigned char *in,unsigned cap){
 return cover_obex_exchange(fd,out,bytes,in,cap);
}
static int obex_open(const char *mac,int psm,uint32_t *connection){
 int fd=socket(AF_BLUETOOTH,SOCK_SEQPACKET|SOCK_CLOEXEC,BTPROTO_L2CAP);if(fd<0)return -1;
 struct l2cap_options options;socklen_t olen=sizeof options;if(!getsockopt(fd,SOL_L2CAP,L2CAP_OPTIONS,&options,&olen)){options.imtu=4096;setsockopt(fd,SOL_L2CAP,L2CAP_OPTIONS,&options,sizeof options);}
 struct timeval timeout={2,0};setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout);setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
 struct sockaddr_l2 address={.l2_family=AF_BLUETOOTH,.l2_psm=htobs((uint16_t)psm)};str2ba(mac,&address.l2_bdaddr);
 if(connect(fd,(void *)&address,sizeof address)){close(fd);return -1;}
 cover_obex_reset(fd);
 unsigned char req[26]={0x80,0,26,0x10,0,0x10,0,0x46,0,19,0x71,0x63,0xdd,0x54,0x4a,0x7e,0x11,0xe2,0xb4,0x7c,0,0x50,0xc2,0x49,0,0x48},reply[4096];
 int n=packet(fd,req,sizeof req,reply,sizeof reply);if(n<7||reply[0]!=0xa0){close(fd);return -1;}
 *connection=0xffffffffu;
 for(unsigned at=7;at<(unsigned)n;){unsigned tag=reply[at],kind=tag>>6,span=(kind<2?((unsigned)n-at>=3?be16(reply+at+1):0):kind==2?2:5);if(!span||span>(unsigned)n-at)break;
  if(tag==0xcb&&span==5)*connection=(uint32_t)reply[at+1]<<24|(uint32_t)reply[at+2]<<16|(uint32_t)reply[at+3]<<8|reply[at+4];at+=span;
 }return fd;
}
static unsigned connection_header(unsigned char *p,uint32_t connection){if(connection==0xffffffffu)return 0;p[0]=0xcb;p[1]=connection>>24;p[2]=connection>>16;p[3]=connection>>8;p[4]=connection;return 5;}
static int obex_image(int fd,uint32_t connection,const char *id,const char *path,unsigned *bytes_out){
 unsigned char req[96]={0x83,0,0},reply[65536];unsigned n=3;n+=connection_header(req+n,connection);
 const char *mime="x-bt/img-thm";unsigned bytes=(unsigned)strlen(mime)+1;req[n]=0x42;put16(req+n+1,bytes+3);memcpy(req+n+3,mime,bytes);n+=bytes+3;
 req[n]=0x30;put16(req+n+1,19);for(unsigned j=0;j<7;j++){req[n+3+j*2]=0;req[n+4+j*2]=(unsigned char)id[j];}req[n+17]=req[n+18]=0;n+=19;
 put16(req+1,n);FILE *f=fopen(path,"wb");if(!f)return 0;unsigned total=0,expected=0;int ok=0,have_expected=0;
 for(unsigned rounds=0;rounds<256;rounds++){
  int got=packet(fd,req,n,reply,sizeof reply);if(got<3||(reply[0]!=0x90&&reply[0]!=0xa0))break;
  int valid=1;for(unsigned at=3;at<(unsigned)got;){unsigned tag=reply[at],kind=tag>>6,span=(kind<2?((unsigned)got-at>=3?be16(reply+at+1):0):kind==2?2:5);
   if(!span||span>(unsigned)got-at){valid=0;break;}
   if(tag==0xc3){unsigned length=(unsigned)reply[at+1]<<24|(unsigned)reply[at+2]<<16|(unsigned)reply[at+3]<<8|reply[at+4];if((have_expected&&length!=expected)||length>DISC_BT_COVER_MAX_BYTES){valid=0;break;}expected=length;have_expected=1;}
   if(tag==0x48||tag==0x49){if(span<3||total+span-3>DISC_BT_COVER_MAX_BYTES||fwrite(reply+at+3,1,span-3,f)!=span-3){valid=0;break;}total+=span-3;}at+=span;
  }if(!valid)break;if(reply[0]==0xa0){ok=total>4;break;}n=3+connection_header(req+3,connection);put16(req+1,n);
 }
 if(fclose(f))ok=0;*bytes_out=total;
 if(ok)ok=cover_image_file(path,total,expected,have_expected);
 if(!ok){unlink(path);if(!errno)errno=EBADMSG;}return ok;
}
static void retry_locked(const char *stage,int error){
 refresh=queries_left=query_at=0;handle[0]=0;
 if(retries<2){retries++;retry_at=cover_io_ms()+1000;report("retrying",0,error);}
 else{retry_at=0;report(stage,0,error);}
}
static void *fetch_worker(void *unused){
 (void)unused;unsigned seen=0,current=0;uint32_t connection=0;char connected[18]="";
 while(!stopping){
  pthread_mutex_lock(&lock);while(!stopping&&seen==job)pthread_cond_wait(&changed,&lock);
  seen=job;unsigned token=epoch;char mac[18],id[8];memcpy(mac,peer,sizeof mac);memcpy(id,handle,sizeof id);pthread_mutex_unlock(&lock);if(stopping)break;
  if(current!=token||strcmp(mac,connected)){
   if(link_fd>=0)close(link_fd);link_fd=-1;connected[0]=0;current=token;if(!mac[0])continue;
   errno=0;int psm=discover(mac);if(psm)link_fd=obex_open(mac,psm,&connection);int error=errno;
   pthread_mutex_lock(&lock);
   if(epoch==token){if(link_fd>=0){snprintf(connected,sizeof connected,"%s",mac);handle[0]=0;refresh=1;queries_left=2;query_at=cover_io_ms()+1000;report("waiting_handle",0,0);}else retry_locked(psm?"obex_failed":"sdp_failed",error);}
   /* Handles belong to the newly opened BIP session. Never use one copied
    * before CONNECT; obtain a fresh one through the original AVRCP parser. */
   pthread_mutex_unlock(&lock);continue;
  }
  if(!id[0]||link_fd<0)continue;
  unsigned received=0;errno=0;int ok=obex_image(link_fd,connection,id,RUN "bt-cover.jpg.new",&received);int error=errno;pthread_mutex_lock(&lock);image_bytes=received;
  if(epoch==token&&!strcmp(id,handle)){
   if(ok&&!rename(RUN "bt-cover.jpg.new",RUN "bt-cover.jpg")){ready_id++;retries=retry_at=0;report("ready",1,0);}
   else{if(link_fd>=0)close(link_fd);link_fd=-1;connected[0]=0;cover_obex_reset(-1);retry_locked("image_failed",error?error:errno);}
  }else{unlink(RUN "bt-cover.jpg.new");if(!ok){if(link_fd>=0)close(link_fd);link_fd=-1;connected[0]=0;cover_obex_reset(-1);}}
  pthread_mutex_unlock(&lock);
 }
 if(link_fd>=0){close(link_fd);link_fd=-1;}return 0;
}
static int plugin_init(void){
 for(unsigned i=0;i<sizeof cover_guards/sizeof *cover_guards;i++)if(memcmp((void *)(uintptr_t)cover_guards[i].address,cover_guards[i].bytes,16))return -1;
 meta_tramp=mmap(0,4096,3,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);if(meta_tramp==MAP_FAILED)return -1;
 if(mprotect((void *)0x421000,0x4000,7)||mprotect((void *)0x429000,4096,7))return -1;
 hook(0x4292e8,cover_meta,meta_tramp);real_get=(void *)0x421720;real_meta=(void *)meta_tramp;
 mprotect(meta_tramp,4096,5);
 unsigned table=(unsigned)(uintptr_t)keys,hi=(table+0x8000u)>>16,lo=table&65535;
 *(unsigned *)0x42409c=0x3c140000u|hi;*(unsigned *)0x4240ac=0x26940000u|lo;
 *(unsigned *)0x4218ec=0x3c160000u|hi;*(unsigned *)0x42192c=0x26d60000u|lo;
 *(unsigned *)0x424130=(*(unsigned *)0x424130&0xffff0000u)|8;
 *(unsigned *)0x4219b4=(*(unsigned *)0x4219b4&0xffff0000u)|8;
 flush((void *)0x421000,0x4000);flush((void *)0x429000,4096);mprotect((void *)0x421000,0x4000,5);mprotect((void *)0x429000,4096,5);
 report("waiting_connection",0,0);timer=g_timeout_add(200,main_tick,0);worker_started=!pthread_create(&worker,0,fetch_worker,0);return worker_started?0:-1;
}
static void plugin_exit(void){
 stopping=1;if(timer)g_source_remove(timer);pthread_cond_signal(&changed);
 if(worker_started){pthread_cancel(worker);pthread_join(worker,0);}if(link_fd>=0)close(link_fd);
 report("stopped",0,0);
 /* BlueZ unloads plugins only after profiles have disconnected. */
 if(!mprotect((void *)0x421000,0x4000,7)&&!mprotect((void *)0x429000,4096,7)){
  for(unsigned i=0;i<sizeof cover_guards/sizeof *cover_guards;i++)memcpy((void *)(uintptr_t)cover_guards[i].address,cover_guards[i].bytes,16);
  flush((void *)0x421000,0x4000);flush((void *)0x429000,4096);mprotect((void *)0x421000,0x4000,5);mprotect((void *)0x429000,4096,5);
 }
}
struct Plugin {const char *name,*version;int priority;int (*init)(void);void (*exit)(void);void *begin,*end;};
/* The vendor launches BlueZ with --plugin=a2dp,avrcp. This is an AVRCP
 * extension under that existing filter; it does not register another AVRCP
 * profile. BlueZ explicitly permits multiple descriptors in the same group. */
__attribute__((visibility("default"))) struct Plugin bluetooth_plugin_desc={"avrcp","5.54",0,plugin_init,plugin_exit,0,0};
