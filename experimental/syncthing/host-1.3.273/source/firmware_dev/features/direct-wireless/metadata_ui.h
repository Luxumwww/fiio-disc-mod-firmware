/* Bounded metadata/cover side channel; UI thread performs nonblocking reads only. */
#include "../bluetooth-cover/cover_limits.h"
extern int socket(int,int,int),bind(int,const void *,unsigned),recvfrom(int,void *,unsigned,int,void *,unsigned *),sendto(int,const void *,unsigned,int,const void *,unsigned);
extern unsigned inet_addr(const char *);
static int direct_meta_fd=-1;static unsigned direct_meta_at,direct_meta_poll_at,direct_pcm_kbps,direct_pcm_rate,direct_pcm_bits,direct_pcm_active,direct_pcm_paused,direct_meta_rate,direct_meta_bits=32,direct_play_state,direct_cover_id,direct_cover_pending;
static char direct_title[193],direct_artist[145],direct_album[193];
static unsigned direct_cover_pixels[2][360*360];static unsigned char direct_cover_encoded[DISC_BT_COVER_MAX_BYTES];
static unsigned direct_cover_side,direct_cover_format,direct_cover_total;static unsigned long long direct_cover_parts;
static ImageDesc direct_cover_desc={5u|(360u<<10)|(360u<<21),360*360*4,direct_cover_pixels[0]};
extern void free(void *);
static int direct_jpeg_bounded(const unsigned char *p,unsigned n){
 if(n<24||p[0]!=255||p[1]!=216)return 0;unsigned at=2;
 while(at+4<n){
  if(p[at++]!=255)return 0;while(at<n&&p[at]==255)at++;if(at>=n)return 0;unsigned marker=p[at++];
  if(marker==217||marker==218)return 0;if(marker==1||(marker>=208&&marker<=215))continue;
  if(at+2>n)return 0;unsigned size=(unsigned)p[at]<<8|p[at+1];if(size<2||size>n-at)return 0;
  if(marker>=192&&marker<=207&&marker!=196&&marker!=200&&marker!=204){
   if(size<8)return 0;unsigned h=(unsigned)p[at+3]<<8|p[at+4],w=(unsigned)p[at+5]<<8|p[at+6];return w&&h&&w<=360&&h<=360;
  }at+=size;
 }return 0;
}
static int direct_cover_decode(unsigned bytes){
 unsigned *out=direct_cover_pixels[direct_cover_side^1];
 if(!direct_cover_format){
  if(bytes!=96*96*4)return 0;
  for(unsigned y=0;y<360;y++)for(unsigned x=0;x<360;x++){unsigned p;memcpy(&p,direct_cover_encoded+((y*96/360)*96+x*96/360)*4,4);out[y*360+x]=p|0xff000000u;}
 }else{
  if(direct_cover_format!=1||!direct_jpeg_bounded(direct_cover_encoded,bytes))return 0;
  int f=open("/tmp/disc-runtime/direct-cover.jpg",1|0x100|0x200,0600);if(f<0)return 0;int ok=write(f,direct_cover_encoded,bytes)==(int)bytes;close(f);if(!ok)return 0;
  unsigned char *rgb=0;unsigned w=0,h=0,c=0;
  ok=FN(0x42f150,int (*)(const char *,void **,unsigned *,unsigned *,unsigned *))("/tmp/disc-runtime/direct-cover.jpg",(void **)&rgb,&w,&h,&c);
  if(!ok||!rgb||!w||!h||w>360||h>360||c!=3){if(rgb)free(rgb);return 0;}
  for(unsigned y=0;y<360;y++)for(unsigned x=0;x<360;x++){const unsigned char *p=rgb+((y*h/360)*w+x*w/360)*3;out[y*360+x]=0xff000000u|(unsigned)p[0]<<16|(unsigned)p[1]<<8|p[2];}
  free(rgb);
 }direct_cover_side^=1;direct_cover_desc.data=direct_cover_pixels[direct_cover_side];return 1;
}
static LvObj *direct_cover_obj;static int direct_cover_ready;
#include "rate_meter.h"
static DirectRateMeter direct_rate_meter;
static unsigned direct_rate_poll;
static int direct_rate_local;
static void direct_rate_read(unsigned t){
 if(t-direct_rate_poll<200)return;direct_rate_poll=t;
 unsigned h[32];int f=open("/tmp/disc-runtime/dwp2.pcm",0);if(f<0){direct_rate_local=0;direct_pcm_rate=direct_pcm_bits=direct_pcm_active=direct_pcm_paused=0;return;}
 int n=read(f,h,sizeof h);close(f);if(n!=(int)sizeof h||h[0]!=0x324d4350u||(h[1]!=1&&h[1]!=2)){direct_rate_local=0;direct_pcm_rate=direct_pcm_bits=direct_pcm_active=direct_pcm_paused=0;return;}
 direct_rate_local=1;
 /* Ring header: rate at word 9, bits at word 10. The playback format is the
  * authoritative display value; the BT sink context keeps its last LDAC rate
  * (e.g. 96000) and must not leak into the Direct page. */
 direct_pcm_rate=h[9];direct_pcm_bits=h[10]?h[10]:32;direct_pcm_active=h[5];direct_pcm_paused=h[6];
 direct_rate_update(&direct_rate_meter,t,h[2],h[4],h[12],h[5]&&!h[7]);
 direct_pcm_kbps=direct_rate_meter.kbps;
}
static struct {unsigned short family,port;unsigned address;unsigned char padding[8];} direct_meta_peer;
static void direct_meta_send(unsigned action){if(direct_meta_fd<0||!direct_meta_at)return;unsigned p[3]={0x34414444u,direct_cover_id,action};sendto(direct_meta_fd,p,sizeof p,0x4040,&direct_meta_peer,sizeof direct_meta_peer);}
static unsigned direct_action_seq,direct_action_pending,direct_action_at,direct_action_tries;
static void direct_action_send(void){unsigned p[3]={0x35414444u,direct_action_seq,direct_action_pending};sendto(direct_meta_fd,p,sizeof p,0x4040,&direct_meta_peer,sizeof direct_meta_peer);direct_action_at=now();direct_action_tries++;}
static void direct_transport(unsigned action){if(direct_meta_fd<0||!direct_meta_at||direct_action_pending)return;direct_action_seq=now()^(unsigned)getpid();if(!direct_action_seq)direct_action_seq=1;direct_action_pending=action;direct_action_tries=0;direct_action_send();}
static void direct_meta_clear(void){if(direct_meta_fd>=0)close(direct_meta_fd);direct_meta_fd=-1;direct_meta_at=direct_pcm_kbps=direct_pcm_rate=direct_pcm_bits=direct_pcm_active=direct_pcm_paused=0;direct_title[0]=direct_artist[0]=direct_album[0]=0;direct_cover_ready=0;direct_cover_id=direct_cover_pending=0;direct_cover_parts=0;direct_action_pending=0;memset(&direct_rate_meter,0,sizeof direct_rate_meter);}
static void direct_meta_poll(unsigned t){
 if(!direct_mode()){if(direct_meta_fd>=0)direct_meta_clear();return;}
 direct_rate_read(t);
 if(t-direct_meta_poll_at<250)return;direct_meta_poll_at=t;
 if(direct_meta_fd<0){direct_meta_fd=socket(2,1,0);if(direct_meta_fd<0)return;struct {unsigned short family,port;unsigned address;unsigned char pad[8];} addr={2,(unsigned short)((39488>>8)|(39488<<8)),0,{0}};if(bind(direct_meta_fd,&addr,sizeof addr)){close(direct_meta_fd);direct_meta_fd=-1;return;}}
 unsigned char packet[1200];for(unsigned i=0;i<64;i++){struct {unsigned short family,port;unsigned address;unsigned char pad[8];} peer;unsigned plen=sizeof peer;int n=recvfrom(direct_meta_fd,packet,sizeof packet,0x40,&peer,&plen);if(n<=0)break;if(peer.address!=inet_addr("192.168.49.1")||n<12)continue;unsigned h[14]={0};memcpy(h,packet,n<56?(unsigned)n:56);
  if(n==12&&h[0]==0x354b4444u&&h[1]==direct_action_seq&&h[2]==direct_action_pending){direct_action_pending=0;continue;}
  if(h[0]==0x344d4444u&&n>=56&&h[9]<=192&&h[10]<=144&&h[11]<=192&&56+h[9]+h[10]+h[11]==(unsigned)n){
   memcpy(&direct_meta_peer,&peer,sizeof peer);direct_meta_at=t;direct_meta_rate=h[2];direct_meta_bits=h[3];if(!direct_rate_local)direct_pcm_kbps=h[5];direct_play_state=h[6];unsigned at=56;memcpy(direct_title,packet+at,h[9]);direct_title[h[9]]=0;at+=h[9];memcpy(direct_artist,packet+at,h[10]);direct_artist[h[10]]=0;at+=h[10];memcpy(direct_album,packet+at,h[11]);direct_album[h[11]]=0;
   if(!h[12]){direct_cover_ready=0;direct_cover_id=direct_cover_pending=0;direct_cover_parts=0;}else if(h[12]!=direct_cover_id&&h[12]!=direct_cover_pending){direct_cover_pending=h[12];direct_cover_format=h[13];direct_cover_total=0;direct_cover_parts=0;direct_meta_send(4);}
  }else if(h[0]==0x34434444u&&h[1]==direct_cover_pending&&h[3]>0&&h[3]<=DISC_DIRECT_COVER_WIRE_MAX_BYTES&&h[2]%1024==0&&h[2]<h[3]&&(unsigned)n==16+((h[3]-h[2])<1024?(h[3]-h[2]):1024)){
   if(direct_cover_total&&direct_cover_total!=h[3])direct_cover_parts=0;direct_cover_total=h[3];
   memcpy(direct_cover_encoded+h[2],packet+16,(unsigned)n-16);direct_cover_parts|=1ull<<(h[2]/1024);
   unsigned parts=(h[3]+1023)/1024;
   if(direct_cover_parts==((1ull<<parts)-1)&&direct_cover_decode(h[3])){direct_cover_id=direct_cover_pending;direct_cover_pending=0;direct_cover_ready=1;direct_meta_send(0);}
  }
 }
 /* Metadata is a cached snapshot, not an audio heartbeat. Only explicit
  * updates/mode exit clear it; PCM liveness comes from the local PCM ring. */
 if(direct_action_pending&&t-direct_action_at>=350){if(direct_action_tries<4)direct_action_send();else direct_action_pending=0;}
}
