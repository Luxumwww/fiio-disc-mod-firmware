#define _GNU_SOURCE
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

/* Root-side bounded receiver. Never stores audio on disk. */
enum {MAGIC=0x33545044, RING=4194304};
typedef struct {uint32_t magic,id,rate,format,channels,frames,seq,uid,gl,gr,hash,frame_size;} Packet;
typedef struct {uint32_t magic,rate,wav,bits,channels,generation;} Greeting;
static unsigned char ring_data[RING];
static uint64_t written,received,drops,corrupt;
static uint32_t rate=48000,wav=3,source_format=5,generation=1,source_uid,source_id;
static unsigned clients;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed=PTHREAD_COND_INITIALIZER;
static volatile sig_atomic_t running=1;
static struct timespec last_packet;
static uint32_t checksum(const unsigned char *p,size_t n){uint32_t h=2166136261u;while(n--)h=(h^*p++)*16777619u;return h;}
static float fp(uint32_t v){float f;memcpy(&f,&v,4);return f;}
static int sendall(int s,const void *p,size_t n){const char *b=p;while(n){ssize_t k=send(s,b,n,MSG_NOSIGNAL);if(k<0&&errno==EINTR)continue;if(k<=0)return 0;b+=k;n-=k;}return 1;}
static void state(void){
 FILE *f=fopen("/data/local/tmp/disc-direct/tap.state.new","w");if(!f)return;
 fprintf(f,"source=tap\nrate=%u\nbits=32\nfloat=%u\nsource_format=%u\nchannels=2\nuid=%u\ngeneration=%u\npackets=%llu\ndrops=%llu\ncorrupt=%llu\nclients=%u\n",rate,wav==3,source_format,source_uid,generation,(unsigned long long)received,(unsigned long long)drops,(unsigned long long)corrupt,clients);
 fclose(f);rename("/data/local/tmp/disc-direct/tap.state.new","/data/local/tmp/disc-direct/tap.state");
}
static void *receive_audio(void *unused){
 (void)unused;
 /* Give only our abstract IPC endpoint the audio service's socket label.
  * No permissive mode or global SELinux policy change is required. */
 int label=open("/proc/thread-self/attr/sockcreate",O_WRONLY);
 if(label>=0){const char context[]="u:r:audioserver:s0";if(write(label,context,sizeof(context)-1)<0)perror("tap IPC label");close(label);}
 int s=socket(AF_UNIX,SOCK_DGRAM,0);
 label=open("/proc/thread-self/attr/sockcreate",O_WRONLY);if(label>=0){if(write(label,"",0)<0)perror("reset IPC label");close(label);}
 if(s<0)return 0;
 int size=4194304;setsockopt(s,SOL_SOCKET,SO_RCVBUF,&size,sizeof size);
 struct timeval timeout={1,0};setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
 struct sockaddr_un a={.sun_family=AF_UNIX};memcpy(a.sun_path+1,"disc-track-tap",14);
 if(bind(s,(void *)&a,17)){perror("tap socket bind");close(s);return 0;}
 unsigned char data[16432];union {float f[8192];int32_t i[8192];} output;uint32_t last_seq=0;time_t state_at=0;
 while(running){
  struct sockaddr_un peer;socklen_t plen=sizeof peer;ssize_t n=recvfrom(s,data,sizeof data,0,(void *)&peer,&plen);
  if(n==8){uint32_t ready[2];memcpy(ready,data,8);if(ready[0]==MAGIC&&ready[1]==0x72656164){FILE *f=fopen("/data/local/tmp/disc-direct/tap.ready","w");if(f){fputs("ready=1\n",f);fclose(f);}}continue;}
  if(n<(ssize_t)sizeof(Packet))continue;Packet p;memcpy(&p,data,sizeof p);size_t bytes=(size_t)p.frames*p.frame_size;
  if(p.magic!=MAGIC||(p.channels!=1&&p.channels!=2)||p.rate<8000||p.rate>384000||p.frames>4096||!p.frames||bytes!=(size_t)n-sizeof p||p.format<1||p.format>6)continue;
  if(checksum(data+sizeof p,bytes)!=p.hash){corrupt++;continue;}
  struct timespec now;clock_gettime(CLOCK_MONOTONIC,&now);
  pthread_mutex_lock(&lock);
  double ago=(now.tv_sec-last_packet.tv_sec)+(now.tv_nsec-last_packet.tv_nsec)/1e9;
  /* One active media track is preserved exactly in its own sample domain.
   * Concurrent streams of different formats are not silently resampled. */
  if(source_id&&p.id!=source_id&&ago<0.25){pthread_mutex_unlock(&lock);continue;}
  uint32_t next_wav=1;
  int format_changed=(rate!=p.rate||wav!=next_wav);
  if(format_changed){rate=p.rate;wav=next_wav;generation++;written=0;last_seq=0;pthread_cond_broadcast(&changed);}
  if(source_id!=p.id||ago>0.25||p.seq==1)last_seq=0;
  source_id=p.id;source_uid=p.uid;source_format=p.format;last_packet=now;
  if(last_seq&&p.seq!=last_seq+1)drops++;last_seq=p.seq;received++;
  float gl=fp(p.gl),gr=fp(p.gr);if(!isfinite(gl)||!isfinite(gr)||gl<0||gr<0||gl>1.01f||gr>1.01f){pthread_mutex_unlock(&lock);continue;}
  const unsigned char *raw=data+sizeof p;int32_t *ints=output.i;
  for(unsigned i=0;i<p.frames*2;i++){
   unsigned index=(i/2)*p.channels+(p.channels==2?(i&1):0);double v=0,g=(i&1)?gr:gl;
   if(p.format==5){float f;memcpy(&f,raw+index*4,4);v=isfinite(f)?(double)f*2147483648.0:0;}
   else if(p.format==1){int16_t v16;memcpy(&v16,raw+index*2,2);v=(double)v16*65536;}
   else if(p.format==3){int32_t v32;memcpy(&v32,raw+index*4,4);v=v32;}
   else if(p.format==4){int32_t v24;memcpy(&v24,raw+index*4,4);v=(double)v24*256;}
   else if(p.format==6){unsigned j=index*3;int32_t v24=(int32_t)((uint32_t)raw[j]<<8|(uint32_t)raw[j+1]<<16|(uint32_t)raw[j+2]<<24);v=v24;}
   else {v=((int)raw[index]-128)*16777216.0;}
   v*=g;if(v>2147483647.0)v=2147483647.0;if(v< -2147483648.0)v=-2147483648.0;ints[i]=(int32_t)v;
  }
  size_t count=(size_t)p.frames*8,pos=(size_t)(written%RING),first=count<RING-pos?count:RING-pos;
  memcpy(ring_data+pos,&output,first);memcpy(ring_data,(char *)&output+first,count-first);written+=count;
  pthread_cond_broadcast(&changed);
  time_t t=time(0);if(format_changed||t!=state_at){state_at=t;state();}
  pthread_mutex_unlock(&lock);

 }
 close(s);return 0;
}
static void *serve(void *arg){
 int s=(int)(intptr_t)arg;struct timeval timeout={2,0};setsockopt(s,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout);
 int socket_bytes=32768,yes=1;setsockopt(s,SOL_SOCKET,SO_SNDBUF,&socket_bytes,sizeof socket_bytes);setsockopt(s,IPPROTO_TCP,TCP_NODELAY,&yes,sizeof yes);
 unsigned char data[32768];pthread_mutex_lock(&lock);Greeting h={MAGIC,rate,wav,32,2,generation};uint64_t cursor=written;clients++;pthread_mutex_unlock(&lock);
 if(!sendall(s,&h,sizeof h))goto finish;
 while(running){
  pthread_mutex_lock(&lock);
  if(h.generation!=generation){pthread_mutex_unlock(&lock);break;}
  if(written==cursor){struct timespec deadline;clock_gettime(CLOCK_REALTIME,&deadline);deadline.tv_nsec+=20000000;if(deadline.tv_nsec>=1000000000){deadline.tv_sec++;deadline.tv_nsec-=1000000000;}pthread_cond_timedwait(&changed,&lock,&deadline);}
  if(h.generation!=generation){pthread_mutex_unlock(&lock);break;}
  if(written-cursor>RING){cursor=written-((uint64_t)h.rate*8/10);drops++;}
  size_t n=(size_t)(written-cursor);if(n>sizeof data)n=sizeof data;n-=n%8;
  if(n){size_t pos=(size_t)(cursor%RING),first=n<RING-pos?n:RING-pos;memcpy(data,ring_data+pos,first);memcpy(data+first,ring_data,n-first);cursor+=n;}
  else {pthread_mutex_unlock(&lock);continue;}
  pthread_mutex_unlock(&lock);if(!sendall(s,data,n))break;
 }
finish:pthread_mutex_lock(&lock);clients--;state();pthread_mutex_unlock(&lock);close(s);return 0;
}
int main(int argc,char **argv){
 int port=argc>1?atoi(argv[1]):39485;
 signal(SIGPIPE,SIG_IGN);pthread_t thread;pthread_create(&thread,0,receive_audio,0);
 int s=socket(AF_INET,SOCK_STREAM,0),yes=1;setsockopt(s,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof yes);
 struct sockaddr_in a={.sin_family=AF_INET,.sin_port=htons((uint16_t)port),.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
 if(bind(s,(void *)&a,sizeof a)||listen(s,3)){perror("tap-source bind");return 2;}
 puts("capture=ready source=track-tap");fflush(stdout);
 while(running){int c=accept(s,0,0);if(c<0)continue;pthread_t t;if(pthread_create(&t,0,serve,(void *)(intptr_t)c))close(c);else pthread_detach(t);}
 return 0;
}
