#define _POSIX_C_SOURCE 200809L
#include "dwp2_protocol.h"
#include "dwp2_stream.h"
#include "dwp2_pacer.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define CONTROL_CAP 65536u
#ifndef DISC_ROUTE_PROCESS
#define DISC_ROUTE_PROCESS "/system/bin/app_process"
#endif
static const char *route_log;
static pid_t route_pid=-1;
static int route_failed;
static uint64_t route_check_at;
static int udp_fd=-1,control_fd=-1,tap_fd=-1,drop_every;
static int meta_fd=-1;
static struct sockaddr_in audio_target;
static uint64_t sent_packets,retransmitted_packets;
static uint8_t control_data[CONTROL_CAP];
static size_t control_used;
static uint32_t active_stream;
static dwp2_sender *sender;
static const char *dump_path;
static FILE *dump_file;
static uint64_t dump_bytes;
static unsigned pattern_shift;
static uint64_t state_at,state_bytes,meta_retry;
static unsigned link_ready;
static unsigned queued_ms,pace_underflows;
static int pace_ppm;
static uint64_t last_ping,last_pong;
static uint64_t now_us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000000u+(uint64_t)t.tv_nsec/1000u;}
static int route_capture_ready(void){
 if(!route_log)return 1;
 if(route_pid>0){
  uint64_t now=now_us();
  if(now<route_check_at)return 1;
  route_check_at=now+100000u;
  pid_t result;
  do{result=waitpid(route_pid,NULL,WNOHANG);}while(result<0&&errno==EINTR);
  if(result==0)return 1;
  route_pid=-1;
  fprintf(stderr,"audio route helper exited\n");
  return 0;
 }
 pid_t owner=getpid();
 pid_t child=fork();
 if(child<0){perror("audio route fork");return 0;}
 if(child==0){
  /* Also release the AudioRecord if the sender is killed before teardown. */
  if(prctl(PR_SET_PDEATHSIG,SIGKILL,0,0,0)<0||getppid()!=owner)_exit(1);
  int log=open(route_log,O_WRONLY|O_CREAT|O_TRUNC,0600);
  if(log<0||dup2(log,STDOUT_FILENO)<0||dup2(log,STDERR_FILENO)<0)_exit(1);
  if(log>STDERR_FILENO)close(log);
  if(udp_fd>=0)close(udp_fd);
  if(control_fd>=0)close(control_fd);
  if(tap_fd>=0)close(tap_fd);
  if(meta_fd>=0)close(meta_fd);
  execl(DISC_ROUTE_PROCESS,"app_process","/","com.disc.capture.SystemCapture","route",(char *)NULL);
  _exit(1);
 }
 route_pid=child;
 route_check_at=now_us()+100000u;
 fprintf(stderr,"audio route starting pid=%ld\n",(long)child);
 return 1;
}
static void route_capture_stop(void){
 if(route_pid<=0)return;
 kill(route_pid,SIGTERM);
 uint64_t deadline=now_us()+300000u;
 pid_t result;
 do{
  result=waitpid(route_pid,NULL,WNOHANG);
  if(result==0){struct timespec interval={0,10000000};nanosleep(&interval,NULL);}
 }while((result==0||(result<0&&errno==EINTR))&&now_us()<deadline);
 if(result==0||(result<0&&errno==EINTR)){
  kill(route_pid,SIGKILL);
  do{result=waitpid(route_pid,NULL,0);}while(result<0&&errno==EINTR);
 }
 fprintf(stderr,"audio route released pid=%ld\n",(long)route_pid);
 route_pid=-1;
}
static void publish_state(void){
 uint64_t now=now_us();if(state_at&&now-state_at<1000000u)return;
 unsigned kbps=state_at?(unsigned)((dump_bytes-state_bytes)*8000u/(now-state_at)):0;
 FILE *f=fopen("/data/local/tmp/disc-direct/stream.state.new","w");
 if(f){fprintf(f,"transport=dwp2\nlink_ready=%u\nbitrate_kbps=%u\nqueued_ms=%u\npace_ppm=%d\npace_underflows=%u\nupdated_us=%llu\n",link_ready,kbps,queued_ms,pace_ppm,pace_underflows,(unsigned long long)now);fclose(f);rename("/data/local/tmp/disc-direct/stream.state.new","/data/local/tmp/disc-direct/stream.state");}
 state_at=now;state_bytes=dump_bytes;
}
static uint32_t sample(uint32_t i){i^=0xa53c9e17u;i^=i>>16;i*=0x7feb352du;i^=i>>15;i*=0x846ca68bu;return i^(i>>16);}
static int send_all(int fd,const void *data,size_t size){const uint8_t *p=data;while(size){ssize_t n=send(fd,p,size,MSG_NOSIGNAL);if(n<0&&errno==EINTR)continue;if(n<=0)return 0;p+=n;size-=(size_t)n;}return 1;}
static void emit_packet(const uint8_t *packet,size_t size,void *user){
 (void)user;
 static uint32_t counter;
 counter++;
 if(drop_every&&counter%(uint32_t)drop_every==0)return;
 if(sendto(udp_fd,packet,size,0,(void *)&audio_target,sizeof audio_target)<0)perror("udp send");
 if(size>=44){uint32_t flags;memcpy(&flags,packet+44,4);if(flags&DWP2_FLAG_RETRANSMISSION)retransmitted_packets++;}
 sent_packets++;
}
static int send_control(uint16_t type,const uint8_t *payload,uint32_t bytes){
 dwp2_control_header h;dwp2_control_header_init(&h,type,active_stream,0x44575032u,bytes);
 uint8_t packet[2048];size_t size=0;if(bytes>1024)return 0;
 if(dwp2_control_pack(&h,payload,packet,sizeof packet,&size)!=DWP2_OK)return 0;
 return send_all(control_fd,packet,size);
}
static int connect_tcp(const char *ip,uint16_t port);
/* ---- media metadata uplink (control types 32..37, see PROTOCOL.md 4.1) ----
   The app publishes a blob on 127.0.0.1; this side converts it into DWP2 media
   control frames on the same TCP connection that already carries NACKs. */
#define META_HEADER_U32 10u
#define META_COVER_CHUNK 1008u
static uint16_t meta_port;
static uint8_t meta_buf[53248];
static size_t meta_used;
static uint8_t meta_title[193],meta_artist[145],meta_album[193];
static size_t meta_title_len,meta_artist_len,meta_album_len;
static uint8_t meta_cover[49152];
static size_t meta_cover_len;
static uint32_t meta_state=0xffffffffu,meta_cover_tx=0,meta_acked_id=0xffffffffu;
static uint64_t meta_h_title,meta_h_artist,meta_h_album,meta_h_cover;
static uint64_t fnv1a(const uint8_t *p,size_t n){uint64_t h=0xcbf29ce484222325ull;for(size_t i=0;i<n;i++){h^=p[i];h*=0x100000001b3ull;}return h;}
static uint64_t meta_cover_sent;

static void meta_send_cover(void){
 if(!meta_cover_len||!meta_cover_tx)return;
 for(size_t off=0;off<meta_cover_len;off+=META_COVER_CHUNK){
  size_t n=meta_cover_len-off;if(n>META_COVER_CHUNK)n=META_COVER_CHUNK;
  uint8_t payload[16+META_COVER_CHUNK];
  memcpy(payload,&meta_cover_tx,4);
  uint32_t o=(uint32_t)off,t=(uint32_t)meta_cover_len;
  memcpy(payload+4,&o,4);memcpy(payload+8,&t,4);memcpy(payload+12,meta_cover+off,n);
  if(!send_control(DWP2_MEDIA_META_COVER,payload,(uint32_t)(12+n)))return;
 }
 meta_cover_sent=now_us();
}
/* Emit only what actually changed. The app's seq and cover id churn on every
   position update, so deltas are decided from content hashes, never ids. */
 static void meta_apply(const uint8_t *b,size_t size){
 if(size<META_HEADER_U32*4u)return;
 uint32_t h[META_HEADER_U32];memcpy(h,b,sizeof h);
 size_t tl=h[6],al=h[7],ll=h[8],cl=h[9];
 if(META_HEADER_U32*4u+tl+al+ll+cl>size)return;
 if(tl>192||al>144||ll>192||cl>sizeof meta_cover)return;
 const uint8_t *tp=b+META_HEADER_U32*4u,*ap=tp+tl,*lp=ap+al,*cp=lp+ll;
 uint64_t ht=fnv1a(tp,tl),ha=fnv1a(ap,al),hl=fnv1a(lp,ll),hc=cl?fnv1a(cp,cl):0;
 if(tl||meta_h_title){if(tl!=meta_title_len||ht!=meta_h_title){
  memcpy(meta_title,tp,tl);meta_title_len=tl;meta_h_title=ht;
  send_control(DWP2_MEDIA_META_TITLE,tp,(uint32_t)tl);
  fprintf(stderr,"meta title=%.*s\n",(int)tl,(const char *)tp);
 }}
 if(al||meta_h_artist){if(al!=meta_artist_len||ha!=meta_h_artist){
  memcpy(meta_artist,ap,al);meta_artist_len=al;meta_h_artist=ha;send_control(DWP2_MEDIA_META_ARTIST,ap,(uint32_t)al);
 }}
 if(ll||meta_h_album){if(ll!=meta_album_len||hl!=meta_h_album){
  memcpy(meta_album,lp,ll);meta_album_len=ll;meta_h_album=hl;send_control(DWP2_MEDIA_META_ALBUM,lp,(uint32_t)ll);
 }}
 if(cl&&(cl!=meta_cover_len||hc!=meta_h_cover)){
  memcpy(meta_cover,cp,cl);meta_cover_len=cl;meta_h_cover=hc;
  meta_cover_tx++;if(!meta_cover_tx)meta_cover_tx=1;meta_acked_id=0xffffffffu;meta_send_cover();
 }
 uint32_t state=h[2];
 if(state!=meta_state){
  /* 3 == PlaybackState.STATE_PLAYING on the phone side. */
  meta_state=state;
  send_control(state==3?DWP2_MEDIA_PLAY:DWP2_MEDIA_PAUSE,0,0);
  fprintf(stderr,"meta state=%u\n",state);
 }
}
static void meta_poll(void){
 if(!meta_port)return;
 if(meta_fd<0){uint64_t now=now_us();if(now<meta_retry)return;meta_retry=now+1000000u;meta_fd=connect_tcp("127.0.0.1",meta_port);meta_used=0;if(meta_fd<0)return;}
 for(;;){
  ssize_t n=read(meta_fd,meta_buf+meta_used,sizeof meta_buf-meta_used);
  if(n<0&&errno==EINTR)continue;
  if(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK))break;
  if(n<=0){close(meta_fd);meta_fd=-1;return;}
  meta_used+=(size_t)n;
  if(meta_used>=META_HEADER_U32*4u){
   uint32_t h[META_HEADER_U32];memcpy(h,meta_buf,sizeof h);
   size_t need=META_HEADER_U32*4u+(size_t)h[6]+h[7]+h[8]+h[9];
   if(need<=sizeof meta_buf&&meta_used>=need){meta_apply(meta_buf,need);memmove(meta_buf,meta_buf+need,meta_used-need);meta_used-=need;continue;}
  }
  if(meta_used>=sizeof meta_buf){meta_used=0;}
 }
 if(meta_cover_len&&meta_acked_id!=meta_cover_tx&&now_us()-meta_cover_sent>1500000u)meta_send_cover();
}
static int connect_tcp(const char *ip,uint16_t port){
 int fd=socket(AF_INET,SOCK_STREAM,0);if(fd<0)return -1;
 struct sockaddr_in a={.sin_family=AF_INET,.sin_port=htons(port)};
 if(inet_pton(AF_INET,ip,&a.sin_addr)!=1){close(fd);return -1;}
 fcntl(fd,F_SETFL,O_NONBLOCK);
 if(connect(fd,(void *)&a,sizeof a)){
  if(errno!=EINPROGRESS){close(fd);return -1;}
  fd_set ready;FD_ZERO(&ready);FD_SET(fd,&ready);struct timeval timeout={1,0};int error=0;socklen_t len=sizeof error;
  if(select(fd+1,0,&ready,0,&timeout)<=0||getsockopt(fd,SOL_SOCKET,SO_ERROR,&error,&len)||error){close(fd);return -1;}
 }int yes=1;setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&yes,sizeof yes);return fd;
}
static int send_offer(uint32_t rate){
 dwp2_offer offer={rate,2,32,dwp2_frames_per_packet(rate,2)};uint8_t packet[128];size_t size=0;
 if(dwp2_control_pack_offer(active_stream,0x44575032u,&offer,packet,sizeof packet,&size)!=DWP2_OK)return 0;
 if(!send_all(control_fd,packet,size))return 0;
 if(!send_control(DWP2_CONTROL_START,0,0))return 0;
 fprintf(stderr,"offer stream=%u rate=%u channels=2 bits=32 frames=%u\n",active_stream,rate,offer.frames_per_packet);return 1;
}
static void read_control(void){
 uint8_t buffer[8192];
 for(;;){ssize_t n=recv(control_fd,buffer,sizeof buffer,0);if(n<0&&errno==EINTR)continue;if(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK))return;if(n<=0){close(control_fd);control_fd=-1;return;}
  if(control_used+(size_t)n>CONTROL_CAP)return;memcpy(control_data+control_used,buffer,(size_t)n);control_used+=(size_t)n;
 }
}
static uint32_t read_le32(const uint8_t *p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static void process_control(void){
 size_t used=0;
 while(control_used-used>=DWP2_CONTROL_HEADER_BYTES){
  uint32_t magic=read_le32(control_data+used),payload_bytes=read_le32(control_data+used+20);
  if(magic!=DWP2_MAGIC||payload_bytes>CONTROL_CAP)return;
  size_t total=DWP2_CONTROL_HEADER_BYTES+payload_bytes;if(control_used-used<total)break;
  dwp2_control_header h;const uint8_t *payload=0;
  if(dwp2_control_parse(control_data+used,total,&h,&payload)!=DWP2_OK)return;
  if(h.type==DWP2_CONTROL_NACK&&h.payload_bytes==8){dwp2_nack n;if(dwp2_control_parse_nack(payload,8,&n)==DWP2_OK){size_t emitted=0;dwp2_sender_retransmit(sender,n.first_seq,n.last_seq,emit_packet,0,&emitted);}}
  else if(h.type==DWP2_MEDIA_COVER_ACK&&h.payload_bytes==4){uint32_t id;memcpy(&id,payload,4);meta_acked_id=id;fprintf(stderr,"meta cover ack=%u\n",id);}
  else if(h.type==DWP2_CONTROL_PONG){link_ready=1;last_pong=now_us();}
  used+=total;
 }
 if(used){memmove(control_data,control_data+used,control_used-used);control_used-=used;}
}
static void heartbeat(void){
 uint64_t now=now_us();if(control_fd<0)return;
 if(now-last_ping>=1000000u){last_ping=now;if(!send_control(DWP2_CONTROL_PING,0,0)){close(control_fd);control_fd=-1;return;}}
 if(now-last_pong>5000000u){close(control_fd);control_fd=-1;link_ready=0;}
}
static int service_tap_control(void){
 if(control_fd<0)return 0;
 read_control();
 if(control_fd>=0)process_control();
 heartbeat();
 if(control_fd<0)return 0;
 if(link_ready&&!route_capture_ready()){route_failed=1;return 0;}
 return 1;
}
static void sleep_until(uint64_t deadline){
 for(;;){uint64_t now=now_us();if(now>=deadline)break;struct timespec t={(time_t)((deadline-now)/1000000u),(long)((deadline-now)%1000000u)*1000};if(nanosleep(&t,0)&&errno!=EINTR)break;if(control_fd>=0){read_control();process_control();}}
}
/* Keep serving NACKs without sending new PCM, so the tail of a finished
    generation can still be repaired before the next format is announced. */
static void drain_control(uint32_t usec){
 uint64_t until=now_us()+usec;
 while(control_fd>=0&&now_us()<until){
  read_control();
  if(control_fd>=0)process_control();
  struct timeval tv={0,2000};select(0,0,0,0,&tv);
 }
}
static int run_pattern(uint32_t rate,uint32_t seconds,int mark_end){
 uint32_t frames_per_block=rate/400; if(!frames_per_block)frames_per_block=1;
 uint32_t blocks=seconds*400;
 uint32_t *block=malloc((size_t)frames_per_block*2*4);if(!block)return 0;
 uint64_t next=now_us();
 for(uint32_t b=0;!seconds||b<blocks;b++){
  for(uint32_t i=0;i<frames_per_block;i++){uint32_t index=b*frames_per_block+i;block[i*2]=(uint32_t)((int32_t)sample(index)>>pattern_shift);block[i*2+1]=(uint32_t)((int32_t)sample(index+0x9e3779b9u)>>pattern_shift);}
  if(dump_file){size_t bytes=(size_t)frames_per_block*8u;if(fwrite(block,1,bytes,dump_file)!=bytes){free(block);return 0;}dump_bytes+=bytes;}
  int rc;
  if(mark_end&&seconds&&b+1==blocks)rc=dwp2_sender_write_ex(sender,(const uint8_t *)block,frames_per_block,now_us(),DWP2_FLAG_END,emit_packet,0);
  else rc=dwp2_sender_write(sender,(const uint8_t *)block,frames_per_block,now_us(),emit_packet,0);
  if(rc!=DWP2_OK){free(block);return 0;}
  next+=(uint64_t)frames_per_block*1000000u/rate;sleep_until(next);if(control_fd<0){free(block);return 0;}
 }
 free(block);return 1;
}
/* tap-source drops each client when the media generation or rate changes, so a
   long --tap run has to reconnect and announce a fresh OFFER instead of ending. */
static int tap_open(uint32_t *rate,uint32_t *generation){
 tap_fd=connect_tcp("127.0.0.1",39485);if(tap_fd<0)return 0;
 int receive_bytes=32768;setsockopt(tap_fd,SOL_SOCKET,SO_RCVBUF,&receive_bytes,sizeof receive_bytes);
 uint8_t greeting[24];size_t got=0;uint64_t until=now_us()+2000000u;
 while(got<sizeof greeting){
  ssize_t n=read(tap_fd,greeting+got,sizeof greeting-got);
  if(n<0&&errno==EINTR)continue;
  if(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK)){
   if(!service_tap_control()){close(tap_fd);tap_fd=-1;return 0;}
   if(now_us()>=until){fprintf(stderr,"tap greeting timeout\n");close(tap_fd);tap_fd=-1;return 0;}
   struct timeval tv={0,2000};select(0,0,0,0,&tv);continue;
  }
  if(n<=0)break;
  got+=(size_t)n;
 }
 if(got!=sizeof greeting){close(tap_fd);tap_fd=-1;return 0;}
 uint32_t wav,bits,channels;memcpy(rate,greeting+4,4);memcpy(&wav,greeting+8,4);memcpy(&bits,greeting+12,4);memcpy(&channels,greeting+16,4);memcpy(generation,greeting+20,4);
 (void)wav;
 if(*rate<8000||*rate>768000||bits!=32||channels!=2){
  fprintf(stderr,"unsupported tap format rate=%u bits=%u channels=%u\n",*rate,bits,channels);
  close(tap_fd);tap_fd=-1;return -1;
 }
 return 1;
}
static int run_tap(uint32_t seconds){
 uint64_t deadline=seconds?now_us()+(uint64_t)seconds*1000000u:0;
 unsigned sessions=0;
 for(;;){
  if(deadline&&now_us()>=deadline)return 1;
  if(!service_tap_control())return 0;
  meta_poll();publish_state();
  uint32_t rate,generation;
  int opened=tap_open(&rate,&generation);
  if(opened<0)return 0;
  if(!opened){
   struct timeval tv={0,250000};select(0,0,0,0,&tv);continue;
  }
  sessions++;
  dwp2_sender_destroy(sender);active_stream++;
  dwp2_sender_config cfg={active_stream,rate,2,0,1,0};
  sender=dwp2_sender_create(&cfg);
  if(!sender)return 0;
  if(!send_offer(rate))return 0;
  fprintf(stderr,"tap session=%u stream=%u rate=%u generation=%u\n",sessions,active_stream,rate,generation);
  /* Decouple ~20 ms capture batches from radio packet timing. This bounded
   * queue starts at 40 ms and is consumed by one continuous sample clock. */
  uint32_t fpp=dwp2_frames_per_packet(rate,2);
  static uint8_t queued_pcm[2u*1024u*1024u];
  dwp2_pcm_queue queue={queued_pcm,(size_t)rate*2u,0,0}; /* max 250 ms */
  dwp2_pacer pace={.rate=rate};
  uint32_t start_frames=(rate*40u+999u)/1000u;
  uint8_t pcm[DWP2_MAX_PAYLOAD_BYTES];
  int eof=0;
  uint64_t service_at=0;
  queued_ms=0;pace_ppm=0;
  for(;;){
   if(deadline&&now_us()>=deadline)return 1;
   if(!service_tap_control())return 0;
   uint64_t now=now_us();
   if(now>=service_at){meta_poll();publish_state();service_at=now_us()+100000u;}
   /* Drain a bounded amount each turn, keeping control and packet deadlines
    * responsive even when the source has a large backlog. */
   size_t read_budget=65536u;
   while(!eof&&read_budget&&queue.used<queue.capacity){
    uint8_t *dst;size_t room=dwp2_queue_write_span(&queue,&dst);
    if(room>read_budget)room=read_budget;
    ssize_t n=read(tap_fd,dst,room);
    if(n<0&&errno==EINTR)continue;
    if(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK))break;
    if(n<=0){eof=1;break;}
    queue.used+=(size_t)n;read_budget-=(size_t)n;
   }
   now=now_us();
   uint32_t frames=(uint32_t)(queue.used/8u);
   if(pace.running&&now>=dwp2_pacer_due(&pace)&&frames<fpp&&!eof){
    pace.running=0;pace.underflows++;pace_underflows++;
   }
   if(!pace.running&&(frames>=start_frames||(eof&&frames)))dwp2_pacer_start(&pace,now);
   dwp2_pacer_observe(&pace,queue.used,now);
   queued_ms=(unsigned)((uint64_t)frames*1000u/rate);pace_ppm=pace.ppm;
   if(pace.running&&frames&&now>=dwp2_pacer_due(&pace)){
    uint32_t take=frames>fpp?fpp:frames;
    dwp2_queue_take(&queue,pcm,(size_t)take*8u);
    if(dump_file&&fwrite(pcm,8,take,dump_file)!=take){perror("dump write");return 0;}
    if(dwp2_sender_write(sender,pcm,take,now,emit_packet,0)!=DWP2_OK)return 0;
    dump_bytes+=(uint64_t)take*8u;
    dwp2_pacer_advance(&pace,take,take*8u+DWP2_AUDIO_HEADER_BYTES,now_us());
    continue;
   }
   if(eof&&frames==0){
    if(queue.used){fprintf(stderr,"tap ended with a truncated S32 stereo frame\n");return 0;}
    break;
   }
   uint64_t wait_us=10000u;
   if(pace.running){uint64_t due=dwp2_pacer_due(&pace);wait_us=due>now?due-now:0;if(wait_us>10000u)wait_us=10000u;}
   fd_set readable;FD_ZERO(&readable);int highest=-1;
   if(!eof&&queue.used<queue.capacity){FD_SET(tap_fd,&readable);highest=tap_fd;}
   if(control_fd>=0){FD_SET(control_fd,&readable);if(control_fd>highest)highest=control_fd;}
   struct timeval tv={(time_t)(wait_us/1000000u),(suseconds_t)(wait_us%1000000u)};
   if(select(highest+1,&readable,0,0,&tv)<0&&errno!=EINTR)return 0;
  }
  /* Keep servicing NACKs for this generation's tail before announcing the next. */
  drain_control(300000);
  close(tap_fd);tap_fd=-1;
  fprintf(stderr,"tap session=%u ended bytes=%llu\n",sessions,(unsigned long long)dump_bytes);
 }
}
int main(int argc,char **argv){
 if(argc<2){fprintf(stderr,"usage: dwp2-phone <disc_ip> [--rate N] [--seconds N] [--drop-every N] [--tap] [--meta PORT] [--dump-raw PATH]\n");return 2;}
 const char *ip=argv[1];uint32_t rate=192000,seconds=15;int tap=0,sequence=0;
 for(int i=2;i<argc;i++){
  if(!strcmp(argv[i],"--rate")&&i+1<argc)rate=(uint32_t)atoi(argv[++i]);
  else if(!strcmp(argv[i],"--seconds")&&i+1<argc)seconds=(uint32_t)atoi(argv[++i]);
  else if(!strcmp(argv[i],"--drop-every")&&i+1<argc)drop_every=atoi(argv[++i]);
  else if(!strcmp(argv[i],"--dump-raw")&&i+1<argc)dump_path=argv[++i];
  else if(!strcmp(argv[i],"--tap"))tap=1;
  else if(!strcmp(argv[i],"--route-log")&&i+1<argc)route_log=argv[++i];
  else if(!strcmp(argv[i],"--meta")&&i+1<argc)meta_port=(uint16_t)atoi(argv[++i]);
  else if(!strcmp(argv[i],"--sequence"))sequence=1;
  else if(!strcmp(argv[i],"--quiet-pattern"))pattern_shift=8;
 }
 if(route_log&&(!tap||sequence))return 2;
 if(dump_path){dump_file=fopen(dump_path,"wb");if(!dump_file){perror("dump open");return 2;}}
 if(rate<8000||rate>768000){fprintf(stderr,"invalid rate\n");return 2;}
 udp_fd=socket(AF_INET,SOCK_DGRAM,0);if(udp_fd<0){perror("udp socket");return 3;}
 /* Private one-hop audio link: request voice access-category treatment,
  * rather than sharing the radio's best-effort aggregation queue. */
 int audio_tos=0xc0,audio_priority=6;
 if(setsockopt(udp_fd,IPPROTO_IP,IP_TOS,&audio_tos,sizeof audio_tos))perror("audio IP_TOS");
 if(setsockopt(udp_fd,SOL_SOCKET,SO_PRIORITY,&audio_priority,sizeof audio_priority))perror("audio SO_PRIORITY");
 fprintf(stderr,"audio qos tos=%d priority=%d\n",audio_tos,audio_priority);
 audio_target=(struct sockaddr_in){.sin_family=AF_INET,.sin_port=htons(DWP2_AUDIO_PORT)};if(inet_pton(AF_INET,ip,&audio_target.sin_addr)!=1)return 2;
reconnect:
 link_ready=0;control_used=0;state_at=0;publish_state();
 control_fd=connect_tcp(ip,DWP2_CONTROL_PORT);if(control_fd<0){if(tap&&!seconds){struct timespec t={0,500000000};nanosleep(&t,0);goto reconnect;}return 4;}
 setsockopt(control_fd,IPPROTO_IP,IP_TOS,&audio_tos,sizeof audio_tos);
 setsockopt(control_fd,SOL_SOCKET,SO_PRIORITY,&audio_priority,sizeof audio_priority);
 active_stream=(uint32_t)(now_us()&0x7fffffffu);if(!active_stream)active_stream=1;
 dwp2_sender_config cfg={active_stream,rate,2,0,1,0};sender=dwp2_sender_create(&cfg);if(!sender)return 5;
 int ok=0;last_ping=0;last_pong=now_us();
 if(!send_control(DWP2_CONTROL_HELLO,0,0))goto session_done;
 if(sequence){
  static const uint32_t rates[]={44100,48000,192000};
  ok=1;
  for(unsigned i=0;i<3&&ok;i++){
   if(i)active_stream++;
   dwp2_sender_destroy(sender);dwp2_sender_config next={active_stream,rates[i],2,0,1,0};sender=dwp2_sender_create(&next);if(!sender)return 7;if(!send_offer(rates[i]))return 8;
   ok=run_pattern(rates[i],seconds,1);
   /* Do not drop the old stream while its last gap can still be repaired. */
   if(ok&&i+1<3)drain_control(300000);
  }
 }else if(tap){
  /* The tap path announces the real rate/generation it actually captured;
     offering the default --rate here would create an empty extra generation. */
  ok=run_tap(seconds);
 }else{
  if(!send_offer(rate))return 6;
  ok=run_pattern(rate,seconds,1);
 }
 /* Let the final NACK/retransmission window drain before closing the stream. */
session_done:
 route_capture_stop();
 if(control_fd>=0)drain_control(300000);
 send_control(DWP2_CONTROL_STOP,0,0);
 if(dump_file){fflush(dump_file);fclose(dump_file);dump_file=0;}
 fprintf(stderr,"result=%d sent=%llu retransmitted=%llu dump_bytes=%llu\n",ok,(unsigned long long)sent_packets,(unsigned long long)retransmitted_packets,(unsigned long long)dump_bytes);
 if(control_fd>=0)close(control_fd);control_fd=-1;if(tap_fd>=0)close(tap_fd);tap_fd=-1;dwp2_sender_destroy(sender);sender=0;
 if(tap&&!seconds&&!route_failed){meta_h_title=meta_h_artist=meta_h_album=meta_h_cover=~(uint64_t)0;meta_state=0xffffffffu;struct timespec t={0,500000000};nanosleep(&t,0);goto reconnect;}
 close(udp_fd);return ok?0:7;
}
