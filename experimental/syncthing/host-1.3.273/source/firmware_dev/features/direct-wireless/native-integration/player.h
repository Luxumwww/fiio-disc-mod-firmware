/* DWP2 source adapter for the existing, verified native codec dispatcher.
 * Control work stays on PLAYER's existing control tick. The decoder worker
 * only copies frame-aligned S32LE bytes; it never opens a second PCM device. */
#include "../dwp2/dwp2_playout.h"
#include "player_guard.h"
extern void *malloc(unsigned);
extern void free(void *);
static Dwp2PcmRing *dw_ring;
static volatile unsigned dw_epoch,dw_generation,dw_rate,dw_handle;
static unsigned dw_serial,dw_ready,dw_running,dw_retry,dw_report;
static unsigned dw_stops,dw_stop_reason,dw_heartbeat_age;
static volatile unsigned dw_armed,dw_blocks,dw_bytes,dw_waits;
static volatile unsigned dw_refilling,dw_refills;
static unsigned dw_start_buffer_ms;
static Dwp2PlayoutClock dw_playout_clock;
static int dw_result;
static int (*dw_real_info)(const char *,void **);
static int (*dw_real_timedwait)(void *,void *,const long *);
static void *(*dw_real_pcm_open)(unsigned,unsigned,unsigned,const void *);
static int (*dw_pcm_is_ready)(void *),(*dw_pcm_close)(void *);
static void *(*dw_real_pcm_params_get)(unsigned,unsigned,unsigned);
static void (*dw_pcm_params_init)(void *);
static unsigned dw_params_reused;
static volatile unsigned dw_deadline_fixes;
static int dw_timedwait(void *condition,void *mutex,const long *deadline){
 unsigned caller=(unsigned)__builtin_return_address(0);
 /* The stock QPlay deadline adds 500 ms without normalizing nanoseconds. */
 if(caller>=0x5e69a0&&caller<0x5e6a70&&deadline&&deadline[1]>=1000000000L){
  long normalized[2]={deadline[0]+deadline[1]/1000000000L,deadline[1]%1000000000L};dw_deadline_fixes++;
  return dw_real_timedwait(condition,mutex,normalized);
 }return dw_real_timedwait(condition,mutex,deadline);
}
static int dw_uri(const char *path){const char *p="dwp2://native/";if(!path)return 0;while(*p)if(*path++!=*p++)return 0;return 1;}
static unsigned dw_playing_mode(void){unsigned p=PC_WORD(0x83dfc0);return p?PC_WORD(p+4):0;}
static int dw_current(void){return dw_ring&&dw_ring->magic==DWP2_PCM_MAGIC&&dw_ring->epoch==dw_epoch&&dw_ring->generation==dw_generation&&dw_ring->active&&!dw_ring->fault;}
static int dw_media_info(const char *path,void **out){
 if(!dw_uri(path))return dw_real_info(path,out);
 *out=0;if(!dw_armed||!dw_current())return -1;
 unsigned *info=malloc(22u*4u);if(!info)return -1;memset(info,0,22u*4u);
 info[0]=dw_rate;info[1]=2;info[2]=dw_rate*64u;info[3]=32;
 *out=info;return 0;
}
static int dw_codec_open(const char *path,unsigned rate){
 if(!dw_uri(path)||!dw_armed||!dw_current()||(rate&&rate!=dw_rate))return -1;
 unsigned tries=0;while(!dwp2_pcm_trylock(dw_ring)){if(++tries>20||!dw_current())return -1;pc_real_usleep(1000);}
 int ok=dw_current();if(ok){dw_ring->consumer_generation=dw_generation;dw_ring->consumer_pid=(unsigned)getpid();}
 dwp2_pcm_unlock(dw_ring);if(!ok)return -1;
 dw_refilling=0;
 dwp2_playout_clock_start(&dw_playout_clock,dw_rate,milliseconds());
 dw_handle=0x6d000000u|(++dw_serial&0xffffffu);return (int)dw_handle;
}
static int dw_codec_ours(int handle){return ((unsigned)handle&0xff000000u)==0x6d000000u;}
static int dw_codec_close(int handle){
 if((unsigned)handle!=dw_handle)return 0;
 if(dw_ring&&dwp2_pcm_trylock(dw_ring)){
  if(dw_ring->consumer_pid==(unsigned)getpid()&&dw_ring->consumer_generation==dw_generation){dw_ring->consumer_pid=0;dw_ring->consumer_generation=0;}
  dwp2_pcm_unlock(dw_ring);
 }return 0;
}
static int dw_codec_read(int handle,void *data,unsigned count){
 if((unsigned)handle!=dw_handle||!data||count<8)return -44;
 unsigned epoch=dw_epoch,generation=dw_generation,rate=dw_rate;
 unsigned target=(rate/100u)*8u;if(target>count)target=count;target&=~7u;
 unsigned empty_since=0;
 for(unsigned waits=0;;waits++){
  unsigned decoder=PC_WORD(0x83dfb8);
  if(!dw_armed||(unsigned)handle!=dw_handle||epoch!=dw_epoch||generation!=dw_generation||!dw_current()||(decoder&&PC_WORD(decoder+8)))return -44;
  if(dwp2_pcm_trylock(dw_ring)){
   if(!dw_armed||(unsigned)handle!=dw_handle||epoch!=dw_epoch||generation!=dw_generation||!dw_current()){dwp2_pcm_unlock(dw_ring);return -44;}
   unsigned r=dw_ring->consumed,n=dw_ring->written-r;
   if(n>DWP2_PCM_CAPACITY){dw_ring->fault=2;dwp2_pcm_unlock(dw_ring);return -44;}
   if(dw_ring->paused||n)empty_since=0;
   unsigned take=0;
   if(!dw_ring->paused){
    unsigned t=milliseconds();
    if(dw_refilling){
     if(dwp2_playout_ready(dw_ring,n,t)){
      dw_refilling=0;
      dwp2_playout_clock_start(&dw_playout_clock,rate,t);
     }
    }else if(!n&&!dw_ring->ended){
     if(!empty_since)empty_since=t;
     else if(t-empty_since>=DWP2_PLAYOUT_REFILL_AFTER_MS){dw_refilling=1;dw_refills++;}
    }
    if(!dw_refilling&&(n>=target||(n&&waits>=15))){
     take=n<target?n:target;
     take&=~7u;
     if(!dwp2_playout_allow(&dw_playout_clock,rate,take,t))take=0;
    }
   }
   if(take){
    unsigned pos=r&(DWP2_PCM_CAPACITY-1u),first=take;
    if(first>DWP2_PCM_CAPACITY-pos)first=DWP2_PCM_CAPACITY-pos;
    memcpy(data,dw_ring->pcm+pos,first);if(first<take)memcpy((char *)data+first,dw_ring->pcm,take-first);
    dw_ring->consumed=r+take;dwp2_pcm_unlock(dw_ring);dw_blocks++;dw_bytes+=take;return (int)take;
   }
   if(!waits&&n<target){dw_ring->underruns++;dw_waits++;}
   dwp2_pcm_unlock(dw_ring);
  }
  pc_real_usleep(1000);
 }
}
static int dw_map(void){
 int f=open(DWP2_PCM_PATH,2);if(f<0)return 0;
 unsigned h[32];int n=read(f,h,128);if(n!=128||h[0]!=DWP2_PCM_MAGIC||h[1]!=DWP2_PCM_ABI){close(f);return 0;}
 if(dw_ring&&h[2]==dw_ring->epoch){close(f);return 1;}
 void *p=mmap(0,sizeof(Dwp2PcmRing),3,1,f,0);close(f);if(p==(void *)-1)return 0;
 if(dw_ring)munmap(dw_ring,sizeof *dw_ring);dw_ring=p;return 1;
}
static void dw_stop(unsigned reason){
 dw_stops++;dw_stop_reason=reason;
 dw_armed=0;dwp2_pcm_barrier();
 unsigned handle=dw_handle;dw_codec_close((int)handle);dw_handle=0;dwp2_pcm_barrier();
 /* Only stop the source we own. A native mode switch may already have
  * closed it and opened a different source before this tick runs. */
 unsigned decoder=PC_WORD(0x83dfb8);
 if(dw_running&&dw_playing_mode()==15&&decoder&&PC_WORD(decoder)==handle)PC_FN(0x456200,void (*)(void))();
 dw_running=0;
}
static void dw_native_tick(void){
 if(!dw_ready)return;unsigned now=pc_seconds();
 int selected=pc_enabled()&&pc_workmode()==5;
 if(!selected){if(dw_running)dw_stop(1);return;}
 if(now!=dw_retry){
  dw_retry=now;
  int f=open(DWP2_PCM_PATH,0);unsigned h[4]={0};if(f>=0){int n=read(f,h,sizeof h);close(f);if(n!=(int)sizeof h)h[0]=0;}
  if(h[0]==DWP2_PCM_MAGIC&&(!dw_ring||h[2]!=dw_ring->epoch)){dw_stop(2);dw_map();}
 }
 /* Snapshot the producer first, then read the clock. Reading the clock at
  * tick entry can make a healthy, concurrently updated heartbeat look one
  * second in the future and spuriously stop the native decoder. */
 unsigned heartbeat=dw_ring?dw_ring->heartbeat:0;
 dw_heartbeat_age=pc_seconds()-heartbeat;
 int live=dw_ring&&dw_ring->active&&!dw_ring->fault&&dw_heartbeat_age<=3;
 if(dw_running&&(!live||dw_epoch!=dw_ring->epoch||dw_generation!=dw_ring->generation))dw_stop(live?4:3);
 if(live&&!dw_running&&dwp2_pcm_trylock(dw_ring)){
   unsigned rate=dw_ring->rate,queued=dw_ring->written-dw_ring->consumed;
   int valid=dw_ring->channels==2&&dw_ring->bits==32&&rate>=8000&&rate<=384000;
   int start=valid&&dw_ring->active&&!dw_ring->fault&&dwp2_playout_ready(dw_ring,queued,milliseconds());
   if(start){
    dw_epoch=dw_ring->epoch;dw_generation=dw_ring->generation;dw_rate=rate;
    dw_start_buffer_ms=queued*125u/rate;
   }
   dwp2_pcm_unlock(dw_ring);
   if(start){
    /* Match the stock stream entry: stop the previous track, register the
     * existing stream callbacks, then let audio_track_create start decode. */
    if(dw_playing_mode()!=15)PC_FN(0x456200,void (*)(void))();
    if(!PC_WORD(0x85f890))PC_FN(0x466a70,void (*)(unsigned))(15);
    dw_armed=1;char uri[80];snprintf(uri,sizeof uri,"dwp2://native/%u.pcm",dw_generation);
    dw_result=PC_FN(0x46301c,int (*)(const char *))(uri);
    dw_running=dw_result==0;if(!dw_running)dw_armed=0;
   }else if(!valid)dw_result=-10;
 }
 if(now!=dw_report){
  unsigned queued=0,reserve=0;
  if(dw_ring&&dwp2_pcm_trylock(dw_ring)){
   unsigned rate=dw_ring->rate;
   if(rate>=8000&&rate<=384000){
    queued=(dw_ring->written-dw_ring->consumed)*125u/rate;
    reserve=dwp2_playout_reserve(rate)*125u/rate;
   }
   dwp2_pcm_unlock(dw_ring);
  }
  dw_report=now;char b[640];int n=snprintf(b,sizeof b,"pid=%d\nready=%u\nrunning=%u\nepoch=%u\ngeneration=%u\nrate=%u\nbits=32\nchannels=2\nhandle=%u\nblocks=%u\nbytes=%u\nwaits=%u\nresult=%d\nwork_mode=%d\nplaying_mode=%u\nupdated=%u\nstops=%u\nstop_reason=%u\nheartbeat_age=%u\npcm_params_reused=%u\nqueued_ms=%u\nreserve_ms=%u\nstart_buffer_ms=%u\nrefilling=%u\nrefills=%u\n",getpid(),dw_ready,dw_running,dw_epoch,dw_generation,dw_rate,dw_handle,dw_blocks,dw_bytes,dw_waits,dw_result,pc_workmode(),dw_playing_mode(),now,dw_stops,dw_stop_reason,dw_heartbeat_age,dw_params_reused,queued,reserve,dw_start_buffer_ms,dw_running?dw_refilling:0,dw_refills);
  int f=open("/tmp/disc-runtime/dwp2-player.state.new",1|0x100|0x200,0600);if(f>=0){int ok=n>0&&n<(int)sizeof b&&write(f,b,(unsigned)n)==n;close(f);if(ok)rename("/tmp/disc-runtime/dwp2-player.state.new","/tmp/disc-runtime/dwp2-player.state");}
 }
}
static int dw_direct_selected(void){
 char direct=0;
 int file=open("/usr/data/disc-runtime/module-data/disc-bt-meter/direct-mode-selected",0);
 if(file>=0){if(read(file,&direct,1)!=1)direct=0;close(file);}
 return direct=='1';
}
static void *dw_open_internal_pcm(unsigned card,unsigned device,unsigned flags,const void *config){
 const unsigned *stock=config;
 unsigned sink=PC_WORD(0x83dfe4);
 if((unsigned)__builtin_return_address(0)!=0x4789a0||!dw_armed||dw_rate!=44100||
    pc_workmode()!=5||dw_playing_mode()!=15||!sink||pc_route()!=6||card!=0||device!=3||flags||
    stock!=(const unsigned *)(unsigned long)(sink+0x34)||stock[0]!=2||stock[1]!=44100||
    stock[2]!=7056||stock[3]!=2||stock[4]!=7)
  return dw_real_pcm_open(card,device,flags,config);
 if(!dw_direct_selected())return dw_real_pcm_open(card,device,flags,config);
 /* Match the stock 40 ms period used by higher rates. Round up to a
  * 128-byte DMA boundary and preserve stock format and threshold rules. */
 unsigned reduced[8];
 memcpy(reduced,stock,sizeof reduced);
 reduced[2]=1776;
 void *pcm=dw_real_pcm_open(card,device,flags,reduced);
 if(pcm&&dw_pcm_is_ready(pcm))return pcm;
 if(pcm)dw_pcm_close(pcm);
 return dw_real_pcm_open(card,device,flags,config);
}
static void *dw_get_internal_pcm_params(unsigned card,unsigned device,unsigned flags){
 if((unsigned)__builtin_return_address(0)!=0x477c3c||card!=0||device!=3||flags||
    pc_workmode()!=5||!dw_direct_selected())
  return dw_real_pcm_params_get(card,device,flags);

 /* Match stock TinyALSA's HW_REFINE query. Its normal helper cannot open
  * a second copy of the single playback substream while the sink owns it. */
 static const char device_path[]="/dev/snd/pcmC0D3p";
 void *params=malloc(0x25c);
 if(!params)return 0;
 dw_pcm_params_init(params);
 unsigned sink=PC_WORD(0x83dfe4);
 void *mutex=sink?(void *)(unsigned long)(sink+0x1c):0;
 if(mutex)pthread_mutex_lock(mutex);
 int fd=-1;
 if(sink&&sink==PC_WORD(0x83dfe4)){
  unsigned entry=sink+6*0x54,handle=PC_WORD(entry+0x74);
  if(PC_WORD(entry+0x60)==card&&PC_WORD(entry+0x64)==device&&
     PC_WORD(entry+0x68)&&handle&&dw_pcm_is_ready((void *)(unsigned long)handle)){
   int existing=(int)PC_WORD(handle);
   char path[48],actual[sizeof device_path];
   snprintf(path,sizeof path,"/proc/self/fd/%d",existing);
   int n=readlink(path,actual,sizeof actual);
   if(n==(int)sizeof device_path-1&&!memcmp(actual,device_path,(unsigned)n))fd=existing;
  }
 }
 int opened=fd<0;
 if(opened)fd=open(device_path,2|0x80); /* MIPS O_RDWR | O_NONBLOCK. */
 int ok=fd>=0&&ioctl(fd,0xc25c4110u,params)==0;
 if(opened&&fd>=0)close(fd);
 if(!opened&&ok)dw_params_reused++;
 if(mutex)pthread_mutex_unlock(mutex);
 if(ok)return params;
 free(params);
 return 0;
}
static void dw_native_install(void){
 for(unsigned i=0;i<sizeof(dw_player_guards)/sizeof(dw_player_guards[0]);i++)if(memcmp((const void *)(unsigned long)dw_player_guards[i].address,dw_player_guards[i].bytes,16))return;
 dw_real_info=dlsym(0,"GetAudioMediaInfo");if(!dw_real_info)return;
 void *pthread_library=dlopen("libpthread.so.0",2);
 if(pthread_library)dw_real_timedwait=dlsym(pthread_library,"pthread_cond_timedwait");
 if(dw_real_timedwait)PC_WORD(0x8385a0)=(unsigned)dw_timedwait;
 dw_pcm_is_ready=dlsym(0,"pcm_is_ready");
 if(PC_WORD(0x47898c)==0x26270034&&PC_WORD(0x478998)==0x0c209e68&&PC_WORD(0x47899c)==0x00003025){
  dw_real_pcm_open=dlsym(0,"pcm_open");
  dw_pcm_close=dlsym(0,"pcm_close");
  unsigned target=PC_WORD(0x838740);
  if(dw_real_pcm_open&&dw_pcm_is_ready&&dw_pcm_close&&(target==0x825ce0||target==(unsigned)dw_real_pcm_open))
   PC_WORD(0x838740)=(unsigned)dw_open_internal_pcm;
 }
 if(PC_WORD(0x477c34)==0x0c209cdc&&PC_WORD(0x477c38)==0x00e08825){
  static const unsigned init_code[]={0x3c1c0002,0x279cc3ac,0x0399e021,0x27bdffd0};
  static const unsigned params_code[]={0x3c1c0002,0x279ca51c,0x0399e021,0x27bdfec8};
  unsigned query=(unsigned)dlsym(0,"pcm_params_get");
  unsigned original=PC_WORD(0x8385b4);
  if(query&&dw_pcm_is_ready&&(original==0x825ce0||original==query)&&
     !memcmp((const void *)query,params_code,sizeof params_code)&&
     !memcmp((const void *)(query-0x1e90),init_code,sizeof init_code)){
   dw_real_pcm_params_get=(void *)query;
   dw_pcm_params_init=(void *)(query-0x1e90);
   PC_WORD(0x8385b4)=(unsigned)dw_get_internal_pcm_params;
  }
 }
 PC_WORD(0x838228)=(unsigned)dw_media_info;dw_ready=1;
}
