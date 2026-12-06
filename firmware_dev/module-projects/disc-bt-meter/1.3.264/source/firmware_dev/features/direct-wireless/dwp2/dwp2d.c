#define _POSIX_C_SOURCE 200809L
#include "dwp2_protocol.h"
#include "dwp2_stream.h"
#include "dwp2_pcm_ring.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>

#define CONTROL_CAP 65536u
static FILE *out;
static int output_opened;
static const char *output_path;
static dwp2_receiver *receiver;
static int control_fd=-1;
static uint8_t control_data[CONTROL_CAP];
static size_t control_used;
static uint32_t active_stream;
static dwp2_offer active_offer;
static uint64_t emitted_frames;
static int stop_requested;
static Dwp2PcmRing *native_ring;
static int native_output;
static volatile sig_atomic_t exiting;
static void terminate_session(int sig){(void)sig;exiting=1;}
static uint64_t now_us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000000u+(uint64_t)t.tv_nsec/1000u;}
static void ring_lock(void){while(!dwp2_pcm_trylock(native_ring)){struct timespec t={0,1000000};nanosleep(&t,0);}}
static int ring_open(void){
 const char *tmp=DWP2_PCM_PATH ".new";
 int fd=open(tmp,O_RDWR|O_CREAT|O_TRUNC,0600);if(fd<0)return 0;
 if(ftruncate(fd,sizeof(Dwp2PcmRing))){close(fd);return 0;}
 void *p=mmap(0,sizeof(Dwp2PcmRing),PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);close(fd);if(p==MAP_FAILED)return 0;
 native_ring=p;memset(native_ring,0,sizeof *native_ring);
 native_ring->magic=DWP2_PCM_MAGIC;native_ring->abi=DWP2_PCM_ABI;native_ring->epoch=(unsigned)now_us()^(unsigned)getpid();
 native_ring->producer_pid=(unsigned)getpid();native_ring->heartbeat=(unsigned)(now_us()/1000000u);
 if(rename(tmp,DWP2_PCM_PATH)){munmap(native_ring,sizeof *native_ring);native_ring=0;return 0;}return 1;
}
static void ring_end(void){if(native_ring){ring_lock();native_ring->active=0;dwp2_pcm_unlock(native_ring);}}
static int send_all(int fd,const void *data,size_t size){const uint8_t *p=data;while(size){ssize_t n=send(fd,p,size,MSG_NOSIGNAL);if(n<0&&errno==EINTR)continue;if(n<=0)return 0;p+=n;size-=(size_t)n;}return 1;}
static int send_control(uint16_t type,uint32_t stream,const uint8_t *payload,uint32_t bytes){
 dwp2_control_header h;dwp2_control_header_init(&h,type,stream,0x44575032u,bytes);
 uint8_t packet[2048];size_t size=0;if(bytes>1024)return 0;
 if(dwp2_control_pack(&h,payload,packet,sizeof packet,&size)!=DWP2_OK)return 0;
 return send_all(control_fd,packet,size);
}
static void on_pcm(const uint8_t *pcm,uint32_t bytes,const dwp2_audio_header *h,void *user){
 (void)user;
 if(native_ring){
  ring_lock();unsigned w=native_ring->written,used=w-native_ring->consumed;
  if(native_ring->active&&!native_ring->fault&&bytes<=DWP2_PCM_CAPACITY-used){
   unsigned pos=w&(DWP2_PCM_CAPACITY-1u),first=bytes;if(first>DWP2_PCM_CAPACITY-pos)first=DWP2_PCM_CAPACITY-pos;
   memcpy(native_ring->pcm+pos,pcm,first);if(first<bytes)memcpy(native_ring->pcm,pcm+first,bytes-first);
   native_ring->written=w+bytes;native_ring->blocks++;
   native_ring->last_pcm_ms=(unsigned)(now_us()/1000u);
  }else if(!native_ring->fault){
   native_ring->fault=1;native_ring->overflows++;
   fprintf(stderr,"PCM overflow: used=%u incoming=%u consumer=%u; reconnecting stream\n",used,bytes,native_ring->consumer_pid);
  }
  dwp2_pcm_unlock(native_ring);
 }
 if(out)fwrite(pcm,1,bytes,out);
 emitted_frames+=h->frames;
}
static void on_nack(uint32_t first,uint32_t last,void *user){
 (void)user;
 if(control_fd<0)return;
 uint8_t packet[64];size_t size=0;
 if(dwp2_control_pack_nack(active_stream,0x44575032u,first,last,packet,sizeof packet,&size)==DWP2_OK)send_all(control_fd,packet,size);
}
static void on_event(dwp2_receiver_event_type type,dwp2_receiver_state state,const dwp2_audio_header *h,void *user){
 (void)h;(void)user;
 /* END closes one stream, not the session: the sender may announce the next
    format right after. Only an explicit control STOP ends the process. */
 if(type==DWP2_EVENT_END&&native_ring){
  ring_lock();native_ring->ended=1;dwp2_pcm_unlock(native_ring);
 }
 fprintf(stderr,"event=%u state=%u\n",(unsigned)type,(unsigned)state);
}
static int begin_offer(const dwp2_offer *offer){
 if(!dwp2_offer_is_valid(offer))return 0;
 if(receiver){
  dwp2_receiver_stats old={0};
  dwp2_receiver_get_stats(receiver,&old);
  fprintf(stderr,"switch: prev_stream=%u prev_frames=%llu pending_packets=%llu pending_frames=%llu\n",
   active_stream,(unsigned long long)old.frames_emitted,
   (unsigned long long)old.current_buffered_packets,
   (unsigned long long)old.current_buffered_frames);
  dwp2_receiver_destroy(receiver);
 }
 dwp2_receiver_config config={0};config.stream_id=active_stream;config.start_seq=1;config.start_sample_index=0;
 receiver=dwp2_receiver_create(&config);if(!receiver)return 0;
 active_offer=*offer;emitted_frames=0;stop_requested=0;
 if(native_ring){
  ring_lock();native_ring->active=0;native_ring->generation++;if(!native_ring->generation)native_ring->generation=1;
  native_ring->stream_id=active_stream;native_ring->rate=offer->sample_rate;native_ring->bits=32;native_ring->channels=offer->channels;
  native_ring->written=0;native_ring->consumed=0;native_ring->paused=0;native_ring->fault=0;
  native_ring->blocks=0;native_ring->overflows=0;native_ring->underruns=0;
  native_ring->last_pcm_ms=0;native_ring->ended=0;native_ring->active=1;
  dwp2_pcm_unlock(native_ring);
 }
 if(out)fclose(out);
 out=output_path?fopen(output_path,output_opened?"ab":"wb"):NULL;output_opened=1;
 return native_output||out!=NULL;
}
static uint8_t cover_buf[49152];
static uint32_t cover_id,cover_total,cover_have;
/* Media extension frames (PROTOCOL.md 4.1). Nothing here touches the PCM path. */
static void media_cover(const uint8_t *payload,uint32_t bytes){
 if(bytes<12)return;
 uint32_t id,offset,total;
 memcpy(&id,payload,4);memcpy(&offset,payload+4,4);memcpy(&total,payload+8,4);
 if(total>sizeof cover_buf)return;
 if(id!=cover_id||total!=cover_total){cover_id=id;cover_total=total;cover_have=0;memset(cover_buf,0,sizeof cover_buf);}
 if((uint64_t)offset+(bytes-12u)>total)return;
 memcpy(cover_buf+offset,payload+12,bytes-12u);cover_have+=bytes-12u;
 if(cover_have>=total){
  FILE *f=fopen("/tmp/dwp2-cover.bin","wb");
  if(f){fwrite(cover_buf,1,total,f);fclose(f);}
  fprintf(stderr,"media cover id=%u bytes=%u\n",id,total);
  uint8_t ack[4];memcpy(ack,&id,4);
  send_control(DWP2_MEDIA_COVER_ACK,active_stream,ack,4);
  cover_id=cover_total=cover_have=0;
 }
}
static int handle_control(const uint8_t *packet,size_t size){
 dwp2_control_header h;const uint8_t *payload=0;
 int parse_result=dwp2_control_parse(packet,size,&h,&payload);
 if(parse_result!=DWP2_OK)return 0;
 switch(h.type){
  case DWP2_CONTROL_HELLO:return send_control(DWP2_CONTROL_PONG,h.stream_id,0,0);
  case DWP2_CONTROL_OFFER:{dwp2_offer offer;if(h.payload_bytes!=16||dwp2_control_parse_offer(payload,h.payload_bytes,&offer)!=DWP2_OK)return 0;active_stream=h.stream_id;return begin_offer(&offer);}
  case DWP2_CONTROL_START:return 1;
  case DWP2_CONTROL_STOP:stop_requested=1;return 1;
  case DWP2_CONTROL_PING:return send_control(DWP2_CONTROL_PONG,h.stream_id,payload,h.payload_bytes);
  case DWP2_CONTROL_PAUSE:case DWP2_CONTROL_RESUME:if(native_ring)native_ring->paused=h.type==DWP2_CONTROL_PAUSE;return 1;
  case DWP2_CONTROL_END:return 1;
  case DWP2_MEDIA_META_TITLE:
  case DWP2_MEDIA_META_ARTIST:
  case DWP2_MEDIA_META_ALBUM:
   fprintf(stderr,"media type=%u \"%.*s\"\n",(unsigned)h.type,(int)h.payload_bytes,payload?(const char *)payload:"");
   return 1;
  case DWP2_MEDIA_META_COVER:media_cover(payload,h.payload_bytes);return 1;
  case DWP2_MEDIA_PLAY:fprintf(stderr,"media play\n");return 1;
  case DWP2_MEDIA_PAUSE:fprintf(stderr,"media pause\n");return 1;
  default:return 1;
 }
}
static void read_control(void){
 uint8_t buffer[8192];
 for(;;){ssize_t n=recv(control_fd,buffer,sizeof buffer,0);if(n<0&&errno==EINTR)continue;
  if(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK))return;
  if(n<=0){close(control_fd);control_fd=-1;stop_requested=1;return;}
  if(control_used+(size_t)n>CONTROL_CAP){stop_requested=1;return;}
  memcpy(control_data+control_used,buffer,(size_t)n);control_used+=(size_t)n;
 }
}
static uint32_t read_le32(const uint8_t *p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
 static void process_control(void){
 size_t used=0;
 while(control_used-used>=DWP2_CONTROL_HEADER_BYTES){
  uint32_t magic=read_le32(control_data+used),payload_bytes=read_le32(control_data+used+20);
  if(magic!=DWP2_MAGIC){stop_requested=1;break;}
  if(payload_bytes>CONTROL_CAP||control_used-used<DWP2_CONTROL_HEADER_BYTES+payload_bytes)break;
  if(!handle_control(control_data+used,DWP2_CONTROL_HEADER_BYTES+payload_bytes)){stop_requested=1;break;}
  used+=DWP2_CONTROL_HEADER_BYTES+payload_bytes;
 }
 if(used){memmove(control_data,control_data+used,control_used-used);control_used-=used;}
}
static void print_stats(void){
 dwp2_receiver_stats s={0};if(receiver)dwp2_receiver_get_stats(receiver,&s);
 FILE *report=native_output?fopen("/tmp/disc-runtime/dwp2.state","w"):stdout;if(!report)return;
 fprintf(report,"{\"stream\":%u,\"rate\":%u,\"channels\":%u,\"state\":%u,\"frames\":%llu,\"accepted\":%llu,\"buffered\":%llu,\"emitted\":%llu,\"duplicates\":%llu,\"crc_errors\":%llu,\"gap_timeouts\":%llu,\"nacks\":%llu,\"current_buffer_ms\":%.3f}\n",
  active_stream,active_offer.sample_rate,active_offer.channels,receiver?dwp2_receiver_get_state(receiver):0,
  (unsigned long long)emitted_frames,(unsigned long long)s.packets_accepted,(unsigned long long)s.packets_buffered,
  (unsigned long long)s.packets_emitted,(unsigned long long)s.duplicates,(unsigned long long)s.crc_errors,
  (unsigned long long)s.gap_timeouts,(unsigned long long)s.nacks_generated,
  active_offer.sample_rate?(double)s.current_buffered_frames*1000.0/active_offer.sample_rate:0.0);
 if(native_output)fclose(report);else fflush(stdout);
}
int main(int argc,char **argv){
 if(argc<3){fprintf(stderr,"usage: dwp2d <bind_ip> <seconds> [output.pcm | --native [dump.pcm]]\n");return 2;}
 const char *ip=argv[1];int seconds=atoi(argv[2]);native_output=argc>3&&!strcmp(argv[3],"--native");
 output_path=native_output?(argc>4?argv[4]:NULL):(argc>3?argv[3]:"/tmp/dwp2-output.pcm");
 int udp=socket(AF_INET,SOCK_DGRAM,0),listener=socket(AF_INET,SOCK_STREAM,0);
 if(udp<0||listener<0){perror("socket");return 3;}
 /* Reserve burst capacity in this socket only. A-MPDU delivery and normal
  * scheduler delays must not turn into local packet loss and a NACK stall. */
 int receive_bytes=2*1024*1024;
#ifdef SO_RCVBUFFORCE
 if(setsockopt(udp,SOL_SOCKET,SO_RCVBUFFORCE,&receive_bytes,sizeof receive_bytes))
#endif
  setsockopt(udp,SOL_SOCKET,SO_RCVBUF,&receive_bytes,sizeof receive_bytes);
 if(native_output)setpriority(PRIO_PROCESS,0,-4);
 int yes=1;setsockopt(listener,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof yes);
 struct sockaddr_in a={.sin_family=AF_INET,.sin_port=htons(DWP2_AUDIO_PORT)};if(inet_pton(AF_INET,ip,&a.sin_addr)!=1)return 2;
 if(bind(udp,(void *)&a,sizeof a)){perror("udp bind");return 4;}
 a.sin_port=htons(DWP2_CONTROL_PORT);if(bind(listener,(void *)&a,sizeof a)||listen(listener,1)){perror("control bind");return 4;}
 fcntl(udp,F_SETFL,O_NONBLOCK);fcntl(listener,F_SETFL,O_NONBLOCK);
 if(native_output&&!ring_open()){perror("PCM ring");return 5;}
 signal(SIGTERM,terminate_session);signal(SIGINT,terminate_session);
 fprintf(stderr,"ready udp=%s:%u tcp=%s:%u\n",ip,DWP2_AUDIO_PORT,ip,DWP2_CONTROL_PORT);
 socklen_t receive_len=sizeof receive_bytes;getsockopt(udp,SOL_SOCKET,SO_RCVBUF,&receive_bytes,&receive_len);fprintf(stderr,"udp_receive_bytes=%d nice=%d\n",receive_bytes,getpriority(PRIO_PROCESS,0));
 uint64_t started=now_us(),last_stats=started;
 while(!exiting){
  /* A failed PCM generation cannot accept any more lossless audio. End the
   * control session so the existing phone reconnect path offers a fresh
   * generation, rather than leaving both ends connected but silent forever. */
  if(receiver&&native_ring&&native_ring->fault&&control_fd>=0)stop_requested=1;
  if(stop_requested){
   if(!native_output)break;ring_end();if(receiver){dwp2_receiver_destroy(receiver);receiver=NULL;}
   if(control_fd>=0)close(control_fd);control_fd=-1;control_used=0;stop_requested=0;
  }
  if(seconds&&now_us()-started>(uint64_t)seconds*1000000u)break;
  fd_set readfds;FD_ZERO(&readfds);FD_SET(udp,&readfds);FD_SET(listener,&readfds);int maxfd=listener>udp?listener:udp;
  if(control_fd>=0){FD_SET(control_fd,&readfds);if(control_fd>maxfd)maxfd=control_fd;}
  struct timeval timeout={0,1000};
  int rc=select(maxfd+1,&readfds,0,0,&timeout);if(rc<0&&errno==EINTR)continue;if(rc<0){perror("select");break;}
  if(FD_ISSET(listener,&readfds)){int fd=accept(listener,0,0);if(fd>=0){if(control_fd>=0)close(control_fd);ring_end();if(receiver){dwp2_receiver_destroy(receiver);receiver=NULL;}control_fd=fd;fcntl(control_fd,F_SETFL,O_NONBLOCK);setsockopt(control_fd,IPPROTO_TCP,TCP_NODELAY,&yes,sizeof yes);control_used=0;fprintf(stderr,"control connected\n");}}
  if(control_fd>=0&&FD_ISSET(control_fd,&readfds)){read_control();if(control_fd>=0)process_control();}
  for(;;){uint8_t packet[DWP2_MAX_AUDIO_PACKET_BYTES];ssize_t n=recv(udp,packet,sizeof packet,0);if(n<0&&errno==EINTR)continue;if(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK))break;if(n<=0)break;if(receiver){dwp2_receiver_callbacks cb={on_pcm,on_nack,on_event,0};dwp2_receiver_push(receiver,packet,(size_t)n,now_us(),&cb);}if(native_ring&&native_ring->fault)break;}
  if(receiver){dwp2_receiver_callbacks cb={on_pcm,on_nack,on_event,0};dwp2_receiver_poll(receiver,now_us(),&cb);}
  if(now_us()-last_stats>=1000000u){print_stats();last_stats=now_us();if(native_ring)native_ring->heartbeat=(unsigned)(last_stats/1000000u);}
 }
 ring_end();print_stats();if(receiver)dwp2_receiver_destroy(receiver);if(out)fclose(out);if(control_fd>=0)close(control_fd);close(listener);close(udp);return 0;
}
#ifdef __mips__
__asm__(".text\n.set noreorder\n.globl _start\n_start:\nmove $t0,$sp\nlw $a0,0($t0)\naddiu $a1,$t0,4\naddiu $sp,$sp,-32\njal main\nnop\nmove $a0,$v0\nli $v0,4001\nsyscall\n");
#endif
