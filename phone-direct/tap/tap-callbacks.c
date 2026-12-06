#include <gum/guminterceptor.h>
#include <string.h>
#include <stdint.h>
extern int socket(int,int,int);
extern int bind(int,const void*,unsigned);
extern int close(int);
extern long sendto(int,const void*,unsigned long,int,const void*,unsigned);
extern long recvfrom(int,void*,unsigned long,int,void*,void*);
extern int clock_gettime(int,void*);
extern int *__errno(void);


typedef struct {long sec,nsec;} Time;
typedef struct {uint16_t family;char path[108];} Addr;
typedef struct {uint32_t magic,id,rate,format,channels,frames,seq,uid,gl,gr,hash,frame_size;} Header;
typedef struct {void *proxy,*track,*original;unsigned long frames;uint32_t id,seq;uint64_t last_seen;} Track;
typedef struct {void *proxy,*buffer,*track;} Local;
typedef struct {Track track_slots[32];int last_error;uint64_t packet_count,frame_count,drop_count;} State;
extern State tap_state;
extern int tap_fd;
#define tracks (tap_state.track_slots)
#define fd tap_fd

#define packets (tap_state.packet_count)

#define dropped (tap_state.drop_count)
static Addr target={1,"\0disc-track-tap"};
static uint64_t now_ms(void){Time t;clock_gettime(1,&t);return (uint64_t)t.sec*1000+t.nsec/1000000;}
static uint32_t hash(const unsigned char *p,unsigned n){uint32_t h=2166136261u;while(n--)h=(h^*p++)*16777619u;return h;}

void init_tap(void){fd=socket(1,2|0x800|0x80000,0);if(fd<0)tap_state.last_error=*__errno();}
void ready_tap(void){uint32_t ready[2]={0x33545044,0x72656164};sendto(fd,ready,sizeof ready,0x4040,&target,17);}
void stop_tap(void){if(fd>=0){close(fd);fd=-1;}}

void stats(uint64_t *p){p[0]=packets;p[1]=tap_state.frame_count;p[2]=dropped;p[3]=fd;p[4]=tap_state.last_error;}
static Track *find(void *p){for(unsigned i=0;i<32;i++)if(tracks[i].proxy==p)return &tracks[i];return 0;}
void get_enter(GumInvocationContext *ic){
 Local *l=gum_invocation_context_get_listener_invocation_data(ic,sizeof(Local));
 l->proxy=gum_invocation_context_get_nth_argument(ic,0);l->buffer=gum_invocation_context_get_nth_argument(ic,1);l->track=0;
 if((unsigned char *)gum_invocation_context_get_return_address(ic)!=(unsigned char *)main_base+0x23e27c)return;
 unsigned char *proxy=l->proxy;if(!proxy[0x38]||proxy[0x39])return;
 unsigned char *t=(void *)ic->cpu_context->x[20];
 if(*(void **)(t+0x1f0)!=l->proxy)return;
 unsigned rate=*(uint32_t *)(t+0x170),fmt=*(uint32_t *)(t+0x174),ch=*(uint32_t *)(t+0x17c),uid=*(uint32_t *)(t+0x194),usage=*(uint32_t *)(t+0x64);
 unsigned width=fmt==1?2:fmt==2?1:fmt==6?3:4;
 if(rate<8000||rate>384000||fmt<1||fmt>6||ch<1||ch>2||uid<10000||(usage!=1&&usage!=14)||*(uint64_t *)(proxy+0x28)!=ch*width)return;
 l->track=t;
}
void get_leave(GumInvocationContext *ic){
 Local *l=gum_invocation_context_get_listener_invocation_data(ic,sizeof(Local));
 if(!l->track||(int)(intptr_t)gum_invocation_context_get_return_value(ic)!=0)return;
 unsigned long n=*(unsigned long *)l->buffer;void *raw=*((void **)l->buffer+1);if(!n||!raw)return;
 Track *t=find(l->proxy);
 if(!t)for(unsigned i=0;i<32;i++)if(!tracks[i].proxy){t=&tracks[i];t->proxy=l->proxy;t->id=(uint32_t)((uintptr_t)l->track>>4);break;}
 if(!t){uint64_t oldest=now_ms();Track *candidate=0;for(unsigned i=0;i<32;i++)if(tracks[i].last_seen<oldest){oldest=tracks[i].last_seen;candidate=&tracks[i];}
  if(candidate&&now_ms()-oldest>5000){memset(candidate,0,sizeof *candidate);t=candidate;t->proxy=l->proxy;t->id=(uint32_t)((uintptr_t)l->track>>4);}}
 if(!t)return;t->track=l->track;t->original=raw;t->frames=n;t->last_seen=now_ms();

}
void release_enter(GumInvocationContext *ic){
 void *proxy=gum_invocation_context_get_nth_argument(ic,0);void *buffer=gum_invocation_context_get_nth_argument(ic,1);Track *t=find(proxy);if(!t)return;
 unsigned long n=*(unsigned long *)buffer;if(!n||n>t->frames||n>65536)return;
 unsigned char *meta=t->track;unsigned rate=*(uint32_t *)(meta+0x170),fmt=*(uint32_t *)(meta+0x174),ch=*(uint32_t *)(meta+0x17c),uid=*(uint32_t *)(meta+0x194);
 unsigned size=(unsigned)*(uint64_t *)((unsigned char *)proxy+0x28);unsigned char *raw=*((unsigned char **)buffer+1);
 if(raw<(unsigned char *)t->original||raw+n*size>(unsigned char *)t->original+t->frames*size)return;
 for(unsigned long at=0;at<n;){unsigned count=n-at>1024?1024:(unsigned)(n-at);unsigned char packet[8240];Header h={0x33545044,t->id,rate,fmt,ch,count,++t->seq,uid,0,0,0,size};
  memcpy(&h.gl,meta+0x578,4);memcpy(&h.gr,meta+0x57c,4);
  memcpy(packet+sizeof h,raw+at*size,count*size);h.hash=hash(packet+sizeof h,count*size);memcpy(packet,&h,sizeof h);
  long result=sendto(fd,packet,sizeof h+count*size,0x4040,&target,17);
  if(result==(long)(sizeof h+count*size)){packets++;tap_state.frame_count+=count;}else {dropped++;tap_state.last_error=*__errno();}
  at+=count;
 }
}
